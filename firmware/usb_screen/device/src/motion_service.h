#ifndef CABADGE_MOTION_SERVICE_H
#define CABADGE_MOTION_SERVICE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
void motion_service_init(void);
void motion_service_poll(void);
void motion_service_info(char *out,size_t size); /* GUI-owned read-only snapshot */
/* USB diagnostic: 8-byte records of screen-frame mg x,y,z and a millisecond stamp. */
void motion_service_trace(bool on);
size_t motion_service_trace_take(uint8_t *out,size_t size);
#endif
