#ifndef TCP_SERVER_H_
#define TCP_SERVER_H_

/*
 * Misma idea que tp0/server/src/utils.c: iniciar_servidor + esperar_cliente
 * (getaddrinfo con AI_PASSIVE, bind, listen SOMAXCONN; accept con NULL).
 */

int tcp_iniciar_servidor(const char *puerto);
int tcp_esperar_cliente(int socket_servidor);

#endif /* TCP_SERVER_H_ */
