#define _POSIX_C_SOURCE 200112L //Para que no tire error getadrrinfo


#include "hello.h"
#include <stdio.h>
#include <errno.h>
#include <netdb.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

void saludar(const char *nombre_modulo)
{
	if (nombre_modulo != NULL) {
		printf("Hola desde utils (%s)\n", nombre_modulo);
	}
}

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

int tcp_iniciar_servidor(const char *puerto)
{
	struct addrinfo hints, *servinfo, *p;
	int socket_servidor;

	if (puerto == NULL) {
		errno = EINVAL;
		return -1;
	}

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;

	int rc = getaddrinfo(NULL, puerto, &hints, &servinfo);
	if (rc != 0) {
		errno = EINVAL;
		return -1;
	}

	socket_servidor = -1;
	for (p = servinfo; p != NULL; p = p->ai_next) {
		socket_servidor = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
		if (socket_servidor == -1) {
			continue;
		}
		// Permitir reusar el puerto inmediatamente después de cerrar el socket
		int reuse = 1;
		setsockopt(socket_servidor, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
		
		if (bind(socket_servidor, p->ai_addr, p->ai_addrlen) == -1) {
			close(socket_servidor);
			socket_servidor = -1;
			continue;
		}
		if (listen(socket_servidor, SOMAXCONN) == -1) {
			close(socket_servidor);
			socket_servidor = -1;
			continue;
		}
		break;
	}

	freeaddrinfo(servinfo);

	if (socket_servidor == -1) {
		return -1;
	}

	return socket_servidor;
}

int tcp_esperar_cliente(int socket_servidor)
{
	return accept(socket_servidor, NULL, NULL);
}

