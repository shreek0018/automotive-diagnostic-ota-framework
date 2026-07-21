#ifndef UDS_HANDLER_H
#define UDS_HANDLER_H

#include <stdint.h>
#include <stdbool.h>

void uds_handler_init(void);

/* req/resp buffers hold pure UDS bytes (SID + parameters) - no PCI byte.
 * resp must have room for at least 8 bytes. Returns bytes written to resp. */
uint8_t uds_handler_process_request(const uint8_t *req, uint8_t req_len, uint8_t *resp);

bool uds_handler_reset_pending(void);
void uds_handler_clear_reset_pending(void);

#endif /* UDS_HANDLER_H */