/* ldndroid: transport seam replacing the firmware's USB CDC bridge. The active client is the
 * Switch-Emu app, connected over TCP loopback (DaemonLink.java spawns the daemon with root and
 * connects). Single-client, like the firmware's control port. */
#ifndef LDNDROID_TRANSPORT_H
#define LDNDROID_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

/* The socket of the connected app, or -1 for none. */
void ldnd_transport_set(int fd);
int ldnd_transport_fd(void);
/* Write to the connected app; returns the number of bytes written (best effort, like the
 * firmware's bridge_transport_write) or -1 if the client went away. */
int bridge_transport_write(const void *data, size_t length);

#endif
