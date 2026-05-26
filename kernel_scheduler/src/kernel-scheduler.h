#ifndef KERNEL_SCHEDULER_H_
#define KERNEL_SCHEDULER_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <pthread.h>
#include <stdint.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/collections/list.h>
#include <commons/collections/queue.h>
#include <time.h>
#include <stdbool.h>
#include <semaphore.h>
// Definiciones de constantes para operaciones
#define OP_HANDSHAKE_CPU 1
#define OP_HANDSHAKE_IO 4
#define OP_HANDSHAKE_SCHEDULER 3

typedef enum {
    PLAN_FIFO,
    PLAN_RR,
    PLAN_CMN
} t_planification_algorithm;

typedef enum {
    COLA_FIFO,
    COLA_RR
} t_algoritmo_cola;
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
    uint32_t program_counter;
    uint32_t quantum_restante;
    time_t tiempo_llegada_new;
    time_t tiempo_llegada_ready;
} t_pcb;

//Estructura de los mutex de kernel
typedef struct {
    char nombre[64];
    bool tomado;
    uint32_t pid_duenio;
    t_queue* cola_bloqueados;
} t_mutex_kernel;

// Estructura de configuración
typedef struct {
    char* log_level;
    char* ip_memoria;
    char* puerto_memoria;
    char* puerto_escucha;
    uint32_t suspension_timeout;
    t_planification_algorithm planification_algorithm;
    t_algoritmo_cola* algoritmos_por_cola;
    uint32_t cantidad_colas;
    uint32_t rr_quantum;
    bool queue_preemption;
    uint32_t grado_multiprogramacion;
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
extern t_queue* cola_new;
extern t_queue* cola_ready_fifo;
extern t_queue* cola_ready_rr;
extern t_list* cola_exec;

extern pthread_mutex_t mutex_cola_new;
extern pthread_mutex_t mutex_cola_ready_fifo;
extern pthread_mutex_t mutex_cola_ready_rr;
extern pthread_mutex_t mutex_cola_exec;

extern sem_t sem_procesos_new;
extern sem_t sem_procesos_ready;
extern sem_t sem_grado_multiprogramacion;
// Planificación: admisión a NEW (largo plazo consume esta cola)
void encolar_en_new(t_pcb* pcb);

// Funciones de planificación de mediano plazo
void bloquear_proceso(t_pcb* pcb);
void intentar_desuspender_procesos();
bool consultar_espacio_memoria(t_pcb* pcb);

#endif /* KERNEL_SCHEDULER_H_ */