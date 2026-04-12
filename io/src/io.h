#ifndef IO_H
#define IO_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#include <commons/log.h>
#include <commons/config.h>

#define OP_HANDSHAKE_IO 3

typedef struct {
    char* log_level;
    char* ip_kernel;
    char* puerto_kernel;
} t_config_io;

extern t_log* logger;
extern t_config_io* config_io;
extern int socket_kernel;

int validar_argumentos(int argc);
int inicializar_logger(void);
int cargar_configuracion(const char* config_path);
int conectar_a_kernel(void);
void liberar_recursos(void);

#endif // IO_H
