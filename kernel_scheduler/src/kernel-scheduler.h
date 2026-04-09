#ifndef KERNEL_SCHEDULER_H_
#define KERNEL_SCHEDULER_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>

// Definiciones de constantes para operaciones
#define OP_HANDSHAKE_CPU 1  // Ejemplo de código de operación

// Estructura para configuración
typedef struct {
    char* log_level;
    char* planification_algorithm;
    char* queues_algorithms;
    int rr_quantum;
    char* queue_preemption;
    int suspension_timeout;
    char* ip_memoria;
    char* puerto_memoria;
    char* puerto_escucha;
} t_config_kernel;

// Variables globales
extern t_log* logger;
extern t_config_kernel* config_kernel;

// Prototipos de funciones
int conectar_a_memoria();
void iniciar_servidor();
void* manejar_cliente(void* arg);

#endif /* KERNEL_SCHEDULER_H_ */