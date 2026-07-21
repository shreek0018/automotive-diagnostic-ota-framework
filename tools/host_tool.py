#!/usr/bin/env python3
"""
Host test tool for the ESP32-S3 UART framed protocol (Phase 3).

Frame format: [0xAA][LEN][CMD_ID][PAYLOAD...][CRC16_HI][CRC16_LO]
CRC16 is CRC-16/CCITT-FALSE, computed over LEN + CMD_ID + PAYLOAD.

Usage:
    python host_tool.py <SERIAL_PORT>
    python host_tool.py <SERIAL_PORT> corrupt
"""

import sys
import time
import serial

START_BYTE = 0xAA

CMD_GET_STATUS = 0x01
CMD_TRIGGER_OTA = 0x02
CMD_SEND_DIAGNOSTIC = 0x03
CMD_GET_TASK_STATS = 0x04
OTA_SUBCMD_BEGIN = 0x01
OTA_SUBCMD_DATA  = 0x02
OTA_SUBCMD_END   = 0x03
OTA_CHUNK_MAX_DATA = 248
CMD_GET_TASK_STATS = 0x04
def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= (b << 8)
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def build_frame(cmd_id: int, payload: bytes = b"") -> bytes:
    length = 1 + len(payload)
    crc_input = bytes([length, cmd_id]) + payload
    crc = crc16_ccitt(crc_input)
    return bytes([START_BYTE, length, cmd_id]) + payload + bytes([(crc >> 8) & 0xFF, crc & 0xFF])


def parse_response(data: bytes, verbose=True):
    if len(data) < 5 or data[0] != START_BYTE:
        if verbose:
            print("[RX] malformed or unexpected response")
        return None

    length = data[1]
    cmd_id = data[2]
    payload = data[3:2 + length]
    received_crc = (data[2 + length] << 8) | data[3 + length]

    crc_input = bytes([length, cmd_id]) + payload
    calculated_crc = crc16_ccitt(crc_input)

    if received_crc != calculated_crc:
        if verbose:
            print(f"[RX] CRC mismatch on response! got=0x{received_crc:04X} expected=0x{calculated_crc:04X}")
        return None

    if verbose:
        print(f"[RX] valid frame: cmd_id=0x{cmd_id:02X} payload={payload.hex(' ')}")
    return cmd_id, payload


def send_and_wait(ser, cmd_id, payload=b"", corrupt_crc=False, verbose=True, timeout=1.0):
    frame = build_frame(cmd_id, payload)

    if corrupt_crc:
        frame = bytearray(frame)
        frame[-1] ^= 0xFF
        frame = bytes(frame)
        if verbose:
            print(f"[TX - deliberately corrupted] {frame.hex(' ')}")
    elif verbose:
        print(f"[TX] {frame.hex(' ')}")

    ser.write(frame)

    # Adaptive wait: most chunks complete in well under 100ms, but a chunk that
    # crosses a flash sector-erase boundary can take longer - this polls instead
    # of sleeping a large fixed amount on every single call.
    deadline = time.time() + timeout
    response = b""
    while time.time() < deadline:
        time.sleep(0.02)
        if ser.in_waiting:
            time.sleep(0.02)  # let any trailing bytes arrive
            response += ser.read(ser.in_waiting)
            break

    if not response:
        if verbose:
            print("[RX] (no response within timeout - expected if frame was corrupted)")
        return None

    if verbose:
        print(f"[RX raw] {response.hex(' ')}")
    return parse_response(response, verbose=verbose)

def send_ota_begin(ser, image_size):
    payload = bytes([OTA_SUBCMD_BEGIN]) + image_size.to_bytes(4, 'big')
    result = send_and_wait(ser, CMD_TRIGGER_OTA, payload, verbose=False)
    return result is not None and result[1][1] == 0x00


def send_ota_chunk(ser, chunk_bytes):
    payload = bytes([OTA_SUBCMD_DATA]) + chunk_bytes
    result = send_and_wait(ser, CMD_TRIGGER_OTA, payload, verbose=False)
    if result is None:
        return False, 0
    resp_payload = result[1]
    status = resp_payload[1]
    running_total = int.from_bytes(resp_payload[2:6], 'big')
    return status == 0x00, running_total


def send_ota_end(ser):
    payload = bytes([OTA_SUBCMD_END])
    result = send_and_wait(ser, CMD_TRIGGER_OTA, payload, verbose=False)
    return result is not None and result[1][1] == 0x00


def run_ota_update(ser, bin_path):
    with open(bin_path, 'rb') as f:
        image = f.read()
    image_size = len(image)
    print(f"\n=== Starting OTA update: {bin_path} ({image_size} bytes) ===")

    if not send_ota_begin(ser, image_size):
        print("OTA_BEGIN failed - aborting")
        return False
    print("OTA_BEGIN acknowledged")

    total_chunks = (image_size + OTA_CHUNK_MAX_DATA - 1) // OTA_CHUNK_MAX_DATA
    for i in range(0, image_size, OTA_CHUNK_MAX_DATA):
        chunk = image[i:i + OTA_CHUNK_MAX_DATA]
        ok, running_total = send_ota_chunk(ser, chunk)
        if not ok:
            print(f"\nOTA_DATA chunk at offset {i} failed - aborting")
            return False
        chunk_num = i // OTA_CHUNK_MAX_DATA + 1
        if chunk_num % 20 == 0 or chunk_num == total_chunks:
            print(f"  chunk {chunk_num}/{total_chunks} - {running_total}/{image_size} bytes written")

    if not send_ota_end(ser):
        print("OTA_END failed - aborting")
        return False

    print("=== OTA update complete - device is rebooting into the new image ===")
    return True

def request_task_stats(ser):
    result = send_and_wait(ser, CMD_GET_TASK_STATS)
    if result is None:
        print("No response to GET_TASK_STATS")
        return

    payload = result[1]
    if len(payload) < 1:
        print("Empty task stats payload")
        return

    task_count = payload[0]
    offset = 1
    print(f"\n--- Task Stats ({task_count} tasks) ---")
    print(f"{'Name':<16} {'Prio':<5} {'Stack HWM':<24} {'CPU %':<8}")
    for _ in range(task_count):
        name_len = payload[offset]; offset += 1
        name = payload[offset:offset + name_len].decode('ascii', errors='replace'); offset += name_len
        priority = payload[offset]; offset += 1
        stack_hwm_words = (payload[offset] << 8) | payload[offset + 1]; offset += 2
        cpu_x10 = (payload[offset] << 8) | payload[offset + 1]; offset += 2
        cpu_percent = cpu_x10 / 10.0
        stack_str = f"{stack_hwm_words} words (~{stack_hwm_words * 4} bytes)"
        print(f"{name:<16} {priority:<5} {stack_str:<24} {cpu_percent:.1f}%")


def run_stress_test(ser, iterations):
    print(f"\n=== Stress test: {iterations} rapid GET_STATUS requests ===")
    success = 0
    failures = 0
    start = time.time()
    for i in range(iterations):
        result = send_and_wait(ser, CMD_GET_STATUS, verbose=False, timeout=0.5)
        if result is not None and result[0] == CMD_GET_STATUS:
            success += 1
        else:
            failures += 1
        if (i + 1) % 50 == 0:
            print(f"  {i + 1}/{iterations} - {success} ok, {failures} failed")
    elapsed = time.time() - start
    print(f"=== Stress test complete: {success}/{iterations} succeeded "
          f"({failures} failed) in {elapsed:.1f}s ===")
def main():
    if len(sys.argv) < 2:
        print(f"Usage: python {sys.argv[0]} <SERIAL_PORT> [corrupt]")
        sys.exit(1)

    port = sys.argv[1]
    corrupt_mode = len(sys.argv) > 2 and sys.argv[2] == "corrupt"

    with serial.Serial(port, baudrate=115200, timeout=1) as ser:
        time.sleep(2)

        if len(sys.argv) > 2 and sys.argv[2] == "ota":
            if len(sys.argv) < 4:
                print(f"Usage: python {sys.argv[0]} <PORT> ota <path_to_bin>")
                sys.exit(1)
            run_ota_update(ser, sys.argv[3])
            return

        if len(sys.argv) > 2 and sys.argv[2] == "stress":
            iterations = int(sys.argv[3]) if len(sys.argv) > 3 else 200
            run_stress_test(ser, iterations)
            return

        print("\n--- Sending GET_STATUS ---")
        send_and_wait(ser, CMD_GET_STATUS)
        print("\n--- Sending SEND_DIAGNOSTIC (triggers simulated ECUReset over CAN) ---")
        send_and_wait(ser, CMD_SEND_DIAGNOSTIC)
        print("\n--- Sending GET_TASK_STATS ---")
        request_task_stats(ser)

        if corrupt_mode:
            print("\n--- Sending GET_STATUS with deliberately corrupted CRC ---")
            send_and_wait(ser, CMD_GET_STATUS, corrupt_crc=True)

            print("\n--- Sending GET_STATUS again to confirm parser recovered ---")
            send_and_wait(ser, CMD_GET_STATUS)


if __name__ == "__main__":
    main()