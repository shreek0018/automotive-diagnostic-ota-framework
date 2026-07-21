# Coding Standard — Automotive-Grade Diagnostic & OTA Firmware Framework

## Naming
- Functions/variables: snake_case
- Macros/constants: UPPER_SNAKE_CASE
- Every public function prefixed by its module name, e.g. `uart_parser_init()`

## Logging
- One `static const char *TAG` per .c file, matching the module name
- Use ESP_LOGx macros only — never raw printf for runtime logging

## Error handling
- Any function that can fail returns `esp_err_t`
- Every `esp_err_t` return value is checked at the call site — never ignored

## Concurrency
- No global mutable state shared across tasks
- All cross-task communication goes through queues, event groups, or task
  notifications — never direct function calls between task modules
- Exception: stateless, internally-synchronized utility functions (e.g.
  `uart_send_response_frame()`, `health_monitor_build_stats_report()`) may be
  called directly across component boundaries, since the underlying driver/
  kernel API already guarantees thread safety — the queue rule targets our
  own unsynchronized data, not calls into already-synchronized library code.

## File layout
- `include/` — public headers other components may depend on
- `src/` — implementation files and any private headers

## Component dependencies
- Kept acyclic deliberately. Wire-format constants shared between the
  transport layer and a higher-level consumer (e.g. OTA chunk format) live
  in the transport component's public header, so the higher-level module
  depends on the transport, never the reverse.
