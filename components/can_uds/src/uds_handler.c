#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "uds_handler.h"

static const char *TAG = "UDS_HANDLER";

#define UDS_SID_DIAG_SESSION_CONTROL   0x10
#define UDS_SID_ECU_RESET              0x11
#define UDS_SID_READ_DATA_BY_ID        0x22
#define UDS_SID_WRITE_DATA_BY_ID       0x2E
#define UDS_SID_NEGATIVE_RESPONSE      0x7F

#define UDS_SESSION_DEFAULT      0x01
#define UDS_SESSION_PROGRAMMING  0x02

#define UDS_RESET_HARD  0x01

#define UDS_NRC_SERVICE_NOT_SUPPORTED       0x11
#define UDS_NRC_SUBFUNCTION_NOT_SUPPORTED   0x12
#define UDS_NRC_INCORRECT_LENGTH            0x13
#define UDS_NRC_CONDITIONS_NOT_CORRECT      0x22
#define UDS_NRC_REQUEST_OUT_OF_RANGE        0x31

#define UDS_DID_FW_VERSION   0x1000
#define UDS_DID_UPTIME_SEC   0x1001
#define UDS_DID_BOOT_COUNT   0x1002
#define UDS_DID_USER_CONFIG  0x1003

#define NVS_NAMESPACE "uds_cfg"

static uint8_t s_current_session = UDS_SESSION_DEFAULT;
static bool s_reset_pending = false;
static uint32_t s_boot_count = 0;

static uint8_t build_negative(uint8_t *resp, uint8_t orig_sid, uint8_t nrc)
{
    resp[0] = UDS_SID_NEGATIVE_RESPONSE;
    resp[1] = orig_sid;
    resp[2] = nrc;
    return 3;
}

static void write_u32_be(uint8_t *dst, uint32_t value)
{
    dst[0] = (value >> 24) & 0xFF;
    dst[1] = (value >> 16) & 0xFF;
    dst[2] = (value >> 8) & 0xFF;
    dst[3] = value & 0xFF;
}

static uint32_t read_user_config(void)
{
    nvs_handle_t handle;
    uint32_t value = 0;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u32(handle, "user_config", &value); /* leaves value=0 if not yet set */
        nvs_close(handle);
    }
    return value;
}

static bool write_user_config(uint32_t value)
{
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_set_u32(handle, "user_config", value);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err == ESP_OK;
}

void uds_handler_init(void)
{
    s_current_session = UDS_SESSION_DEFAULT;
    s_reset_pending = false;

    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        nvs_get_u32(handle, "boot_count", &s_boot_count); /* 0 if never set */
        s_boot_count++;
        nvs_set_u32(handle, "boot_count", s_boot_count);
        nvs_commit(handle);
        nvs_close(handle);
    }

    ESP_LOGI(TAG, "UDS handler ready - session=DEFAULT, boot_count=%lu", (unsigned long)s_boot_count);
}

bool uds_handler_reset_pending(void)
{
    return s_reset_pending;
}

void uds_handler_clear_reset_pending(void)
{
    s_reset_pending = false;
}

static uint8_t handle_diagnostic_session_control(const uint8_t *req, uint8_t req_len, uint8_t *resp)
{
    if (req_len != 2) {
        return build_negative(resp, UDS_SID_DIAG_SESSION_CONTROL, UDS_NRC_INCORRECT_LENGTH);
    }

    uint8_t sub = req[1];
    if (sub != UDS_SESSION_DEFAULT && sub != UDS_SESSION_PROGRAMMING) {
        return build_negative(resp, UDS_SID_DIAG_SESSION_CONTROL, UDS_NRC_SUBFUNCTION_NOT_SUPPORTED);
    }

    s_current_session = sub;
    ESP_LOGI(TAG, "session changed to 0x%02X", sub);

    resp[0] = UDS_SID_DIAG_SESSION_CONTROL + 0x40;
    resp[1] = sub;
    return 2;
}

static uint8_t handle_ecu_reset(const uint8_t *req, uint8_t req_len, uint8_t *resp)
{
    if (req_len != 2) {
        return build_negative(resp, UDS_SID_ECU_RESET, UDS_NRC_INCORRECT_LENGTH);
    }

    uint8_t sub = req[1];
    if (sub != UDS_RESET_HARD) {
        return build_negative(resp, UDS_SID_ECU_RESET, UDS_NRC_SUBFUNCTION_NOT_SUPPORTED);
    }

    if (s_current_session != UDS_SESSION_PROGRAMMING) {
        ESP_LOGW(TAG, "ECUReset rejected - not in programming session");
        return build_negative(resp, UDS_SID_ECU_RESET, UDS_NRC_CONDITIONS_NOT_CORRECT);
    }

    resp[0] = UDS_SID_ECU_RESET + 0x40;
    resp[1] = sub;
    s_reset_pending = true;
    return 2;
}

static uint8_t handle_read_data_by_id(const uint8_t *req, uint8_t req_len, uint8_t *resp)
{
    if (req_len != 3) {
        return build_negative(resp, UDS_SID_READ_DATA_BY_ID, UDS_NRC_INCORRECT_LENGTH);
    }

    uint16_t did = ((uint16_t)req[1] << 8) | req[2];

    resp[0] = UDS_SID_READ_DATA_BY_ID + 0x40;
    resp[1] = req[1];
    resp[2] = req[2];

    switch (did) {
    case UDS_DID_FW_VERSION:
        resp[3] = 1; resp[4] = 0; resp[5] = 0; /* v1.0.0 as 3 raw bytes */
        return 6;

    case UDS_DID_UPTIME_SEC: {
        uint32_t uptime = (uint32_t)(esp_timer_get_time() / 1000000ULL);
        write_u32_be(&resp[3], uptime);
        return 7;
    }

    case UDS_DID_BOOT_COUNT:
        write_u32_be(&resp[3], s_boot_count);
        return 7;

    case UDS_DID_USER_CONFIG:
        write_u32_be(&resp[3], read_user_config());
        return 7;

    default:
        return build_negative(resp, UDS_SID_READ_DATA_BY_ID, UDS_NRC_REQUEST_OUT_OF_RANGE);
    }
}

static uint8_t handle_write_data_by_id(const uint8_t *req, uint8_t req_len, uint8_t *resp)
{
    if (req_len != 7) { /* SID + 2 DID bytes + 4 data bytes */
        return build_negative(resp, UDS_SID_WRITE_DATA_BY_ID, UDS_NRC_INCORRECT_LENGTH);
    }

    uint16_t did = ((uint16_t)req[1] << 8) | req[2];
    if (did != UDS_DID_USER_CONFIG) {
        return build_negative(resp, UDS_SID_WRITE_DATA_BY_ID, UDS_NRC_REQUEST_OUT_OF_RANGE);
    }

    if (s_current_session != UDS_SESSION_PROGRAMMING) {
        ESP_LOGW(TAG, "WriteDataByIdentifier rejected - not in programming session");
        return build_negative(resp, UDS_SID_WRITE_DATA_BY_ID, UDS_NRC_CONDITIONS_NOT_CORRECT);
    }

    uint32_t new_value = ((uint32_t)req[3] << 24) | ((uint32_t)req[4] << 16) |
                          ((uint32_t)req[5] << 8) | req[6];

    if (!write_user_config(new_value)) {
        ESP_LOGE(TAG, "NVS write failed for user_config");
        return build_negative(resp, UDS_SID_WRITE_DATA_BY_ID, UDS_NRC_CONDITIONS_NOT_CORRECT);
    }

    ESP_LOGI(TAG, "user_config written: %lu", (unsigned long)new_value);

    resp[0] = UDS_SID_WRITE_DATA_BY_ID + 0x40;
    resp[1] = req[1];
    resp[2] = req[2];
    return 3;
}

uint8_t uds_handler_process_request(const uint8_t *req, uint8_t req_len, uint8_t *resp)
{
    if (req_len < 1) {
        return build_negative(resp, 0x00, UDS_NRC_INCORRECT_LENGTH);
    }

    uint8_t sid = req[0];

    switch (sid) {
    case UDS_SID_DIAG_SESSION_CONTROL: return handle_diagnostic_session_control(req, req_len, resp);
    case UDS_SID_ECU_RESET:            return handle_ecu_reset(req, req_len, resp);
    case UDS_SID_READ_DATA_BY_ID:      return handle_read_data_by_id(req, req_len, resp);
    case UDS_SID_WRITE_DATA_BY_ID:     return handle_write_data_by_id(req, req_len, resp);
    default:
        return build_negative(resp, sid, UDS_NRC_SERVICE_NOT_SUPPORTED);
    }
}