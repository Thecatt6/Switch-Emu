/* ldndroid: the LDN_* command dispatcher (the firmware's ldn_control.c role).
 * MPL-2.0 original code; behavior mirrors GB-Link ldn_control.c so the mGBA host sees the
 * same responses. The radio-backed commands (LDN_SCAN/LDN_CONFIG) are stubbed until the
 * wifi layer lands (docs/06-ldn-nativo.md, milestone M2/M3). */
#ifndef LDNDROID_DISPATCH_H
#define LDNDROID_DISPATCH_H

#include <stdbool.h>

/* Handle one command line from the host (the wire layer guarantees a printable,
 * NUL-terminated line). */
void ldnd_dispatch(const char *line);

/* Key presence, for LDN_KEYS. Values are never returned. */
void ldnd_keys_status(bool *kek, bool *gen, bool *master00, bool *master12);

#endif
