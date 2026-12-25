/* Board-side front-end of GB-Link's ESP32 LDN bridge serial protocol, adapted for ldndroid.
 *
 * Derived from GB-Link/GB-Link-Switch-LDN `firmware/common/ldn_wire.c` (GNU AGPL-3.0), with
 * ldndroid-specific changes are marked by "ldndroid:" comments:
 *   - the transport is a connected TCP socket (transport.h) instead of the USB CDC bridge;
 *   - ESP-IDF dependencies (sdkconfig guard, esp_log, ldn_control baud hook) are removed.
 *
 * The wire framing is identical to the one documented in mgba's
 * src/gba/sio/esp32/esp32-wire.h: each frame is
 *
 *   | version=1 | type | request_id:u32 LE | session_id:u32 LE | length:u16 LE | payload | crc32:u32 LE |
 *
 * COBS-encoded and terminated by one 0x00 byte. Type 1 is an ASCII command from the host,
 * type 4 a UDP datagram (IPv4 + payload), types 2/3 responses and events, types 6/7 the
 * GB-Link 'GB' frames (Gen 1/2 Virtual Console path, not used by ldndroid yet).
 */
#ifndef LDNDROID_LDN_WIRE_H
#define LDNDROID_LDN_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void ldn_wire_enable(void);
bool ldn_wire_active(void);
void ldn_wire_session(uint32_t session);
void ldn_wire_feed(uint8_t byte, void (*dispatch)(const char *));
/* Frames from the host that arrived damaged and were dropped. */
uint32_t ldn_wire_bad_frames(void);

/* Binary RFU1 adapter frames, framed like UDP datagrams (kinds 4/5).
   Kind 6 to the host, kind 7 from it. */
void ldn_wire_send_rfu(const uint8_t *frame, size_t length);
/* ldndroid: one UDP datagram from a room member to the game (kind 5: IPv4 + payload). */
void ldn_wire_send_udp(const uint8_t ip[4], const uint8_t *data, size_t length);
/* ldndroid: one text line as an EVENT frame (request id 0), e.g. LDN_ROOM reports. */
void ldn_wire_send_line(const char *format, ...) __attribute__((format(printf, 1, 2)));
void ldn_wire_set_rfu_handler(void (*handler)(const uint8_t *frame, size_t length));
int ldn_wire_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
