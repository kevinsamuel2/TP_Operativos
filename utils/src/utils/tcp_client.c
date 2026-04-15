#define _POSIX_C_SOURCE 200112L //Para que no tire error getadrrinfo


#include "tcp_client.h"

#include <netdb.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int crear_conexion(const char *ip, const char *puerto)
{
    if (ip == NULL || puerto == NULL) {
        return -1;
    }

    struct addrinfo hints;
    struct addrinfo *result = NULL;
    int socket_cliente = -1;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    int rc = getaddrinfo(ip, puerto, &hints, &result);
    if (rc != 0 || result == NULL) {
        return -1;
    }

    for (struct addrinfo *rp = result; rp != NULL; rp = rp->ai_next) {
        socket_cliente = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (socket_cliente == -1) {
            continue;
        }

        if (connect(socket_cliente, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;
        }

        close(socket_cliente);
        socket_cliente = -1;
    }

    freeaddrinfo(result);
    return socket_cliente;
}
