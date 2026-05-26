#ifndef UTILS_HELLO_H_
#define UTILS_HELLO_H_

void saludar(const char *nombre_modulo);

int crear_conexion(const char *ip, const char *puerto);

int tcp_iniciar_servidor(const char *puerto);
int tcp_esperar_cliente(int socket_servidor);
#endif /* UTILS_HELLO_H_ */
