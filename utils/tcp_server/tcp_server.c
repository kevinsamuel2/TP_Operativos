#define _POSIX_C_SOURCE 200112L //Para que funcione todo lo de adrrinfo
#include "tcp_server.h"

#include <errno.h>
#include <netdb.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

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
