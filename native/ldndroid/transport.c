/* ldndroid: transport seam (see transport.h). MPL-2.0, original Switch-Emu code. */
#include "transport.h"

#include <unistd.h>

static int sFd = -1;

void ldnd_transport_set(int fd) { sFd = fd; }
int ldnd_transport_fd(void) { return sFd; }

int bridge_transport_write(const void *data, size_t length)
{
    if (sFd < 0) return -1;
    const uint8_t *bytes = data;
    size_t done = 0;
    while (done < length) {
        ssize_t n = write(sFd, bytes + done, length - done);
        if (n <= 0) return -1; /* the caller treats the client as gone on the next read */
        done += (size_t) n;
    }
    return (int) done;
}
