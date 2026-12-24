/* ldndroid: entry point. MPL-2.0 original code.
 *
 *   ldndroid probe                radio/system capability report (also useful on a PC)
 *   ldndroid serve [--port N]     the GB-Link serial protocol over TCP loopback for the app
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "dispatch.h"
#include "ldn_wire.h"
#include "transport.h"
#include "wifi.h"
#include "wifi_probe.h"

#define DEFAULT_PORT 54242

static int serve(int port)
{
    signal(SIGPIPE, SIG_IGN);
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) {
        perror("socket");
        return 1;
    }
    int one = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons((unsigned short) port);
    if (bind(listener, (struct sockaddr *) &address, sizeof(address)) < 0) {
        perror("bind");
        return 1;
    }
    if (listen(listener, 1) < 0) {
        perror("listen");
        return 1;
    }
    fprintf(stderr, "ldndroid: in ascolto su 127.0.0.1:%d (in attesa dell'app)\n", port);
    for (;;) {
        int client = accept(listener, NULL, NULL);
        if (client < 0) continue;
        ldnd_transport_set(client);
        /* The firmware greets a new host connection with the hello frame; the app counts on
         * it after opening the link. */
        ldn_wire_enable();
        static uint8_t buffer[4096];
        ssize_t got;
        while ((got = read(client, buffer, sizeof(buffer))) > 0) {
            for (ssize_t i = 0; i < got; ++i) {
                ldn_wire_feed(buffer[i], ldnd_dispatch);
            }
        }
        ldnd_transport_set(-1);
        close(client);
        fprintf(stderr, "ldndroid: app disconnessa\n");
    }
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "probe")) {
        return wifi_probe_report();
    }
    if (argc >= 2 && !strcmp(argv[1], "aptest")) {
        return wifi_ap_test(12);
    }
    if (argc >= 2 && !strcmp(argv[1], "serve")) {
        int port = DEFAULT_PORT;
        for (int i = 2; i + 1 < argc; i += 2) {
            if (!strcmp(argv[i], "--port")) {
                port = atoi(argv[i + 1]);
                if (port <= 0 || port > 65535) port = DEFAULT_PORT;
            }
        }
        return serve(port);
    }
    fprintf(stderr, "uso: ldndroid probe | ldndroid aptest | ldndroid serve [--port N]\n");
    return 2;
}
