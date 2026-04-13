#ifndef KERNEL_SCHEDULER_H_
#define KERNEL_SCHEDULER_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>

// Definiciones de constantes para operaciones
#define OP_HANDSHAKE_CPU 1

// Estructura de configuración usada en Checkpoint 1
typedef struct {
    char* log_level;
    char* ip_memoria;
    char* puerto_memoria;
    char* puerto_escucha;
} t_config_kernel;

#endif /* KERNEL_SCHEDULER_H_ */