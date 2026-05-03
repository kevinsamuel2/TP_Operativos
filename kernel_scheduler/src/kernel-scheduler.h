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
#include <commons/collections/list.h>
#include <commons/collections/queue.h>
#include <time.h>

// Definiciones de constantes para operaciones
#define OP_HANDSHAKE_CPU 1
#define OP_HANDSHAKE_IO 4
#define OP_HANDSHAKE_SCHEDULER 3

// Estados de proceso
typedef enum {
    NEW,
    READY,
    EXEC,
    BLOCK,
    SUSP_BLOCK,
    SUSP_READY,
    EXIT
} estado_proceso;

// Estructura del PCB
typedef struct {
    uint32_t pid;
    estado_proceso estado;
    uint32_t prioridad;
    time_t tiempo_suspendido; // Timestamp cuando fue suspendido
} t_pcb;

// Estructura de configuración
typedef struct {
    char* log_level;
    char* ip_memoria;
    char* puerto_memoria;
    char* puerto_escucha;
    uint32_t suspension_timeout;
} t_config_kernel;

// Variables globales para colas y mutex
extern t_list* cola_block;
extern t_list* cola_susp_block;
extern t_list* cola_susp_ready;
extern t_queue* cola_ready; // Para READY, aunque no se usa en mediano plazo
extern pthread_mutex_t mutex_cola_block;
extern pthread_mutex_t mutex_cola_susp_block;
extern pthread_mutex_t mutex_cola_susp_ready;
extern pthread_mutex_t mutex_cola_ready;

// Funciones de planificación de mediano plazo
void bloquear_proceso(t_pcb* pcb);
void intentar_desuspender_procesos();
bool consultar_espacio_memoria(t_pcb* pcb);

#endif /* KERNEL_SCHEDULER_H_ */