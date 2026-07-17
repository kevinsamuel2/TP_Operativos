#include <ctype.h>
#include <stdint.h>
#include "kernel-scheduler.h"
#include "../../utils/src/utils/hello.h"
#include "../../utils/src/utils/handshakes.h"

// Variables globales
static t_log* logger;
static t_config_kernel* config_kernel;
static int socket_kernel_memory = -1;
static int socket_notif_memoria = -1;
static bool bsod_en_curso = false;
static pthread_mutex_t mutex_bsod = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t mutex_socket_kernel_memory;
//static int socket_cpu_dispatch = -1;
//static pthread_mutex_t mutex_socket_cpu;
//static sem_t sem_cpu_conectada;
static int socket_io_sleep = -1;
static int socket_io_stdout = -1;
static int socket_io_stdin = -1;
static pthread_mutex_t mutex_sockets_io;
static pthread_mutex_t mutex_io_sleep;
static pthread_mutex_t mutex_io_stdout;
static pthread_mutex_t mutex_io_stdin;
static t_list* lista_mutex_kernel;
static pthread_mutex_t mutex_lista_mutex_kernel;

// estructura para manejo de varias cpus
typedef struct {
    int id_cpu;
    int socket;
    bool libre;
    bool conectada;
    bool interrupcion_pendiente;
    bool interrupcion_por_compactacion;
    t_pcb* pcb_actual;
    pthread_mutex_t mutex;
    sem_t sem_trabajo;
} t_cpu_conectada;

static t_list* lista_cpus;
static pthread_mutex_t mutex_lista_cpus;
static sem_t sem_cpus_libres;

static bool compactacion_en_curso = false;
static pthread_mutex_t mutex_compactacion;
static pthread_cond_t cond_fin_compactacion;

static int cpus_pendientes_desalojo_compactacion = 0;
static pthread_mutex_t mutex_desalojos_compactacion;
static pthread_cond_t cond_desalojos_compactacion;

// Colas globales
t_list* cola_block;
t_list* cola_susp_block;
t_list* cola_susp_ready;
t_queue* cola_ready;
t_queue* cola_new;
t_queue* cola_ready_fifo;
t_queue* cola_ready_rr;
t_queue** colas_ready_cmn;
t_list* cola_exec;
// Mutex para colas
pthread_mutex_t mutex_cola_block;
pthread_mutex_t mutex_cola_susp_block;
pthread_mutex_t mutex_cola_susp_ready;
pthread_mutex_t mutex_cola_ready;
pthread_mutex_t mutex_desuspension = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_cola_new;
pthread_mutex_t mutex_cola_ready_fifo;
pthread_mutex_t mutex_cola_ready_rr;
pthread_mutex_t* mutex_colas_ready_cmn;
pthread_mutex_t mutex_cola_exec;

sem_t sem_procesos_new;
sem_t sem_procesos_ready;
typedef struct {
    t_pcb* pcb;
    uint32_t tiempo_ms;
} t_sleep_args;
typedef struct {
    t_pcb* pcb;
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_stdout_args;
typedef struct {
    t_pcb* pcb;
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_stdin_args;

static int cargar_configuracion(char* config_path);
static t_planification_algorithm parsear_planification_algorithm(const char* valor);
static int parsear_queues_algorithms(const char* raw, t_algoritmo_cola** algoritmos, uint32_t* cantidad);
static void inicializar_colas_cmn(void);
static void destruir_colas_cmn(void);
static int conectar_a_memoria_notificaciones(void);
static void* hilo_escucha_notificaciones_memoria(void* arg);
static void disparar_bsod(void);
static void finalizar_todos_los_procesos_bsod(void);
static bool prioridad_en_rango(uint32_t prioridad);
static void inicializar_logger(void);
static int conectar_a_memoria(void);
static void iniciar_servidor(void);
static void* manejar_cliente(void* arg);
static void liberar_recursos(void);
static void validar_argumentos(int argc, char* argv[]);
static void abortar_sistema(const char* mensaje);
static void inicializar_sistema(char* config_path, char* proceso_inicial);
static void crear_procesos_iniciales(const char* spec);
static bool solo_digitos(const char* s);
static void encolar_en_ready_por_algoritmo(t_pcb* pcb);
static void conectar_e_iniciar_servidor(char* proceso_inicial);
static void inicializar_colas_y_mutex(void);
static void* hilo_suspension_timeout(void* arg);
static bool comparar_prioridad_tiempo(void* a, void* b);
static void* hilo_planificador_largo_plazo(void* arg);
static void iniciar_planificadores(void);
static void* hilo_planificador_corto_plazo(void* arg);
static t_pcb* obtener_siguiente_ready(void);
static void despachar_a_exec(t_pcb* pcb);
static void quitar_de_exec(t_pcb* pcb);
static void manejar_fin_rafaga(t_pcb* pcb, bool bloqueo, bool finalizo,bool seg_fault);
//static int enviar_proceso_a_cpu(t_pcb* pcb);
//static int recibir_respuesta_cpu(t_pcb* pcb, bool* bloqueo, bool* finalizo, bool* quantum);
static int enviar_proceso_a_cpu(t_cpu_conectada* cpu, t_pcb* pcb);
static int recibir_respuesta_cpu(t_cpu_conectada* cpu, t_pcb* pcb,bool* bloqueo, bool* finalizo, bool* quantum, bool* desalojado_por_compactacion, bool* seg_fault);
static void marcar_cpu_libre(t_cpu_conectada* cpu);
static void marcar_cpu_desconectada(t_cpu_conectada* cpu);
static void* hilo_cpu_dispatch(void* arg);
static t_cpu_conectada* registrar_cpu(int id_cpu, int socket_cpu);
static t_cpu_conectada* obtener_cpu_libre(void);
static void destruir_cpu(void* elemento);
static bool solicitar_interrupcion_cpu(t_cpu_conectada* cpu, bool por_compactacion);
static t_cpu_conectada* buscar_cpu_a_interrumpir_por_prioridad(t_pcb* pcb_ready);
static void evaluar_desalojo_por_prioridad(t_pcb* pcb_ready);

static char* recibir_string_de_cpu(int socket_cpu);
static int crear_proceso_en_memoria(uint32_t pid, const char* path_instrucciones);
//static void manejar_syscall(t_pcb* pcb, const char* nombre_syscall, const char* arg1, const char* arg2, bool* bloqueo, bool* finalizo);
static void manejar_syscall(t_cpu_conectada* cpu, t_pcb* pcb, const char* nombre_syscall, const char* arg1, const char* arg2, bool* bloqueo, bool* finalizo);

static void* hilo_sleep(void* arg);
static void iniciar_stdout(t_pcb* pcb, const char* arg1, const char* arg2);
static void* hilo_stdout(void* arg);static void guardar_socket_io(const char* tipo_io, int socket_cliente);
static void iniciar_stdin(t_pcb* pcb, const char* arg1, const char* arg2);
static void* hilo_stdin(void* arg);
static int obtener_socket_io(const char* tipo_io);
static bool enviar_int32_a_socket(int socket, int32_t valor);
static bool recibir_int32_de_socket(int socket, int32_t* valor);
static bool enviar_buffer_a_socket(int socket, const void* buffer, size_t tamanio);
static void desbloquear_proceso_por_io(t_pcb* pcb);
static void bloquear_proceso_io(t_pcb* pcb);
static bool pcb_esta_en_cola_block_unlocked(t_pcb* pcb);
static pthread_mutex_t* mutex_para_tipo_io(const char* tipo_io);
static bool enviar_solicitud_io(const char* tipo_io, int32_t operacion, int32_t pid,
                                int32_t tercer_campo, const void* payload, size_t payload_len,
                                int32_t* respuesta, int32_t* pid_respuesta);
static bool recibir_respuesta_io_stdin(int socket_io, int32_t* respuesta, int32_t* pid_respuesta,
                                       int32_t* tamanio_respuesta, char** texto);
static void manejar_mutex_create(const char* nombre_mutex);
static bool manejar_mutex_lock(t_pcb* pcb, const char* nombre_mutex);
static void manejar_mutex_unlock(t_pcb* pcb, const char* nombre_mutex);
static t_mutex_kernel* buscar_mutex_por_nombre(const char* nombre_mutex);
static void destruir_mutex_kernel(void* elemento);
static int crear_segmento_en_memoria(uint32_t pid, uint32_t id_segmento, uint32_t tamanio,
                                     uint32_t* base, uint32_t* limite);
static int eliminar_segmento_en_memoria(uint32_t pid, uint32_t id_segmento);
static int suspender_proceso_en_memoria(uint32_t pid);
static int desuspender_proceso_en_memoria(uint32_t pid);
static t_pcb* buscar_pcb_por_pid(uint32_t pid);
static void registrar_cambio_prioridad(t_pcb* pcb, uint32_t prioridad_anterior);
//static bool hay_proceso_mayor_prioridad_ready(t_pcb* pcb_en_exec);
static void* hilo_aging_cmn(void* arg);
static int solicitar_compactacion_memoria(void);
static int finalizar_proceso_en_memoria(uint32_t pid);

static void activar_compactacion(void);
static void finalizar_compactacion(void);
static void esperar_si_hay_compactacion(void);

static void reiniciar_contador_desalojos_compactacion(void);
static void incrementar_desalojo_compactacion_pendiente(void);
static void registrar_desalojo_compactacion_completado(void);
static void esperar_desalojos_por_compactacion(void);

static void solicitar_desalojo_cpus_por_compactacion(t_cpu_conectada* cpu_solicitante);
static int manejar_compactacion_scheduler(t_cpu_conectada* cpu_solicitante);

static void encolar_al_principio_ready(t_pcb* pcb);
static void queue_push_front(t_queue* cola, void* elemento);



/** Nombres de estado según el enunciado (logs obligatorios). */
static const char* estado_para_log(estado_proceso e) {
    switch (e) {
        case NEW:        return "NEW";
        case READY:      return "READY";
        case EXEC:       return "EXEC";
        case BLOCK:      return "BLOCK";
        case SUSP_BLOCK: return "SUSP. BLOCK";
        case SUSP_READY: return "SUSP. READY";
        case EXIT:       return "EXIT";
        default:         return "DESCONOCIDO";
    }
}

int main(int argc, char* argv[]) {
    validar_argumentos(argc, argv);
    inicializar_sistema(argv[1], argv[2]);
    conectar_e_iniciar_servidor(argv[2]);
    return EXIT_SUCCESS;
}

static void validar_argumentos(int argc, char* argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Path Proceso Inicial]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
}

static void inicializar_sistema(char* config_path, char* proceso_inicial) {
    (void)proceso_inicial;

    if (cargar_configuracion(config_path) != 0) {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        exit(EXIT_FAILURE);
    }

    inicializar_logger();
    log_info(logger, "Algoritmo de planificacion: %s",
             config_kernel->planification_algorithm == PLAN_FIFO ? "FIFO"
             : config_kernel->planification_algorithm == PLAN_RR ? "RR"
                                                                 : "CMN");
    inicializar_colas_y_mutex();
}

static bool solo_digitos(const char* s) {
    if (s == NULL || *s == '\0') {
        return false;
    }
    for (const char* p = s; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p)) {
            return false;
        }
    }
    return true;
}

static pthread_mutex_t mutex_proximo_pid = PTHREAD_MUTEX_INITIALIZER;
static uint32_t proximo_pid = 0; // Enunciado: el proceso inicial es el PID 0

static void registrar_pid_inicial(uint32_t pid) {
    pthread_mutex_lock(&mutex_proximo_pid);
    if (pid >= proximo_pid) {
        proximo_pid = pid + 1;
    }
    pthread_mutex_unlock(&mutex_proximo_pid);
}

static uint32_t asignar_nuevo_pid(void) {
    pthread_mutex_lock(&mutex_proximo_pid);
    uint32_t pid = proximo_pid++;
    pthread_mutex_unlock(&mutex_proximo_pid);
    return pid;
}

static int crear_proceso_dinamico(const char* path_instrucciones, uint32_t prioridad) {
    if (path_instrucciones == NULL || path_instrucciones[0] == '\0') {
        return -1;
    }

    uint32_t pid = asignar_nuevo_pid();

    if (crear_proceso_en_memoria(pid, path_instrucciones) != 0) {
        log_error(logger, "INIT_PROC: no se pudo crear proceso %s en Kernel Memory", path_instrucciones);
        return -1;
    }

    t_pcb* pcb = calloc(1, sizeof(t_pcb));
    if (pcb == NULL) {
        log_error(logger, "INIT_PROC: sin memoria para PCB de %s", path_instrucciones);
        return -1;
    }

    pcb->pid = pid;
    pcb->prioridad = prioridad;
    pcb->prioridad_original = prioridad;
    pcb->program_counter = 0;

    encolar_en_new(pcb);
    log_info(logger, "## INIT_PROC - PID: %u - Script: %s - Prioridad: %u", pid, path_instrucciones, prioridad);
    return 0;
}

static int crear_proceso_en_memoria(uint32_t pid, const char* path_instrucciones) {
    if (socket_kernel_memory < 0 || path_instrucciones == NULL) {
        return -1;
    }

    int operacion = OP_CREATE_PROCESS;
    int pid_int = (int)pid;
    int path_len = strlen(path_instrucciones);

    pthread_mutex_lock(&mutex_socket_kernel_memory);

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return -1;
    }

    if (send(socket_kernel_memory, &pid_int, sizeof(int), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return -1;
    }

    if (send(socket_kernel_memory, &path_len, sizeof(int), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return -1;
    }

    if (send(socket_kernel_memory, path_instrucciones, path_len, 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return -1;
    }

    int respuesta = 0;
    if (recv(socket_kernel_memory, &respuesta, sizeof(int), MSG_WAITALL) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return -1;
    }

    pthread_mutex_unlock(&mutex_socket_kernel_memory);

    if (respuesta != 1) {
        return -1;
    }

    return 0;
}

static void crear_procesos_iniciales(const char* spec) {
    if (spec == NULL || spec[0] == '\0') {
        log_info(logger, "Sin proceso inicial: no se crean PCBs de arranque");
        return;
    }

    if (solo_digitos(spec)) {
        int n = atoi(spec);
        if (n < 1) {
            n = 1;
        }
        if (n > 64) {
            n = 64;
        }

        log_info(logger, "Creando %d proceso(s) inicial(es) (argumento numerico)", n);

        for (int i = 1; i <= n; i++) {
            char path_instrucciones[64];
            snprintf(path_instrucciones, sizeof(path_instrucciones), "proceso%d", i);

            if (crear_proceso_en_memoria((uint32_t)i, path_instrucciones) != 0) {
                log_error(logger, "No se pudo crear el proceso %d en Kernel Memory", i);
                continue;
            }

            t_pcb* pcb = calloc(1, sizeof(t_pcb));
            if (pcb == NULL) {
                log_error(logger, "Sin memoria para PCB inicial");
                continue;
            }

            pcb->pid = (uint32_t)i;
            pcb->prioridad = 1;
            pcb->prioridad_original = 1;
            pcb->program_counter = 0;

            registrar_pid_inicial((uint32_t)i);
            encolar_en_new(pcb);
        }

        return;
    }

    // Consigna: el Path al Proceso Inicial es el PID 0 del sistema
    uint32_t pid = 0;

    if (crear_proceso_en_memoria(pid, spec) != 0) {
        log_error(logger, "No se pudo crear el proceso inicial en Kernel Memory: %s", spec);
        return;
    }

    t_pcb* pcb = calloc(1, sizeof(t_pcb));
    if (pcb == NULL) {
        log_error(logger, "Sin memoria para PCB inicial");
        return;
    }

    pcb->pid = pid;
    pcb->prioridad = 1;
    pcb->prioridad_original = 1;
    pcb->program_counter = 0;

    registrar_pid_inicial(pid);
    encolar_en_new(pcb);
}

static void inicializar_colas_y_mutex() {
    cola_block = list_create();
    cola_susp_block = list_create();
    cola_susp_ready = list_create();
    cola_ready = queue_create();
    cola_new = queue_create();
    cola_ready_fifo = queue_create();
    cola_ready_rr = queue_create();
    lista_cpus = list_create();
    colas_ready_cmn = NULL;
    mutex_colas_ready_cmn = NULL;
    if (config_kernel->planification_algorithm == PLAN_CMN) {
        inicializar_colas_cmn();
    }
    cola_exec = list_create();

    pthread_mutex_init(&mutex_cola_new, NULL);
    pthread_mutex_init(&mutex_cola_ready_fifo, NULL);
    pthread_mutex_init(&mutex_cola_ready_rr, NULL);
    pthread_mutex_init(&mutex_cola_exec, NULL);
    //pthread_mutex_init(&mutex_socket_cpu, NULL);
    pthread_mutex_init(&mutex_lista_cpus, NULL);
    pthread_mutex_init(&mutex_socket_kernel_memory, NULL);
    pthread_mutex_init(&mutex_sockets_io, NULL);
    pthread_mutex_init(&mutex_io_sleep, NULL);
    pthread_mutex_init(&mutex_io_stdout, NULL);
    pthread_mutex_init(&mutex_io_stdin, NULL);
    pthread_mutex_init(&mutex_cola_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_ready, NULL);
    pthread_mutex_init(&mutex_cola_ready, NULL);
    pthread_mutex_init(&mutex_compactacion, NULL);
    pthread_cond_init(&cond_fin_compactacion, NULL);

    pthread_mutex_init(&mutex_desalojos_compactacion, NULL);
    pthread_cond_init(&cond_desalojos_compactacion, NULL);
    sem_init(&sem_procesos_new, 0, 0);
    sem_init(&sem_procesos_ready, 0, 0);
    //sem_init(&sem_cpu_conectada, 0, 0);
    sem_init(&sem_cpus_libres, 0, 0);
}
static void iniciar_planificadores(void) {
    pthread_t hilo_largo_plazo;
    pthread_t hilo_corto_plazo;

    if (pthread_create(&hilo_largo_plazo, NULL, hilo_planificador_largo_plazo, NULL) != 0) {
        log_error(logger, "No se pudo crear el hilo de planificacion de largo plazo");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }

    if (pthread_create(&hilo_corto_plazo, NULL, hilo_planificador_corto_plazo, NULL) != 0) {
        log_error(logger, "No se pudo crear el hilo de planificacion de corto plazo");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }


    pthread_detach(hilo_largo_plazo);
    pthread_detach(hilo_corto_plazo);

    lista_mutex_kernel = list_create();
    pthread_mutex_init(&mutex_lista_mutex_kernel, NULL);
}
static bool prioridad_en_rango(uint32_t prioridad) {
    return config_kernel != NULL && prioridad < config_kernel->cantidad_colas;
}

static void encolar_en_ready_por_algoritmo(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pcb->estado = READY;
    pcb->tiempo_llegada_ready = time(NULL);

    if (config_kernel->planification_algorithm == PLAN_FIFO) {
        pthread_mutex_lock(&mutex_cola_ready_fifo);
        queue_push(cola_ready_fifo, pcb);
        pthread_mutex_unlock(&mutex_cola_ready_fifo);
    } else if (config_kernel->planification_algorithm == PLAN_RR) {
        pcb->quantum_restante = config_kernel->rr_quantum;
        pthread_mutex_lock(&mutex_cola_ready_rr);
        queue_push(cola_ready_rr, pcb);
        pthread_mutex_unlock(&mutex_cola_ready_rr);
    } else {
        if (!prioridad_en_rango(pcb->prioridad)) {
            log_error(logger,
                      "Proceso %d con prioridad %u fuera de rango (colas CMN: %u)",
                      pcb->pid, pcb->prioridad, config_kernel->cantidad_colas);
            return;
        }

        if (config_kernel->algoritmos_por_cola[pcb->prioridad] == COLA_RR) {
            pcb->quantum_restante = config_kernel->rr_quantum;
        }

        pthread_mutex_lock(&mutex_colas_ready_cmn[pcb->prioridad]);
        queue_push(colas_ready_cmn[pcb->prioridad], pcb);
        pthread_mutex_unlock(&mutex_colas_ready_cmn[pcb->prioridad]);
    }

    evaluar_desalojo_por_prioridad(pcb);
    sem_post(&sem_procesos_ready);
}
static void queue_push_front(t_queue* cola, void* elemento) {
    if (cola == NULL || elemento == NULL) {
        return;
    }

    t_queue* aux = queue_create();

    if (aux == NULL) {
        return;
    }

    queue_push(aux, elemento);

    while (!queue_is_empty(cola)) {
        queue_push(aux, queue_pop(cola));
    }

    while (!queue_is_empty(aux)) {
        queue_push(cola, queue_pop(aux));
    }

    queue_destroy(aux);
}
static void encolar_al_principio_ready(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pcb->estado = READY;
    pcb->tiempo_llegada_ready = time(NULL);

    if (config_kernel->planification_algorithm == PLAN_FIFO) {
        pthread_mutex_lock(&mutex_cola_ready_fifo);
        queue_push_front(cola_ready_fifo, pcb);
        pthread_mutex_unlock(&mutex_cola_ready_fifo);

    } else if (config_kernel->planification_algorithm == PLAN_RR) {
        pcb->quantum_restante = config_kernel->rr_quantum;

        pthread_mutex_lock(&mutex_cola_ready_rr);
        queue_push_front(cola_ready_rr, pcb);
        pthread_mutex_unlock(&mutex_cola_ready_rr);

    } else {
        if (!prioridad_en_rango(pcb->prioridad)) {
            log_error(logger,
                      "Proceso %u con prioridad %u fuera de rango en compactacion",
                      pcb->pid, pcb->prioridad);
            return;
        }

        if (config_kernel->algoritmos_por_cola[pcb->prioridad] == COLA_RR) {
            pcb->quantum_restante = config_kernel->rr_quantum;
        }

        pthread_mutex_lock(&mutex_colas_ready_cmn[pcb->prioridad]);
        queue_push_front(colas_ready_cmn[pcb->prioridad], pcb);
        pthread_mutex_unlock(&mutex_colas_ready_cmn[pcb->prioridad]);
    }

    sem_post(&sem_procesos_ready);
}

void encolar_en_new(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pcb->estado = NEW;
    pcb->tiempo_llegada_new = time(NULL);

    pthread_mutex_lock(&mutex_cola_new);
    queue_push(cola_new, pcb);
    pthread_mutex_unlock(&mutex_cola_new);

    log_info(logger, "## (%u) Se crea el proceso - Estado: NEW", pcb->pid);
    sem_post(&sem_procesos_new);
}
static void* hilo_planificador_largo_plazo(void* arg) {
    (void)arg;

    // NEW → READY sin límite (enunciado: procesos inician sin memoria asignada).
    while (1) {
        sem_wait(&sem_procesos_new);

        pthread_mutex_lock(&mutex_cola_new);
        t_pcb* pcb = queue_pop(cola_new);
        pthread_mutex_unlock(&mutex_cola_new);

        if (pcb == NULL) {
            continue;
        }

        encolar_en_ready_por_algoritmo(pcb);

        log_info(logger, "## (%u) Pasa del estado NEW al estado READY", pcb->pid);
    }

    return NULL;
}
static t_pcb* obtener_siguiente_ready(void) {
    t_pcb* pcb = NULL;

    if (config_kernel->planification_algorithm == PLAN_FIFO) {
        pthread_mutex_lock(&mutex_cola_ready_fifo);
        if (!queue_is_empty(cola_ready_fifo)) {
            pcb = queue_pop(cola_ready_fifo);
        }
        pthread_mutex_unlock(&mutex_cola_ready_fifo);
    } else if (config_kernel->planification_algorithm == PLAN_RR) {
        pthread_mutex_lock(&mutex_cola_ready_rr);
        if (!queue_is_empty(cola_ready_rr)) {
            pcb = queue_pop(cola_ready_rr);
        }
        pthread_mutex_unlock(&mutex_cola_ready_rr);
    } else {
        for (uint32_t nivel = 0; nivel < config_kernel->cantidad_colas; nivel++) {
            pthread_mutex_lock(&mutex_colas_ready_cmn[nivel]);
            if (!queue_is_empty(colas_ready_cmn[nivel])) {
                pcb = queue_pop(colas_ready_cmn[nivel]);
            }
            pthread_mutex_unlock(&mutex_colas_ready_cmn[nivel]);
            if (pcb != NULL) {
                break;
            }
        }
    }

    return pcb;
}

static void despachar_a_exec(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pcb->estado = EXEC;

    pthread_mutex_lock(&mutex_cola_exec);
    list_add(cola_exec, pcb);
    pthread_mutex_unlock(&mutex_cola_exec);

    log_info(logger, "## (%u) Pasa del estado READY al estado EXEC", pcb->pid);
}

static void quitar_de_exec(t_pcb* pcb) {
    pthread_mutex_lock(&mutex_cola_exec);
    list_remove_element(cola_exec, pcb);
    pthread_mutex_unlock(&mutex_cola_exec);
}

/*static void manejar_fin_rafaga(t_pcb* pcb, bool bloqueo, bool finalizo,bool seg_fault) {
    if (pcb == NULL) {
        return;
    }

    quitar_de_exec(pcb);

    if (finalizo) {
        log_info(logger, "## (%u) Pasa del estado EXEC al estado EXIT", pcb->pid);
        pcb->estado = EXIT;
        log_info(logger, "## (%u) finalizó su ejecución con motivo de FIN_DE_EJECUCION", pcb->pid);
        intentar_desuspender_procesos();
        free(pcb);
        return;
    }

    if (bloqueo) {
        log_info(logger, "## (%u) Pasa del estado EXEC al estado BLOCK", pcb->pid);
        bloquear_proceso(pcb);
        return;
    }

    encolar_en_ready_por_algoritmo(pcb);
    log_info(logger, "## (%u) Pasa del estado EXEC al estado READY", pcb->pid);
}*/

static void manejar_fin_rafaga(
	t_pcb* pcb,
	bool bloqueo,
	bool finalizo,
	bool seg_fault)
{
	if (pcb == NULL) {
		return;
	}

	quitar_de_exec(pcb);

	if (finalizo) {
		uint32_t pid = pcb->pid;

		log_info(
			logger,
			"## (%u) Pasa del estado EXEC al estado EXIT",
			pid
		);

		pcb->estado = EXIT;

		int resultado_memoria =
			finalizar_proceso_en_memoria(pid);

		if (resultado_memoria == MEM_RESULT_OK) {
			intentar_desuspender_procesos();
		} else {
			log_error(
				logger,
				"No se pudo finalizar el PID %u en Kernel Memory",
				pid
			);
		}

		const char *motivo = seg_fault
			? "SEG_FAULT"
			: "FIN_DE_EJECUCION";

		log_info(
			logger,
			"## (%u) finalizó su ejecución con motivo de %s",
			pid,
			motivo
		);

		free(pcb);
		return;
	}

	if (bloqueo) {
		log_info(
			logger,
			"## (%u) Pasa del estado EXEC al estado BLOCK",
			pcb->pid
		);

		bloquear_proceso(pcb);
		return;
	}

	encolar_en_ready_por_algoritmo(pcb);

	log_info(
		logger,
		"## (%u) Pasa del estado EXEC al estado READY",
		pcb->pid
	);
}

/*static void* hilo_planificador_corto_plazo(void* arg) {
    (void)arg;

    while (1) {
        sem_wait(&sem_procesos_ready);

        t_pcb* pcb = obtener_siguiente_ready();
        if (pcb == NULL) {
            sem_post(&sem_procesos_ready);
            continue;
        }

        despachar_a_exec(pcb);

        while (1) {
            if (enviar_proceso_a_cpu(pcb) != 0) {
                log_error(logger, "No se pudo enviar el proceso %u a CPU", pcb->pid);
                quitar_de_exec(pcb);
                encolar_en_ready_por_algoritmo(pcb);
                break;
            }

            bool bloqueo = false;
            bool finalizo = false;
            bool quantum = false;

            if (recibir_respuesta_cpu(pcb, &bloqueo, &finalizo, &quantum) != 0) {
                log_error(logger, "No se pudo recibir respuesta de CPU para el proceso %u", pcb->pid);
                quitar_de_exec(pcb);
                encolar_en_ready_por_algoritmo(pcb);
                break;
            }

            if (finalizo) {
                manejar_fin_rafaga(pcb, false, true);
                break;
            }

            if (bloqueo) {
                manejar_fin_rafaga(pcb, true, false);
                break;
            }

            if (quantum) {
                quitar_de_exec(pcb);
                encolar_en_ready_por_algoritmo(pcb);
                log_info(logger, "## (%u) Pasa del estado EXEC al estado READY", pcb->pid);
                break;
            }

            if (hay_proceso_mayor_prioridad_ready(pcb)) {
                quitar_de_exec(pcb);
                encolar_en_ready_por_algoritmo(pcb);
                log_info(logger, "## (%u) Pasa del estado EXEC al estado READY", pcb->pid);
                break;
            }

           // Syscall no bloqueante o fin de rafaga CPU: seguir en EXEC 
        }
    }

    return NULL;
}*/

static void* hilo_planificador_corto_plazo(void* arg) {
    (void)arg;

    while (1) {
        sem_wait(&sem_procesos_ready);
        sem_wait(&sem_cpus_libres);

        esperar_si_hay_compactacion();

        t_pcb* pcb = obtener_siguiente_ready();

        if (pcb == NULL) {
            sem_post(&sem_cpus_libres);
            continue;
        }

        t_cpu_conectada* cpu = obtener_cpu_libre();

        if (cpu == NULL) {
            encolar_en_ready_por_algoritmo(pcb); // devuelve el proceso a READY
            sem_post(&sem_cpus_libres);          // devuelve la CPU libre al semáforo
            continue;
        }

        esperar_si_hay_compactacion();
        despachar_a_exec(pcb);

        pthread_mutex_lock(&cpu->mutex);
        cpu->pcb_actual = pcb;
        pthread_mutex_unlock(&cpu->mutex);

        if (enviar_proceso_a_cpu(cpu, pcb) != 0) {
            log_error(logger, "No se pudo enviar el proceso %u a CPU %d", pcb->pid, cpu->id_cpu);

            quitar_de_exec(pcb);

            pthread_mutex_lock(&cpu->mutex);
            cpu->pcb_actual = NULL;
            pthread_mutex_unlock(&cpu->mutex);

            encolar_en_ready_por_algoritmo(pcb);
            marcar_cpu_desconectada(cpu);

            continue;
        }

        sem_post(&cpu->sem_trabajo);
    }

    return NULL;
}



static void conectar_e_iniciar_servidor(char* proceso_inicial) {
    if (conectar_a_memoria() != 0) {
        log_error(logger, "Error al conectar con Kernel Memory");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
    iniciar_planificadores();

    if (conectar_a_memoria_notificaciones() != 0) {
        log_error(logger, "Error al conectar el canal de notificaciones con Kernel Memory");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
    pthread_t hilo_notif;
    if (pthread_create(&hilo_notif, NULL, hilo_escucha_notificaciones_memoria, NULL) != 0) {
        log_error(logger, "No se pudo crear el hilo de escucha de notificaciones de memoria");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
    pthread_detach(hilo_notif);

    crear_procesos_iniciales(proceso_inicial);
    iniciar_servidor();

}



static t_planification_algorithm parsear_planification_algorithm(const char* valor) {
    if (valor == NULL) {
        return PLAN_FIFO;
    }
    if (strcmp(valor, "RR") == 0) {
        return PLAN_RR;
    }
    if (strcmp(valor, "CMN") == 0) {
        return PLAN_CMN;
    }
    return PLAN_FIFO;
}

static int parsear_queues_algorithms(const char* raw, t_algoritmo_cola** algoritmos, uint32_t* cantidad) {
    if (raw == NULL || algoritmos == NULL || cantidad == NULL) {
        return -1;
    }

    char* copia = strdup(raw);
    if (copia == NULL) {
        return -1;
    }

    size_t len = strlen(copia);
    if (len >= 2 && copia[0] == '[' && copia[len - 1] == ']') {
        copia[len - 1] = '\0';
        memmove(copia, copia + 1, len - 1);
    }

    uint32_t count = 1;
    for (char* p = copia; *p != '\0'; p++) {
        if (*p == ',') {
            count++;
        }
    }

    t_algoritmo_cola* lista = calloc(count, sizeof(t_algoritmo_cola));
    if (lista == NULL) {
        free(copia);
        return -1;
    }

    uint32_t idx = 0;
    char* token = strtok(copia, ",");
    while (token != NULL && idx < count) {
        while (*token == ' ') {
            token++;
        }
        lista[idx] = (strcmp(token, "RR") == 0) ? COLA_RR : COLA_FIFO;
        idx++;
        token = strtok(NULL, ",");
    }

    free(copia);

    if (idx == 0) {
        free(lista);
        return -1;
    }

    *algoritmos = lista;
    *cantidad = idx;
    return 0;
}

static void inicializar_colas_cmn(void) {
    uint32_t n = config_kernel->cantidad_colas;
    colas_ready_cmn = calloc(n, sizeof(t_queue*));
    mutex_colas_ready_cmn = calloc(n, sizeof(pthread_mutex_t));
    if (colas_ready_cmn == NULL || mutex_colas_ready_cmn == NULL) {
        fprintf(stderr, "Sin memoria para colas CMN\n");
        exit(EXIT_FAILURE);
    }

    for (uint32_t i = 0; i < n; i++) {
        colas_ready_cmn[i] = queue_create();
        pthread_mutex_init(&mutex_colas_ready_cmn[i], NULL);
    }
}

static void destruir_colas_cmn(void) {
    if (colas_ready_cmn == NULL || mutex_colas_ready_cmn == NULL || config_kernel == NULL) {
        return;
    }

    uint32_t n = config_kernel->cantidad_colas;
    for (uint32_t i = 0; i < n; i++) {
        queue_destroy(colas_ready_cmn[i]);
        pthread_mutex_destroy(&mutex_colas_ready_cmn[i]);
    }

    free(colas_ready_cmn);
    free(mutex_colas_ready_cmn);
    colas_ready_cmn = NULL;
    mutex_colas_ready_cmn = NULL;
}

static int cargar_configuracion(char* config_path) {
    t_config* config = config_create(config_path);
    if (config == NULL) {
        return -1;
    }

    config_kernel = calloc(1, sizeof(t_config_kernel));
    if (config_kernel == NULL) {
        config_destroy(config);
        return -1;
    }

    const char* log_level = config_get_string_value(config, "LOG_LEVEL");
    const char* ip_memoria = config_get_string_value(config, "IP_MEMORIA");
    const char* puerto_memoria = config_get_string_value(config, "PUERTO_MEMORIA");
    const char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    const char* planification_algorithm = config_get_string_value(config, "PLANIFICATION_ALGORITHM");
    const char* queues_algorithms = config_get_string_value(config, "QUEUES_ALGORITHMS");
    const char* queue_preemption = config_get_string_value(config, "QUEUE_PREEMPTION");
    int suspension_timeout = config_get_int_value(config, "SUSPENSION_TIMEOUT");
    int rr_quantum = config_has_property(config, "RR_QUANTUM")
        ? config_get_int_value(config, "RR_QUANTUM")
        : (config_has_property(config, "RR_QUANTUM_MS") ? config_get_int_value(config, "RR_QUANTUM_MS")
                                                        : 1500);

    if (log_level == NULL || ip_memoria == NULL || puerto_memoria == NULL ||
        puerto_escucha == NULL || planification_algorithm == NULL) {
        config_destroy(config);
        free(config_kernel);
        config_kernel = NULL;
        return -1;
    }

    config_kernel->log_level = strdup(log_level);
    config_kernel->ip_memoria = strdup(ip_memoria);
    config_kernel->puerto_memoria = strdup(puerto_memoria);
    config_kernel->puerto_escucha = strdup(puerto_escucha);
    config_kernel->suspension_timeout = suspension_timeout;
    config_kernel->planification_algorithm = parsear_planification_algorithm(planification_algorithm);
    config_kernel->rr_quantum = rr_quantum > 0 ? (uint32_t)rr_quantum : 1500;
    config_kernel->queue_preemption =
        queue_preemption != NULL && strcmp(queue_preemption, "TRUE") == 0;
    config_kernel->algoritmos_por_cola = NULL;
    config_kernel->cantidad_colas = 0;

    if (config_kernel->planification_algorithm == PLAN_CMN) {
        if (queues_algorithms == NULL ||
            parsear_queues_algorithms(queues_algorithms, &config_kernel->algoritmos_por_cola,
                                      &config_kernel->cantidad_colas) != 0) {
            config_destroy(config);
            free(config_kernel->log_level);
            free(config_kernel->ip_memoria);
            free(config_kernel->puerto_memoria);
            free(config_kernel->puerto_escucha);
            free(config_kernel);
            config_kernel = NULL;
            return -1;
        }
    }

    config_destroy(config);
    return 0;
}

static void inicializar_logger(void) {
    logger = log_create("kernel_scheduler.log", "KERNEL_SCHEDULER", true,
                        log_level_from_string(config_kernel->log_level));
}

static int conectar_a_memoria(void) {
    socket_kernel_memory = crear_conexion(config_kernel->ip_memoria, config_kernel->puerto_memoria);
    if (socket_kernel_memory < 0) {
        return -1;
    }
    int operacion = OP_HANDSHAKE_SCHEDULER;
    ssize_t enviados = send(socket_kernel_memory, &operacion, sizeof(operacion), 0);
    if (enviados != sizeof(operacion)) {
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
        return -1;
    }
    log_info(logger, "## Conectado a Kernel Memory");
    return 0;
}
static int conectar_a_memoria_notificaciones(void) {
    socket_notif_memoria = crear_conexion(config_kernel->ip_memoria, config_kernel->puerto_memoria);
    if (socket_notif_memoria < 0) {
        return -1;
    }
    int operacion = OP_HANDSHAKE_SCHEDULER_NOTIF;
    if (send(socket_notif_memoria, &operacion, sizeof(operacion), 0) != sizeof(operacion)) {
        close(socket_notif_memoria);
        socket_notif_memoria = -1;
        return -1;
    }
    return 0;
}
static void* hilo_escucha_notificaciones_memoria(void* arg) {
    (void)arg;

    int operacion;
    while (recv(socket_notif_memoria, &operacion, sizeof(int), MSG_WAITALL) > 0) {
        switch (operacion) {
            case OP_MEMORY_ADDED:
                // Se conecto un Memory Stick nuevo: el mediano plazo intenta desuspender
                log_info(logger, "## Kernel Memory informo memoria disponible");
                intentar_desuspender_procesos();
                break;

            case OP_MEMORY_CORRUPTED:
                // Se desconecto un Memory Stick: memoria corrupta -> BSOD
                disparar_bsod();
                break;

            default:
                log_warning(logger, "Notificacion de memoria desconocida: %d", operacion);
                break;
        }
    }

    log_warning(logger, "Se cerro el canal de notificaciones con Kernel Memory");
    return NULL;
}

static void finalizar_pcb_bsod(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }
    log_info(logger, "## (%u) finalizó su ejecución con motivo de BSOD", pcb->pid);
    free(pcb);
}

static void drenar_queue_bsod(t_queue* cola, pthread_mutex_t* mtx) {
    if (cola == NULL) {
        return;
    }
    pthread_mutex_lock(mtx);
    while (!queue_is_empty(cola)) {
        finalizar_pcb_bsod(queue_pop(cola));
    }
    pthread_mutex_unlock(mtx);
}

static void drenar_lista_bsod(t_list* lista, pthread_mutex_t* mtx) {
    if (lista == NULL) {
        return;
    }
    pthread_mutex_lock(mtx);
    while (list_size(lista) > 0) {
        finalizar_pcb_bsod(list_remove(lista, 0));
    }
    pthread_mutex_unlock(mtx);
}

static void finalizar_todos_los_procesos_bsod(void) {
    drenar_queue_bsod(cola_new, &mutex_cola_new);
    drenar_queue_bsod(cola_ready_fifo, &mutex_cola_ready_fifo);
    drenar_queue_bsod(cola_ready_rr, &mutex_cola_ready_rr);

    if (colas_ready_cmn != NULL) {
        for (uint32_t i = 0; i < config_kernel->cantidad_colas; i++) {
            drenar_queue_bsod(colas_ready_cmn[i], &mutex_colas_ready_cmn[i]);
        }
    }

    drenar_lista_bsod(cola_exec, &mutex_cola_exec);
    drenar_lista_bsod(cola_block, &mutex_cola_block);
    drenar_lista_bsod(cola_susp_block, &mutex_cola_susp_block);
    drenar_lista_bsod(cola_susp_ready, &mutex_cola_susp_ready);
}

static void disparar_bsod(void) {
    pthread_mutex_lock(&mutex_bsod);
    if (bsod_en_curso) {              // evita re-entrar si llegan 2 avisos
        pthread_mutex_unlock(&mutex_bsod);
        return;
    }
    bsod_en_curso = true;
    pthread_mutex_unlock(&mutex_bsod);

    log_error(logger, "## Se detectó corrupción en memoria - Iniciando Blue Screen of Death (BSOD)");
    finalizar_todos_los_procesos_bsod();
    log_error(logger, "## Kernel Scheduler finalizado con motivo de BSOD");

    exit(EXIT_FAILURE);
}

static int crear_segmento_en_memoria(uint32_t pid, uint32_t id_segmento, uint32_t tamanio,
                                     uint32_t* base, uint32_t* limite) {
    if (socket_kernel_memory < 0 || base == NULL || limite == NULL) {
        return MEM_RESULT_ERROR;
    }

    int operacion  = OP_CREATE_SEGMENT;
    int pid_int    = (int)pid;
    int id_seg_int = (int)id_segmento;

    pthread_mutex_lock(&mutex_socket_kernel_memory);

    if (send(socket_kernel_memory, &operacion,  sizeof(int),      0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }
    if (send(socket_kernel_memory, &pid_int,    sizeof(int),      0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }
    if (send(socket_kernel_memory, &id_seg_int, sizeof(int),      0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }
    if (send(socket_kernel_memory, &tamanio,    sizeof(uint32_t), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }

    int resultado = MEM_RESULT_ERROR;
    if (recv(socket_kernel_memory, &resultado, sizeof(int), MSG_WAITALL) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }

    if (resultado == MEM_RESULT_OK) {
        if (recv(socket_kernel_memory, base,   sizeof(uint32_t), MSG_WAITALL) <= 0) {
            pthread_mutex_unlock(&mutex_socket_kernel_memory);
            return MEM_RESULT_ERROR;
        }
        if (recv(socket_kernel_memory, limite, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            pthread_mutex_unlock(&mutex_socket_kernel_memory);
            return MEM_RESULT_ERROR;
        }
    }

    pthread_mutex_unlock(&mutex_socket_kernel_memory);
    return resultado;
}

static int eliminar_segmento_en_memoria(uint32_t pid, uint32_t id_segmento) {
    if (socket_kernel_memory < 0) return MEM_RESULT_ERROR;

    int operacion  = OP_DELETE_SEGMENT;
    int pid_int    = (int)pid;
    int id_seg_int = (int)id_segmento;

    pthread_mutex_lock(&mutex_socket_kernel_memory);

    if (send(socket_kernel_memory, &operacion,  sizeof(int), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }
    if (send(socket_kernel_memory, &pid_int,    sizeof(int), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }
    if (send(socket_kernel_memory, &id_seg_int, sizeof(int), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }

    int resultado = MEM_RESULT_ERROR;
    if (recv(socket_kernel_memory, &resultado, sizeof(int), MSG_WAITALL) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }

    pthread_mutex_unlock(&mutex_socket_kernel_memory);
    return resultado;
}

static int solicitar_compactacion_memoria(void)
{
    if (socket_kernel_memory < 0) {
        return MEM_RESULT_ERROR;
    }

    int operacion = OP_COMPACT_MEMORY;
    int resultado = MEM_RESULT_ERROR;

    pthread_mutex_lock(&mutex_socket_kernel_memory);

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }

    if (recv(socket_kernel_memory, &resultado, sizeof(int), MSG_WAITALL) <= 0) {
        pthread_mutex_unlock(&mutex_socket_kernel_memory);
        return MEM_RESULT_ERROR;
    }

    pthread_mutex_unlock(&mutex_socket_kernel_memory);

    return resultado;
}

static int enviar_operacion_memoria_pid(int operacion, uint32_t pid, int* resultado) {
    if (socket_kernel_memory < 0 || resultado == NULL) {
        return -1;
    }

    int pid_int = (int)pid;

    pthread_mutex_lock(&mutex_socket_kernel_memory);

    bool ok = send(socket_kernel_memory, &operacion, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, &pid_int, sizeof(int), 0) > 0 &&
              recv(socket_kernel_memory, resultado, sizeof(int), MSG_WAITALL) > 0;

    pthread_mutex_unlock(&mutex_socket_kernel_memory);

    return ok ? 0 : -1;
}

static int finalizar_proceso_en_memoria(uint32_t pid)
{
	int resultado = MEM_RESULT_ERROR;

	if (enviar_operacion_memoria_pid(
			OP_FINALIZE_PROCESS,
			pid,
			&resultado) != 0) {
		return MEM_RESULT_ERROR;
	}

	return resultado;
}

static int leer_memoria_desde_km(uint32_t pid, uint32_t direccion_fisica, uint32_t tamanio, void* buffer) {
    if (socket_kernel_memory < 0 || buffer == NULL || tamanio == 0) {
        return MEM_RESULT_ERROR;
    }

    int operacion = OP_READ_MEMORY_MOCK;
    int pid_int = (int)pid;
    int dir_int = (int)direccion_fisica;
    int tam_int = (int)tamanio;
    int respuesta = 0;

    pthread_mutex_lock(&mutex_socket_kernel_memory);

    bool ok = send(socket_kernel_memory, &operacion, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, &pid_int, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, &dir_int, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, &tam_int, sizeof(int), 0) > 0 &&
              recv(socket_kernel_memory, &respuesta, sizeof(int), MSG_WAITALL) > 0;

    if (ok && respuesta == 1) {
        ok = recv(socket_kernel_memory, buffer, (size_t)tam_int, MSG_WAITALL) == tam_int;
    }

    pthread_mutex_unlock(&mutex_socket_kernel_memory);

    return ok && respuesta == 1 ? MEM_RESULT_OK : MEM_RESULT_ERROR;
}

static int escribir_memoria_en_km(uint32_t pid, uint32_t direccion_fisica, uint32_t tamanio, const void* buffer) {
    if (socket_kernel_memory < 0 || buffer == NULL || tamanio == 0) {
        return MEM_RESULT_ERROR;
    }

    int operacion = OP_WRITE_MEMORY_MOCK;
    int pid_int = (int)pid;
    int dir_int = (int)direccion_fisica;
    int tam_int = (int)tamanio;
    int respuesta = 0;

    pthread_mutex_lock(&mutex_socket_kernel_memory);

    bool ok = send(socket_kernel_memory, &operacion, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, &pid_int, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, &dir_int, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, &tam_int, sizeof(int), 0) > 0 &&
              send(socket_kernel_memory, buffer, (size_t)tam_int, 0) == tam_int &&
              recv(socket_kernel_memory, &respuesta, sizeof(int), MSG_WAITALL) > 0;

    pthread_mutex_unlock(&mutex_socket_kernel_memory);

    return ok && respuesta == 1 ? MEM_RESULT_OK : MEM_RESULT_ERROR;
}

static int suspender_proceso_en_memoria(uint32_t pid) {
    int resultado = MEM_RESULT_ERROR;

    if (enviar_operacion_memoria_pid(OP_SUSPEND_PROCESS, pid, &resultado) != 0) {
        return MEM_RESULT_ERROR;
    }

    return resultado;
}

static int desuspender_proceso_en_memoria(uint32_t pid) {
    int resultado = MEM_RESULT_ERROR;

    if (enviar_operacion_memoria_pid(OP_DESUSPEND_PROCESS, pid, &resultado) != 0) {
        return MEM_RESULT_ERROR;
    }

    return resultado;
}

static void iniciar_servidor(void) {
    int socket_servidor = tcp_iniciar_servidor(config_kernel->puerto_escucha);
    if (socket_servidor < 0) {
        log_error(logger, "No se pudo iniciar el servidor de Kernel Scheduler");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }

    log_info(logger, "Servidor de Kernel Scheduler escuchando en puerto %s", config_kernel->puerto_escucha);

    while (1) {
        int socket_cliente = tcp_esperar_cliente(socket_servidor);
        if (socket_cliente < 0) {
            log_error(logger, "Error al aceptar conexión entrante");
            continue;
        }

        int* cliente_socket = malloc(sizeof(int));
        if (cliente_socket == NULL) {
            close(socket_cliente);
            continue;
        }

        *cliente_socket = socket_cliente;
        pthread_t hilo_cliente;
        if (pthread_create(&hilo_cliente, NULL, manejar_cliente, cliente_socket) != 0) {
            log_error(logger, "Error al crear hilo para cliente");
            close(socket_cliente);
            free(cliente_socket);
            continue;
        }
        pthread_detach(hilo_cliente);
    }

    close(socket_servidor);
}

static void* manejar_cliente(void* arg) {
    int socket_cliente = *(int*)arg;
    free(arg);

    int operacion;
    ssize_t bytes_recibidos = recv(socket_cliente, &operacion, sizeof(operacion), 0);

    if (bytes_recibidos <= 0) {
        abortar_sistema("Se perdió la conexión con el módulo. Abortando sistema...");
        return NULL;
    }

    if (bytes_recibidos == sizeof(operacion)) {
        if (operacion == OP_HANDSHAKE_CPU) {
            int id_cpu;
            bytes_recibidos = recv(socket_cliente, &id_cpu, sizeof(id_cpu), 0);

            if (bytes_recibidos <= 0) {
                abortar_sistema("Se perdió la conexión con el módulo. Abortando sistema...");
                return NULL;
            }

            if (bytes_recibidos == sizeof(id_cpu)) {
                t_cpu_conectada* cpu = registrar_cpu(id_cpu, socket_cliente);

                if (cpu == NULL) {
                    log_error(logger, "No se pudo registrar CPU %d", id_cpu);
                    close(socket_cliente);
                    return NULL;
                }

                log_info(logger, "## CPU %u Conectada", (uint32_t)id_cpu);

                pthread_t hilo_cpu;

                if (pthread_create(&hilo_cpu, NULL, hilo_cpu_dispatch, cpu) != 0) {
                    log_error(logger, "No se pudo crear hilo para CPU %d", id_cpu);
                    marcar_cpu_desconectada(cpu);
                    return NULL;
                }

                pthread_detach(hilo_cpu);

                return NULL;
            }

        } else if (operacion == OP_HANDSHAKE_IO) {
            int32_t longitud_tipo;
            bytes_recibidos = recv(socket_cliente, &longitud_tipo, sizeof(longitud_tipo), 0);

            if (bytes_recibidos == (ssize_t)sizeof(longitud_tipo) && longitud_tipo > 0) {
                char* tipo_io = malloc((size_t)longitud_tipo + 1);

                if (tipo_io == NULL) {
                    abortar_sistema("Error de memoria al reservar buffer de IO");
                    return NULL;
                }

                ssize_t recibidos_tipo = recv(socket_cliente, tipo_io, (size_t)longitud_tipo, 0);
                if (recibidos_tipo <= 0) {
                    free(tipo_io);
                    abortar_sistema("Se perdió la conexión con el módulo. Abortando sistema...");
                    return NULL;
                }

                tipo_io[longitud_tipo] = '\0';
                log_info(logger, "## IO conectada (tipo=%s)", tipo_io);
                guardar_socket_io(tipo_io, socket_cliente);
                free(tipo_io);
                return NULL;
            } else {
                log_error(logger, "Handshake IO invalido");
            }
        }
    }

    close(socket_cliente);
    return NULL;
}
static void marcar_cpu_libre(t_cpu_conectada* cpu) {
    if (cpu == NULL) {
        return;
    }

    pthread_mutex_lock(&cpu->mutex);

    if (cpu->conectada) {
        cpu->pcb_actual = NULL;
        cpu->libre = true;
        cpu->interrupcion_pendiente = false;
        cpu->interrupcion_por_compactacion = false;
        pthread_mutex_unlock(&cpu->mutex);

        sem_post(&sem_cpus_libres);
        return;
    }

    pthread_mutex_unlock(&cpu->mutex);
}
static void marcar_cpu_desconectada(t_cpu_conectada* cpu) {
    if (cpu == NULL) {
        return;
    }

    pthread_mutex_lock(&cpu->mutex);

    cpu->conectada = false;
    cpu->libre = false;
    cpu->interrupcion_pendiente = false;
    cpu->interrupcion_por_compactacion = false;
    cpu->pcb_actual = NULL;

    if (cpu->socket >= 0) {
        close(cpu->socket);
        cpu->socket = -1;
    }

    pthread_mutex_unlock(&cpu->mutex);
}

static t_cpu_conectada* registrar_cpu(int id_cpu, int socket_cpu) {
    t_cpu_conectada* cpu = calloc(1, sizeof(t_cpu_conectada));

    if (cpu == NULL) {
        return NULL;
    }

    cpu->id_cpu = id_cpu;
    cpu->socket = socket_cpu;
    cpu->libre = true;
    cpu->conectada = true;
    cpu->interrupcion_pendiente = false;
    cpu->interrupcion_por_compactacion = false;
    cpu->pcb_actual = NULL;

    pthread_mutex_init(&cpu->mutex, NULL);
    sem_init(&cpu->sem_trabajo, 0, 0);

    pthread_mutex_lock(&mutex_lista_cpus);
    list_add(lista_cpus, cpu);
    pthread_mutex_unlock(&mutex_lista_cpus);

    /*
     * Avisamos que hay una CPU libre disponible.
     * Esto despierta al planificador corto cuando esté esperando CPU.
     */
    sem_post(&sem_cpus_libres);

    return cpu;
}
static t_cpu_conectada* obtener_cpu_libre(void) {
    t_cpu_conectada* cpu_encontrada = NULL;

    pthread_mutex_lock(&mutex_lista_cpus);

    for (int i = 0; i < list_size(lista_cpus); i++) {
        t_cpu_conectada* cpu = list_get(lista_cpus, i);

        pthread_mutex_lock(&cpu->mutex);

        if (cpu->conectada && cpu->libre) {
            cpu->libre = false;
            cpu_encontrada = cpu;
            pthread_mutex_unlock(&cpu->mutex);
            break;
        }

        pthread_mutex_unlock(&cpu->mutex);
    }

    pthread_mutex_unlock(&mutex_lista_cpus);

    return cpu_encontrada;
}
static bool solicitar_interrupcion_cpu(t_cpu_conectada* cpu, bool por_compactacion){
    
    if (cpu == NULL) {
        return false;
    }

    pthread_mutex_lock(&cpu->mutex);

    if (!cpu->conectada || cpu->socket < 0 || cpu->libre || cpu->pcb_actual == NULL) {
        pthread_mutex_unlock(&cpu->mutex);
        return false;
    }

    if (cpu->interrupcion_pendiente) {
        pthread_mutex_unlock(&cpu->mutex);
        return false;
    }

    int socket_cpu = cpu->socket;
    uint32_t pid = cpu->pcb_actual->pid;
    cpu->interrupcion_pendiente = true;
    cpu->interrupcion_por_compactacion = por_compactacion;

    pthread_mutex_unlock(&cpu->mutex);

    int operacion = OP_CPU_INTERRUPT;

    if (send(socket_cpu, &operacion, sizeof(int), 0) <= 0) {
        log_error(logger, "No se pudo enviar interrupción a CPU %d", cpu->id_cpu);
        marcar_cpu_desconectada(cpu);
        return false;
    }

    log_info(logger, "## (%u) - Se envía interrupción a CPU %d", pid, cpu->id_cpu);

    return true;
}
static t_cpu_conectada* buscar_cpu_a_interrumpir_por_prioridad(t_pcb* pcb_ready) {
    if (pcb_ready == NULL ||
        config_kernel == NULL ||
        !config_kernel->queue_preemption ||
        config_kernel->planification_algorithm != PLAN_CMN) {
        return NULL;
    }

    t_cpu_conectada* cpu_elegida = NULL;
    uint32_t peor_prioridad_encontrada = pcb_ready->prioridad;
    bool hay_cpu_libre = false;

    pthread_mutex_lock(&mutex_lista_cpus);

    for (int i = 0; i < list_size(lista_cpus); i++) {
        t_cpu_conectada* cpu = list_get(lista_cpus, i);

        pthread_mutex_lock(&cpu->mutex);

        if (cpu->conectada && cpu->libre) {
            hay_cpu_libre = true;
        }

        t_pcb* pcb_exec = cpu->pcb_actual;

        if (cpu->conectada &&
            !cpu->libre &&
            !cpu->interrupcion_pendiente &&
            pcb_exec != NULL &&
            pcb_exec->prioridad > pcb_ready->prioridad) {

            if (cpu_elegida == NULL || pcb_exec->prioridad > peor_prioridad_encontrada) {
                cpu_elegida = cpu;
                peor_prioridad_encontrada = pcb_exec->prioridad;
            }
        }

        pthread_mutex_unlock(&cpu->mutex);
    }

    pthread_mutex_unlock(&mutex_lista_cpus);

    if (hay_cpu_libre) {
        return NULL;
    }

    return cpu_elegida;
}

static void evaluar_desalojo_por_prioridad(t_pcb* pcb_ready) {
    t_cpu_conectada* cpu = buscar_cpu_a_interrumpir_por_prioridad(pcb_ready);

    if (cpu == NULL) {
        return;
    }

    pthread_mutex_lock(&cpu->mutex);
    uint32_t pid_desalojado = cpu->pcb_actual != NULL ? cpu->pcb_actual->pid : 0;
    uint32_t prioridad_desalojado = cpu->pcb_actual != NULL ? cpu->pcb_actual->prioridad : 0;
    pthread_mutex_unlock(&cpu->mutex);

    log_info(logger, "## (%u) Prioridad: %u - Desalojado por cola más prioritaria por el proceso %u con prioridad %u",
             pid_desalojado, prioridad_desalojado, pcb_ready->pid, pcb_ready->prioridad);

    solicitar_interrupcion_cpu(cpu, false);
}

static void activar_compactacion(void) {
    pthread_mutex_lock(&mutex_compactacion);
    compactacion_en_curso = true;
    pthread_mutex_unlock(&mutex_compactacion);
}

static void finalizar_compactacion(void) {
    pthread_mutex_lock(&mutex_compactacion);
    compactacion_en_curso = false;
    pthread_cond_broadcast(&cond_fin_compactacion);
    pthread_mutex_unlock(&mutex_compactacion);
}

static void esperar_si_hay_compactacion(void) {
    pthread_mutex_lock(&mutex_compactacion);

    while (compactacion_en_curso) {
        pthread_cond_wait(&cond_fin_compactacion, &mutex_compactacion);
    }

    pthread_mutex_unlock(&mutex_compactacion);
}

static void reiniciar_contador_desalojos_compactacion(void) {
    pthread_mutex_lock(&mutex_desalojos_compactacion);
    cpus_pendientes_desalojo_compactacion = 0;
    pthread_mutex_unlock(&mutex_desalojos_compactacion);
}

static void incrementar_desalojo_compactacion_pendiente(void) {
    pthread_mutex_lock(&mutex_desalojos_compactacion);
    cpus_pendientes_desalojo_compactacion++;
    pthread_mutex_unlock(&mutex_desalojos_compactacion);
}

static void registrar_desalojo_compactacion_completado(void) {
    pthread_mutex_lock(&mutex_desalojos_compactacion);

    if (cpus_pendientes_desalojo_compactacion > 0) {
        cpus_pendientes_desalojo_compactacion--;
    }

    if (cpus_pendientes_desalojo_compactacion == 0) {
        pthread_cond_signal(&cond_desalojos_compactacion);
    }

    pthread_mutex_unlock(&mutex_desalojos_compactacion);
}

static void esperar_desalojos_por_compactacion(void) {
    pthread_mutex_lock(&mutex_desalojos_compactacion);

    while (cpus_pendientes_desalojo_compactacion > 0) {
        pthread_cond_wait(&cond_desalojos_compactacion, &mutex_desalojos_compactacion);
    }

    pthread_mutex_unlock(&mutex_desalojos_compactacion);
}

static void solicitar_desalojo_cpus_por_compactacion(t_cpu_conectada* cpu_solicitante) {
    pthread_mutex_lock(&mutex_lista_cpus);

    for (int i = 0; i < list_size(lista_cpus); i++) {
        t_cpu_conectada* cpu = list_get(lista_cpus, i);

        /*
         * La CPU que disparó MEM_ALLOC ya está esperando respuesta del Scheduler.
         * No la interrumpimos porque si no nos podemos trabar esperando una respuesta
         * que esa CPU no va a mandar en ese momento.
         */
        if (cpu == cpu_solicitante) {
            continue;
        }

        pthread_mutex_lock(&cpu->mutex);

        bool debe_desalojar =
            cpu->conectada &&
            !cpu->libre &&
            !cpu->interrupcion_pendiente &&
            cpu->pcb_actual != NULL;

        pthread_mutex_unlock(&cpu->mutex);

        if (debe_desalojar) {
            incrementar_desalojo_compactacion_pendiente();

            if (!solicitar_interrupcion_cpu(cpu, true)) {
                registrar_desalojo_compactacion_completado();
            }
        }
    }

    pthread_mutex_unlock(&mutex_lista_cpus);
}

static int manejar_compactacion_scheduler(t_cpu_conectada* cpu_solicitante) {
    activar_compactacion();

    log_info(logger, "## Inicio de compactación");

    reiniciar_contador_desalojos_compactacion();

    solicitar_desalojo_cpus_por_compactacion(cpu_solicitante);

    esperar_desalojos_por_compactacion();

    int resultado = solicitar_compactacion_memoria();

    if (resultado == MEM_RESULT_OK) {
        log_info(logger, "## Fin de compactación");
        // Tras compactar puede haber huecos contiguos para procesos en SUSP. READY
        intentar_desuspender_procesos();
    } else {
        log_error(logger, "## Error durante compactación");
    }

    finalizar_compactacion();

    return resultado;
}
static void destruir_cpu(void* elemento) {
    t_cpu_conectada* cpu = (t_cpu_conectada*)elemento;

    if (cpu == NULL) {
        return;
    }

    if (cpu->socket >= 0) {
        close(cpu->socket);
        cpu->socket = -1;
    }

    pthread_mutex_destroy(&cpu->mutex);
    sem_destroy(&cpu->sem_trabajo);

    free(cpu);
}
static void* hilo_cpu_dispatch(void* arg) {
    t_cpu_conectada* cpu = (t_cpu_conectada*)arg;

    while (1) {
        sem_wait(&cpu->sem_trabajo);

        pthread_mutex_lock(&cpu->mutex);
        bool conectada = cpu->conectada;
        t_pcb* pcb = cpu->pcb_actual;
        pthread_mutex_unlock(&cpu->mutex);

        if (!conectada) {
            return NULL;
        }

        if (pcb == NULL) {
            continue;
        }

        bool bloqueo = false;
        bool finalizo = false;
        bool quantum = false;
        bool desalojado_por_compactacion = false;
        bool seg_fault = false;

        if (recibir_respuesta_cpu(cpu, pcb, &bloqueo, &finalizo, &quantum, &desalojado_por_compactacion, &seg_fault) != 0) {
            log_error(logger, "CPU %d se desconectó o falló ejecutando PID %u",
                      cpu->id_cpu, pcb->pid);

            quitar_de_exec(pcb);
            encolar_en_ready_por_algoritmo(pcb);
            log_info(logger, "## (%u) Pasa del estado EXEC al estado READY", pcb->pid);

            marcar_cpu_desconectada(cpu);
            return NULL;
        }

        if (desalojado_por_compactacion) {
            quitar_de_exec(pcb);

            log_info(logger, "## (%u) Pasa del estado EXEC al estado READY", pcb->pid);

            encolar_al_principio_ready(pcb);
            marcar_cpu_libre(cpu);
            registrar_desalojo_compactacion_completado();

            continue;
        }
        if (finalizo) {
            manejar_fin_rafaga(pcb, false, true,seg_fault);
            marcar_cpu_libre(cpu);
            continue;
        }

        if (bloqueo) {
            quitar_de_exec(pcb);
            log_info(logger, "## (%u) Pasa del estado EXEC al estado BLOCK", pcb->pid);

            marcar_cpu_libre(cpu);
            continue;
        }

        if (quantum) {
            quitar_de_exec(pcb);
            log_info(logger, "## (%u) Pasa del estado EXEC al estado READY", pcb->pid);

            marcar_cpu_libre(cpu);
            encolar_en_ready_por_algoritmo(pcb);

            continue;
        }

        /*
         * Syscall no bloqueante.
         * Por ejemplo: MEM_ALLOC OK, MEM_FREE OK, MUTEX_CREATE.
         * El proceso sigue estando en EXEC, entonces lo volvemos a mandar
         * a la misma CPU para que continúe.
         */
        if (enviar_proceso_a_cpu(cpu, pcb) != 0) {
            log_error(logger, "No se pudo reenviar PID %u a CPU %d",
                      pcb->pid, cpu->id_cpu);

            quitar_de_exec(pcb);
            encolar_en_ready_por_algoritmo(pcb);
            log_info(logger, "## (%u) Pasa del estado EXEC al estado READY", pcb->pid);

            marcar_cpu_desconectada(cpu);
            return NULL;
        }

        sem_post(&cpu->sem_trabajo);
    }

    return NULL;
}
/*static int enviar_proceso_a_cpu(t_pcb* pcb) {
    if (pcb == NULL) {
        return -1;
    }

    pthread_mutex_lock(&mutex_socket_cpu);
    bool hay_cpu_conectada = socket_cpu_dispatch >= 0;
    pthread_mutex_unlock(&mutex_socket_cpu);

    if (!hay_cpu_conectada) {
    sem_wait(&sem_cpu_conectada);
    }

    pthread_mutex_lock(&mutex_socket_cpu);
    int socket_cpu = socket_cpu_dispatch;
    pthread_mutex_unlock(&mutex_socket_cpu);

    if (socket_cpu < 0) {
        return -1;
    }

    int operacion = OP_DISPATCH_PROCESS;

    if (send(socket_cpu, &operacion, sizeof(int), 0) <= 0) {
        return -1;
    }

    if (send(socket_cpu, &pcb->pid, sizeof(uint32_t), 0) <= 0) {
        return -1;
    }

    if (send(socket_cpu, &pcb->program_counter, sizeof(uint32_t), 0) <= 0) {
        return -1;
    }

    uint32_t quantum = 0;

    if (config_kernel->planification_algorithm == PLAN_RR) {
        quantum = pcb->quantum_restante > 0 ? pcb->quantum_restante : config_kernel->rr_quantum;
    } else if (config_kernel->planification_algorithm == PLAN_CMN &&
               config_kernel->algoritmos_por_cola != NULL &&
               prioridad_en_rango(pcb->prioridad) &&
               config_kernel->algoritmos_por_cola[pcb->prioridad] == COLA_RR) {
        quantum = pcb->quantum_restante > 0 ? pcb->quantum_restante : config_kernel->rr_quantum;
    }

    if (send(socket_cpu, &quantum, sizeof(uint32_t), 0) <= 0) {
        return -1;
    }

    return 0;
}*/
static int enviar_proceso_a_cpu(t_cpu_conectada* cpu, t_pcb* pcb) {
    if (cpu == NULL || pcb == NULL) {
        return -1;
    }

    pthread_mutex_lock(&cpu->mutex);
    int socket_cpu = cpu->socket;
    bool conectada = cpu->conectada;
    pthread_mutex_unlock(&cpu->mutex);

    if (!conectada || socket_cpu < 0) {
        return -1;
    }

    int operacion = OP_DISPATCH_PROCESS;

    if (send(socket_cpu, &operacion, sizeof(int), 0) <= 0) {
        return -1;
    }

    if (send(socket_cpu, &pcb->pid, sizeof(uint32_t), 0) <= 0) {
        return -1;
    }

    if (send(socket_cpu, &pcb->program_counter, sizeof(uint32_t), 0) <= 0) {
        return -1;
    }

    uint32_t quantum = 0;

    if (config_kernel->planification_algorithm == PLAN_RR) {
        quantum = pcb->quantum_restante > 0 ? pcb->quantum_restante : config_kernel->rr_quantum;
    } else if (config_kernel->planification_algorithm == PLAN_CMN &&
               config_kernel->algoritmos_por_cola != NULL &&
               prioridad_en_rango(pcb->prioridad) &&
               config_kernel->algoritmos_por_cola[pcb->prioridad] == COLA_RR) {
        quantum = pcb->quantum_restante > 0 ? pcb->quantum_restante : config_kernel->rr_quantum;
    }

    if (send(socket_cpu, &quantum, sizeof(uint32_t), 0) <= 0) {
        return -1;
    }

    return 0;
}

static char* recibir_string_de_cpu(int socket_cpu) {
    uint32_t longitud = 0;

    if (recv(socket_cpu, &longitud, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return NULL;
    }

    char* texto = malloc(longitud + 1);
    if (texto == NULL) {
        return NULL;
    }

    if (longitud > 0) {
        if (recv(socket_cpu, texto, longitud, MSG_WAITALL) <= 0) {
            free(texto);
            return NULL;
        }
    }

    texto[longitud] = '\0';
    return texto;
}

/*static int recibir_respuesta_cpu(t_pcb* pcb, bool* bloqueo, bool* finalizo, bool* quantum) {
    if (pcb == NULL || bloqueo == NULL || finalizo == NULL || quantum == NULL) {
        return -1;
    }

    *quantum = false;

    pthread_mutex_lock(&mutex_socket_cpu);
    int socket_cpu = socket_cpu_dispatch;
    pthread_mutex_unlock(&mutex_socket_cpu);

    if (socket_cpu < 0) {
        return -1;
    }

    int operacion = 0;
    uint32_t pid = 0;
    uint32_t pc = 0;

    if (recv(socket_cpu, &operacion, sizeof(int), MSG_WAITALL) <= 0) {
        return -1;
    }

    if (recv(socket_cpu, &pid, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return -1;
    }

    if (recv(socket_cpu, &pc, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return -1;
    }

    pcb->program_counter = pc;

    if (pid != pcb->pid) {
        log_error(logger, "Respuesta de CPU con PID inesperado: %d", pid);
        return -1;
    }

    if (operacion == OP_CPU_FINISHED) {
        *finalizo = true;
        *bloqueo = false;
        return 0;
    }

    if (operacion == OP_CPU_ERROR) {
        *finalizo = true;
        *bloqueo = false;
        return 0;
    }

    if (operacion == OP_CPU_QUANTUM_EXCEEDED) {
        *finalizo = false;
        *bloqueo = false;
        *quantum = true;
        log_info(logger, "## (%u) - Desalojado por fin de quantum", pcb->pid);
        return 0;
    }

    if (operacion == OP_CPU_SYSCALL) {
        char* nombre_syscall = recibir_string_de_cpu(socket_cpu);
        char* arg1 = recibir_string_de_cpu(socket_cpu);
        char* arg2 = recibir_string_de_cpu(socket_cpu);

        if (nombre_syscall == NULL || arg1 == NULL || arg2 == NULL) {
            free(nombre_syscall);
            free(arg1);
            free(arg2);
            return -1;
        }

        log_info(logger, "## (%u) - Solicitó syscall: %s", pcb->pid, nombre_syscall);

        manejar_syscall(pcb, nombre_syscall, arg1, arg2, bloqueo, finalizo);

        free(nombre_syscall);
        free(arg1);
        free(arg2);

        return 0;
    }

    log_error(logger, "Operacion desconocida recibida desde CPU: %d", operacion);
    return -1;
}*/
static int recibir_respuesta_cpu(t_cpu_conectada* cpu, t_pcb* pcb, bool* bloqueo, bool* finalizo, bool* quantum, bool* desalojado_por_compactacion, bool* seg_fault) {
    if (cpu == NULL || pcb == NULL || bloqueo == NULL || finalizo == NULL || quantum == NULL || desalojado_por_compactacion == NULL || seg_fault == NULL) {
        return -1;
    }

    *bloqueo = false;
    *finalizo = false;
    *quantum = false;
    *desalojado_por_compactacion = false;
    *seg_fault = false;

    pthread_mutex_lock(&cpu->mutex);
    int socket_cpu = cpu->socket;
    bool conectada = cpu->conectada;
    pthread_mutex_unlock(&cpu->mutex);

    if (!conectada || socket_cpu < 0) {
        return -1;
    }

    int operacion = 0;
    uint32_t pid = 0;
    uint32_t pc = 0;

    if (recv(socket_cpu, &operacion, sizeof(int), MSG_WAITALL) <= 0) {
        return -1;
    }

    if (recv(socket_cpu, &pid, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return -1;
    }

    if (recv(socket_cpu, &pc, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return -1;
    }

    pcb->program_counter = pc;

    if (pid != pcb->pid) {
        log_error(logger, "CPU %d respondió PID inesperado: esperado %u, recibido %u",
                  cpu->id_cpu, pcb->pid, pid);
        return -1;
    }

    if (operacion == OP_CPU_FINISHED) {
        *finalizo = true;
        *bloqueo = false;
        *seg_fault = false;
        return 0;
    }

    if (operacion == OP_CPU_ERROR) {
        *finalizo = true;
        *bloqueo = false;
        *seg_fault = true;
        return 0;
    }

    if (operacion == OP_CPU_QUANTUM_EXCEEDED) {
        *finalizo = false;
        *bloqueo = false;
        *quantum = true;
        log_info(logger, "## (%u) - Desalojado por fin de quantum", pcb->pid);
        return 0;
    }
    if (operacion == OP_CPU_INTERRUPTED) {
        bool por_compactacion = false;

        pthread_mutex_lock(&cpu->mutex);
        por_compactacion = cpu->interrupcion_por_compactacion;
        pthread_mutex_unlock(&cpu->mutex);

        *finalizo = false;
        *bloqueo = false;

        if (por_compactacion) {
            *desalojado_por_compactacion = true;
        } else {
            /*
            * Interrupción normal, por ejemplo por prioridad.
            * La tratamos como desalojo común y vuelve al final de READY.
            */
            *quantum = true;
        }

        return 0;
    }

    if (operacion == OP_CPU_SYSCALL) {
        char* nombre_syscall = recibir_string_de_cpu(socket_cpu);
        char* arg1 = recibir_string_de_cpu(socket_cpu);
        char* arg2 = recibir_string_de_cpu(socket_cpu);

        if (nombre_syscall == NULL || arg1 == NULL || arg2 == NULL) {
            free(nombre_syscall);
            free(arg1);
            free(arg2);
            return -1;
        }

        log_info(logger, "## (%u) - Solicitó syscall: %s", pcb->pid, nombre_syscall);

        manejar_syscall(cpu, pcb, nombre_syscall, arg1, arg2, bloqueo, finalizo);

        free(nombre_syscall);
        free(arg1);
        free(arg2);

        return 0;
    }

    log_error(logger, "Operacion desconocida recibida desde CPU %d: %d",
              cpu->id_cpu, operacion);

    return -1;
}

static void manejar_syscall(t_cpu_conectada* cpu, t_pcb* pcb,const char* nombre_syscall,const char* arg1, const char* arg2,bool* bloqueo, bool* finalizo) {
    *finalizo = false;
    *bloqueo = true;

    if (strcmp(nombre_syscall, "MUTEX_CREATE") == 0) {
        manejar_mutex_create(arg1);
        *bloqueo = false;
        return;
    }

    if (strcmp(nombre_syscall, "MUTEX_LOCK") == 0) {
        *bloqueo = manejar_mutex_lock(pcb, arg1);
        return;
    }

    if (strcmp(nombre_syscall, "MUTEX_UNLOCK") == 0) {
        manejar_mutex_unlock(pcb, arg1);
        *bloqueo = false;
        return;
    }

    if (strcmp(nombre_syscall, "INIT_PROC") == 0) {
        uint32_t prioridad = 1;

        if (arg2 != NULL && solo_digitos(arg2)) {
            prioridad = (uint32_t)atoi(arg2);
        }

        if (!prioridad_en_rango(prioridad)) {
            prioridad = 1;
        }

        if (arg1 == NULL || arg1[0] == '\0') {
            log_error(logger, "INIT_PROC invalido para PID %u: falta script", pcb->pid);
        } else if (crear_proceso_dinamico(arg1, prioridad) != 0) {
            log_error(logger, "INIT_PROC fallo para PID %u con script %s", pcb->pid, arg1);
        }

        *bloqueo = false;
        return;
    }

    if (strcmp(nombre_syscall, "STDOUT") == 0) {
        if (!solo_digitos(arg1) || !solo_digitos(arg2)) {
            log_error(logger, "STDOUT invalido para PID %u. Argumentos: %s %s",
                      pcb->pid, arg1, arg2);
            *bloqueo = false;
            return;
        }
        iniciar_stdout(pcb, arg1, arg2);
        return;
    }

    if (strcmp(nombre_syscall, "STDIN") == 0) {
        if (!solo_digitos(arg1) || !solo_digitos(arg2)) {
            log_error(logger, "STDIN invalido para PID %u. Argumentos: %s %s",
                      pcb->pid, arg1, arg2);
            *bloqueo = false;
            return;
        }
        iniciar_stdin(pcb, arg1, arg2);
        return;
    }

    if (strcmp(nombre_syscall, "SLEEP") == 0) {
        uint32_t tiempo_ms = (uint32_t)strtoul(arg1, NULL, 10);

        bloquear_proceso_io(pcb);

        t_sleep_args* args = malloc(sizeof(t_sleep_args));
        if (args == NULL) {
            log_error(logger, "No se pudo reservar memoria para SLEEP");
            return;
        }

        args->pcb = pcb;
        args->tiempo_ms = tiempo_ms;

        pthread_t hilo;
        pthread_attr_t attr;

        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

        if (pthread_create(&hilo, &attr, hilo_sleep, args) != 0) {
            log_error(logger, "No se pudo crear hilo de SLEEP para PID %d", pcb->pid);
            free(args);
        }

        pthread_attr_destroy(&attr);
        return;
    }

    if (strcmp(nombre_syscall, "MEM_ALLOC") == 0) {
        if (!solo_digitos(arg1) || !solo_digitos(arg2)) {
            log_error(logger, "MEM_ALLOC invalido para PID %u. Argumentos: %s %s",
                    pcb->pid, arg1, arg2);
        } else {
            uint32_t id_segmento = (uint32_t)atoi(arg1);
            uint32_t tamanio     = (uint32_t)atoi(arg2);
            uint32_t base        = 0;
            uint32_t limite      = 0;

            int resultado = crear_segmento_en_memoria(pcb->pid, id_segmento, tamanio, &base, &limite);

            if (resultado == MEM_RESULT_NECESITA_COMPACTACION) {
                int resultado_compactacion = manejar_compactacion_scheduler(cpu);

                if (resultado_compactacion == MEM_RESULT_OK) {
                    base = 0;
                    limite = 0;

                    resultado = crear_segmento_en_memoria(pcb->pid, id_segmento, tamanio, &base, &limite);
                } else {
                    resultado = MEM_RESULT_ERROR;
                }
            }

            switch (resultado) {
                case MEM_RESULT_OK:
                    log_info(logger,
                            "## (%u) MEM_ALLOC OK - Segmento: %u - Base: %u - Limite: %u",
                            pcb->pid, id_segmento, base, limite);
                    break;

                case MEM_RESULT_SIN_ESPACIO:
                    log_error(logger,
                            "## (%u) MEM_ALLOC sin espacio - Segmento: %u - Tamaño: %u",
                            pcb->pid, id_segmento, tamanio);
                    break;

                case MEM_RESULT_NECESITA_COMPACTACION:
                    log_error(logger,
                            "## (%u) MEM_ALLOC requiere compactacion pero no se pudo resolver - Segmento: %u - Tamaño: %u",
                            pcb->pid, id_segmento, tamanio);
                    break;

                default:
                    log_error(logger,
                            "## (%u) MEM_ALLOC error - Segmento: %u - Tamaño: %u",
                            pcb->pid, id_segmento, tamanio);
                    break;
            }
        }

        *bloqueo = false;
        *finalizo = false;
        return;
    }

    if (strcmp(nombre_syscall, "MEM_FREE") == 0) {
        if (!solo_digitos(arg1)) {
            log_error(logger, "MEM_FREE invalido para PID %u. Argumento: %s", pcb->pid, arg1);
        } else {
            uint32_t id_segmento = (uint32_t)atoi(arg1);
            int resultado = eliminar_segmento_en_memoria(pcb->pid, id_segmento);
            if (resultado == MEM_RESULT_OK) {
                log_info(logger, "## (%u) MEM_FREE OK - Segmento: %u", pcb->pid, id_segmento);
                intentar_desuspender_procesos();
            } else {
                log_error(logger, "## (%u) MEM_FREE error - Segmento: %u", pcb->pid, id_segmento);
            }
        }
        *bloqueo = false;
        *finalizo = false;
        return;
    }

    (void)arg2;
}

static void* hilo_sleep(void* arg) {
    t_sleep_args* args = (t_sleep_args*)arg;
    t_pcb* pcb = args->pcb;
    int32_t tiempo = (int32_t)args->tiempo_ms;
    free(args);

    int32_t respuesta = 0;
    int32_t pid_respuesta = 0;
    int32_t pid = (int32_t)pcb->pid;

    if (!enviar_solicitud_io("SLEEP", OP_IO_SLEEP, pid, tiempo, NULL, 0, &respuesta, &pid_respuesta)) {
        log_error(logger, "Error en solicitud SLEEP para PID %u", pcb->pid);
        return NULL;
    }

    if (respuesta != OP_IO_ACK || pid_respuesta != pid) {
        log_error(logger, "Respuesta invalida de IO SLEEP para PID %u", pcb->pid);
        return NULL;
    }

    desbloquear_proceso_por_io(pcb);
    return NULL;
}

static void guardar_socket_io(const char* tipo_io, int socket_cliente) {
    pthread_mutex_lock(&mutex_sockets_io);

    if (strcmp(tipo_io, "SLEEP") == 0) {
        if (socket_io_sleep >= 0) {
            close(socket_io_sleep);
        }
        socket_io_sleep = socket_cliente;
    } else if (strcmp(tipo_io, "STDOUT") == 0) {
        if (socket_io_stdout >= 0) {
            close(socket_io_stdout);
        }
        socket_io_stdout = socket_cliente;
    } else if (strcmp(tipo_io, "STDIN") == 0) {
        if (socket_io_stdin >= 0) {
            close(socket_io_stdin);
        }
        socket_io_stdin = socket_cliente;
    }

    pthread_mutex_unlock(&mutex_sockets_io);
}

static int obtener_socket_io(const char* tipo_io) {
    int socket_io = -1;

    pthread_mutex_lock(&mutex_sockets_io);

    if (strcmp(tipo_io, "SLEEP") == 0) {
        socket_io = socket_io_sleep;
    } else if (strcmp(tipo_io, "STDOUT") == 0) {
        socket_io = socket_io_stdout;
    } else if (strcmp(tipo_io, "STDIN") == 0) {
        socket_io = socket_io_stdin;
    }

    pthread_mutex_unlock(&mutex_sockets_io);

    return socket_io;
}

static bool enviar_buffer_a_socket(int socket, const void* buffer, size_t tamanio) {
    const char* cursor = buffer;
    size_t restante = tamanio;

    while (restante > 0) {
        ssize_t enviados = send(socket, cursor, restante, MSG_NOSIGNAL);

        if (enviados <= 0) {
            return false;
        }

        cursor += enviados;
        restante -= (size_t)enviados;
    }

    return true;
}

static bool enviar_int32_a_socket(int socket, int32_t valor) {
    return enviar_buffer_a_socket(socket, &valor, sizeof(valor));
}

static void abortar_sistema(const char* mensaje) {
    if (logger != NULL) {
        log_error(logger, "%s", mensaje);
    } else {
        fprintf(stderr, "[KERNEL_SCHEDULER] %s\n", mensaje);
    }
    liberar_recursos();
    exit(EXIT_FAILURE);
}

static bool recibir_int32_de_socket(int socket, int32_t* valor) {
    if (valor == NULL) {
        abortar_sistema("Recibir int32 falló: puntero nulo");
        return false;
    }

    ssize_t recibidos = recv(socket, valor, sizeof(int32_t), MSG_WAITALL);
    if (recibidos != sizeof(int32_t)) {
        abortar_sistema("Se perdió la conexión con el módulo. Abortando sistema...");
        return false;
    }
    return true;
}

static bool pcb_esta_en_cola_block_unlocked(t_pcb* pcb) {
    for (int i = 0; i < list_size(cola_block); i++) {
        if (list_get(cola_block, i) == pcb) {
            return true;
        }
    }
    return false;
}

static void bloquear_proceso_io(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pcb->estado = BLOCK;

    bool iniciar_timeout = false;
    pthread_mutex_lock(&mutex_cola_block);
    if (!pcb_esta_en_cola_block_unlocked(pcb)) {
        list_add(cola_block, pcb);
        iniciar_timeout = true;
    }
    pthread_mutex_unlock(&mutex_cola_block);

    if (!iniciar_timeout) {
        return;
    }

    pthread_t hilo_timeout;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    uint32_t* pid = malloc(sizeof(uint32_t));
    if (pid != NULL) {
        *pid = pcb->pid;
        pthread_create(&hilo_timeout, &attr, hilo_suspension_timeout, pid);
    }
    pthread_attr_destroy(&attr);
}

static pthread_mutex_t* mutex_para_tipo_io(const char* tipo_io) {
    if (strcmp(tipo_io, "SLEEP") == 0) {
        return &mutex_io_sleep;
    }
    if (strcmp(tipo_io, "STDOUT") == 0) {
        return &mutex_io_stdout;
    }
    if (strcmp(tipo_io, "STDIN") == 0) {
        return &mutex_io_stdin;
    }
    return NULL;
}

static bool enviar_solicitud_io(const char* tipo_io, int32_t operacion, int32_t pid,
                                int32_t tercer_campo, const void* payload, size_t payload_len,
                                int32_t* respuesta, int32_t* pid_respuesta) {
    int socket_io = obtener_socket_io(tipo_io);
    pthread_mutex_t* mutex_io = mutex_para_tipo_io(tipo_io);

    if (socket_io < 0 || mutex_io == NULL) {
        log_error(logger, "No hay IO %s conectada", tipo_io);
        return false;
    }

    pthread_mutex_lock(mutex_io);

    bool ok = enviar_int32_a_socket(socket_io, operacion) &&
              enviar_int32_a_socket(socket_io, pid) &&
              enviar_int32_a_socket(socket_io, tercer_campo);

    if (ok && payload != NULL && payload_len > 0) {
        ok = enviar_buffer_a_socket(socket_io, payload, payload_len);
    }

    if (ok && respuesta != NULL && pid_respuesta != NULL) {
        ok = recibir_int32_de_socket(socket_io, respuesta) &&
             recibir_int32_de_socket(socket_io, pid_respuesta);
    }

    pthread_mutex_unlock(mutex_io);
    return ok;
}

static bool recibir_respuesta_io_stdin(int socket_io, int32_t* respuesta, int32_t* pid_respuesta,
                                       int32_t* tamanio_respuesta, char** texto) {
    if (socket_io < 0 || respuesta == NULL || pid_respuesta == NULL ||
        tamanio_respuesta == NULL || texto == NULL) {
        return false;
    }

    *texto = NULL;

    if (!recibir_int32_de_socket(socket_io, respuesta) ||
        !recibir_int32_de_socket(socket_io, pid_respuesta) ||
        !recibir_int32_de_socket(socket_io, tamanio_respuesta)) {
        return false;
    }

    if (*tamanio_respuesta <= 0) {
        return true;
    }

    *texto = calloc((size_t)*tamanio_respuesta + 1, 1);
    if (*texto == NULL) {
        return false;
    }

    if (recv(socket_io, *texto, (size_t)*tamanio_respuesta, MSG_WAITALL) <= 0) {
        free(*texto);
        *texto = NULL;
        return false;
    }

    return true;
}

static void desbloquear_proceso_por_io(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pthread_mutex_lock(&mutex_cola_block);
    bool estaba_en_block = list_remove_element(cola_block, pcb);
    pthread_mutex_unlock(&mutex_cola_block);

    if (estaba_en_block) {
        encolar_en_ready_por_algoritmo(pcb);
        log_info(logger, "## (%u) finalizó IO y pasa a READY", pcb->pid);
        log_info(logger, "## (%u) Pasa del estado BLOCK al estado READY", pcb->pid);
        return;
    }

    pthread_mutex_lock(&mutex_cola_susp_block);
    bool estaba_en_susp_block = list_remove_element(cola_susp_block, pcb);
    pthread_mutex_unlock(&mutex_cola_susp_block);

    if (estaba_en_susp_block) {
        pcb->estado = SUSP_READY;
        pcb->tiempo_suspendido = time(NULL);

        pthread_mutex_lock(&mutex_cola_susp_ready);
        list_add(cola_susp_ready, pcb);
        pthread_mutex_unlock(&mutex_cola_susp_ready);

        log_info(logger, "## (%u) finalizó IO y pasa a SUSP. READY", pcb->pid);
        log_info(logger, "## (%u) Pasa del estado SUSP. BLOCK al estado SUSP. READY", pcb->pid);
        intentar_desuspender_procesos();
    }
}

static void iniciar_stdout(t_pcb* pcb, const char* arg1, const char* arg2) {
    bloquear_proceso_io(pcb);

    t_stdout_args* args = malloc(sizeof(t_stdout_args));

    if (args == NULL) {
        log_error(logger, "No se pudo reservar memoria para STDOUT");
        return;
    }

    args->pcb = pcb;
    args->direccion_fisica = (uint32_t)strtoul(arg1, NULL, 10);
    args->tamanio = (uint32_t)strtoul(arg2, NULL, 10);

    if (args->tamanio == 0) {
        log_error(logger, "STDOUT con tamanio invalido para PID %u", pcb->pid);
        free(args);
        return;
    }

    pthread_t hilo;
    pthread_attr_t attr;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    if (pthread_create(&hilo, &attr, hilo_stdout, args) != 0) {
        log_error(logger, "No se pudo crear hilo de STDOUT para PID %d", pcb->pid);
        free(args);
    }

    pthread_attr_destroy(&attr);
}

static void* hilo_stdout(void* arg) {
    t_stdout_args* args = (t_stdout_args*)arg;
    t_pcb* pcb = args->pcb;
    uint32_t direccion_fisica = args->direccion_fisica;
    uint32_t tamanio = args->tamanio;

    free(args);

    char* texto = malloc(tamanio);
    if (texto == NULL) {
        log_error(logger, "No se pudo reservar buffer para STDOUT del PID %u", pcb->pid);
        return NULL;
    }

    if (leer_memoria_desde_km(pcb->pid, direccion_fisica, tamanio, texto) != MEM_RESULT_OK) {
        log_error(logger, "Error leyendo memoria para STDOUT del PID %u", pcb->pid);
        free(texto);
        return NULL;
    }

    int32_t respuesta = 0;
    int32_t pid_respuesta = 0;
    int32_t pid = (int32_t)pcb->pid;
    int32_t longitud_texto = (int32_t)tamanio;

    if (!enviar_solicitud_io("STDOUT", OP_IO_STDOUT, pid, longitud_texto, texto,
                             (size_t)tamanio, &respuesta, &pid_respuesta)) {
        log_error(logger, "Error en solicitud STDOUT para PID %u", pcb->pid);
        free(texto);
        return NULL;
    }

    free(texto);

    if (respuesta != OP_IO_ACK || pid_respuesta != pid) {
        log_error(logger, "Respuesta invalida de IO STDOUT para PID %u", pcb->pid);
        return NULL;
    }

    desbloquear_proceso_por_io(pcb);
    return NULL;
}

static void iniciar_stdin(t_pcb* pcb, const char* arg1, const char* arg2) {
    bloquear_proceso_io(pcb);

    t_stdin_args* args = malloc(sizeof(t_stdin_args));

    if (args == NULL) {
        log_error(logger, "No se pudo reservar memoria para STDIN");
        return;
    }

    args->pcb = pcb;
    args->direccion_fisica = (uint32_t)strtoul(arg1, NULL, 10);
    args->tamanio = (uint32_t)strtoul(arg2, NULL, 10);

    if (args->tamanio == 0) {
        log_error(logger, "STDIN con tamanio invalido para PID %u", pcb->pid);
        free(args);
        return;
    }

    pthread_t hilo;
    pthread_attr_t attr;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    if (pthread_create(&hilo, &attr, hilo_stdin, args) != 0) {
        log_error(logger, "No se pudo crear hilo de STDIN para PID %d", pcb->pid);
        free(args);
    }

    pthread_attr_destroy(&attr);
}

static void* hilo_stdin(void* arg) {
    t_stdin_args* args = (t_stdin_args*)arg;
    t_pcb* pcb = args->pcb;
    uint32_t direccion_fisica = args->direccion_fisica;
    uint32_t tamanio = args->tamanio;

    free(args);

    int socket_io = obtener_socket_io("STDIN");
    pthread_mutex_t* mutex_io = mutex_para_tipo_io("STDIN");

    if (socket_io < 0 || mutex_io == NULL) {
        log_error(logger, "No hay IO STDIN conectada");
        return NULL;
    }

    int32_t respuesta = 0;
    int32_t pid_respuesta = 0;
    int32_t tamanio_respuesta = 0;
    int32_t pid = (int32_t)pcb->pid;
    char* texto = NULL;
    bool ok;

    pthread_mutex_lock(mutex_io);
    ok = enviar_int32_a_socket(socket_io, OP_IO_STDIN) &&
         enviar_int32_a_socket(socket_io, pid) &&
         enviar_int32_a_socket(socket_io, (int32_t)tamanio);

    if (ok) {
        ok = recibir_respuesta_io_stdin(socket_io, &respuesta, &pid_respuesta,
                                        &tamanio_respuesta, &texto);
    }
    pthread_mutex_unlock(mutex_io);

    if (!ok) {
        log_error(logger, "Error en solicitud STDIN para PID %u", pcb->pid);
        free(texto);
        return NULL;
    }

    if (respuesta != OP_IO_STDIN_RESULT || pid_respuesta != pid) {
        log_error(logger, "Respuesta invalida de IO STDIN para PID %u", pcb->pid);
        free(texto);
        return NULL;
    }

    if (tamanio_respuesta > 0 && texto != NULL) {
        uint32_t bytes_a_escribir = (uint32_t)tamanio_respuesta;
        if (bytes_a_escribir > tamanio) {
            bytes_a_escribir = tamanio;
        }

        if (escribir_memoria_en_km(pcb->pid, direccion_fisica, bytes_a_escribir, texto) != MEM_RESULT_OK) {
            log_error(logger, "Error escribiendo memoria tras STDIN para PID %u", pcb->pid);
            free(texto);
            return NULL;
        }
    }

    free(texto);
    desbloquear_proceso_por_io(pcb);
    return NULL;
}

static t_mutex_kernel* buscar_mutex_por_nombre(const char* nombre_mutex) {
    if (nombre_mutex == NULL) {
        return NULL;
    }

    for (int i = 0; i < list_size(lista_mutex_kernel); i++) {
        t_mutex_kernel* mutex = list_get(lista_mutex_kernel, i);

        if (strcmp(mutex->nombre, nombre_mutex) == 0) {
            return mutex;
        }
    }

    return NULL;
}

static void manejar_mutex_create(const char* nombre_mutex) {
    if (nombre_mutex == NULL || strlen(nombre_mutex) == 0) {
        log_error(logger, "Nombre de mutex invalido");
        return;
    }

    pthread_mutex_lock(&mutex_lista_mutex_kernel);

    t_mutex_kernel* existente = buscar_mutex_por_nombre(nombre_mutex);
    if (existente != NULL) {
        pthread_mutex_unlock(&mutex_lista_mutex_kernel);
        log_info(logger, "Mutex ya existente: %s", nombre_mutex);
        return;
    }

    t_mutex_kernel* nuevo_mutex = malloc(sizeof(t_mutex_kernel));
    if (nuevo_mutex == NULL) {
        pthread_mutex_unlock(&mutex_lista_mutex_kernel);
        log_error(logger, "No se pudo crear mutex %s", nombre_mutex);
        return;
    }

    memset(nuevo_mutex, 0, sizeof(t_mutex_kernel));
    strncpy(nuevo_mutex->nombre, nombre_mutex, sizeof(nuevo_mutex->nombre) - 1);
    nuevo_mutex->tomado = false;
    nuevo_mutex->pid_duenio = 0;
    nuevo_mutex->cola_bloqueados = queue_create();

    list_add(lista_mutex_kernel, nuevo_mutex);

    pthread_mutex_unlock(&mutex_lista_mutex_kernel);

    log_info(logger, "Mutex creado: %s", nombre_mutex);
}

static bool manejar_mutex_lock(t_pcb* pcb, const char* nombre_mutex) {
    if (pcb == NULL || nombre_mutex == NULL || strlen(nombre_mutex) == 0) {
        log_error(logger, "MUTEX_LOCK invalido");
        return false;
    }

    pthread_mutex_lock(&mutex_lista_mutex_kernel);

    t_mutex_kernel* mutex = buscar_mutex_por_nombre(nombre_mutex);

    if (mutex == NULL) {
        pthread_mutex_unlock(&mutex_lista_mutex_kernel);
        log_error(logger, "MUTEX_LOCK sobre mutex inexistente: %s", nombre_mutex);
        return false;
    }

    if (!mutex->tomado) {
        mutex->tomado = true;
        mutex->pid_duenio = pcb->pid;

        pthread_mutex_unlock(&mutex_lista_mutex_kernel);

        log_info(logger, "## (%u) Toma el Mutex %s", pcb->pid, nombre_mutex);
        return false;
    }

    t_pcb* pcb_propietario = buscar_pcb_por_pid(mutex->pid_duenio);
    if (pcb_propietario != NULL && pcb->prioridad < pcb_propietario->prioridad) {
        registrar_cambio_prioridad(pcb_propietario, pcb->prioridad);
    }

    queue_push(mutex->cola_bloqueados, pcb);
    bloquear_proceso(pcb);

    pthread_mutex_unlock(&mutex_lista_mutex_kernel);

    log_info(logger, "## %u Espera el mutex %s", pcb->pid, nombre_mutex);
    return true;
}

static void manejar_mutex_unlock(t_pcb* pcb, const char* nombre_mutex) {
    if (pcb == NULL || nombre_mutex == NULL || strlen(nombre_mutex) == 0) {
        log_error(logger, "MUTEX_UNLOCK invalido");
        return;
    }

    pthread_mutex_lock(&mutex_lista_mutex_kernel);

    t_mutex_kernel* mutex = buscar_mutex_por_nombre(nombre_mutex);

    if (mutex == NULL) {
        pthread_mutex_unlock(&mutex_lista_mutex_kernel);
        log_error(logger, "MUTEX_UNLOCK sobre mutex inexistente: %s", nombre_mutex);
        return;
    }

    if (!mutex->tomado || mutex->pid_duenio != pcb->pid) {
        pthread_mutex_unlock(&mutex_lista_mutex_kernel);
        log_error(logger, "## %u Intenta liberar mutex %s que no posee", pcb->pid, nombre_mutex);
        return;
    }

    t_pcb* pcb_propietario = buscar_pcb_por_pid(pcb->pid);
    if (pcb_propietario != NULL &&
        pcb_propietario->prioridad != pcb_propietario->prioridad_original) {
        registrar_cambio_prioridad(pcb_propietario, pcb_propietario->prioridad_original);
    }

    if (!queue_is_empty(mutex->cola_bloqueados)) {
        t_pcb* pcb_desbloqueado = queue_pop(mutex->cola_bloqueados);

        t_pcb* pcb_propietario = buscar_pcb_por_pid(mutex->pid_duenio);

    if (pcb_propietario != NULL &&
        pcb_propietario->prioridad != pcb_propietario->prioridad_original) {

        registrar_cambio_prioridad(pcb_propietario, pcb_propietario->prioridad_original);
    }

        mutex->tomado = true;
        mutex->pid_duenio = pcb_desbloqueado->pid;

        pthread_mutex_unlock(&mutex_lista_mutex_kernel);

        desbloquear_proceso_por_io(pcb_desbloqueado);

        log_info(logger, "## (%u) Toma el Mutex %s", pcb_desbloqueado->pid, nombre_mutex);
        log_info(logger, "## (%u) Libera el Mutex %s", pcb->pid, nombre_mutex);
        return;
    }

    mutex->tomado = false;
    mutex->pid_duenio = 0;

    pthread_mutex_unlock(&mutex_lista_mutex_kernel);

    log_info(logger, "## (%u) Libera el Mutex %s", pcb->pid, nombre_mutex);
}

static void destruir_mutex_kernel(void* elemento) {
    t_mutex_kernel* mutex = (t_mutex_kernel*)elemento;

    if (mutex == NULL) {
        return;
    }

    if (mutex->cola_bloqueados != NULL) {
        queue_destroy(mutex->cola_bloqueados);
    }

    free(mutex);
}

static void liberar_recursos(void) {
    if (socket_kernel_memory >= 0) {
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
    }

    /*if (socket_cpu_dispatch >= 0) {
    close(socket_cpu_dispatch);
    socket_cpu_dispatch = -1;
    }*/
    if (lista_cpus != NULL) {
        list_destroy_and_destroy_elements(lista_cpus, destruir_cpu);
        lista_cpus = NULL;
    }
    if (socket_io_sleep >= 0) {
    close(socket_io_sleep);
    socket_io_sleep = -1;
    }

    if (socket_io_stdout >= 0) {
    close(socket_io_stdout);
    socket_io_stdout = -1;
    }

    if (socket_io_stdin >= 0) {
    close(socket_io_stdin);
    socket_io_stdin = -1;
    }

    if (logger != NULL) {
        log_destroy(logger);
        logger = NULL;
    }

    destruir_colas_cmn();

    if (config_kernel != NULL) {
        free(config_kernel->log_level);
        free(config_kernel->ip_memoria);
        free(config_kernel->puerto_memoria);
        free(config_kernel->puerto_escucha);
        free(config_kernel->algoritmos_por_cola);
        free(config_kernel);
        config_kernel = NULL;
    }

    if (lista_mutex_kernel != NULL) {
    list_destroy_and_destroy_elements(lista_mutex_kernel, destruir_mutex_kernel);
    lista_mutex_kernel = NULL;
}
    // Destruir colas y mutex
    list_destroy(cola_block);
    list_destroy(cola_susp_block);
    list_destroy(cola_susp_ready);
    queue_destroy(cola_ready);
    queue_destroy(cola_new);
    queue_destroy(cola_ready_fifo);
    queue_destroy(cola_ready_rr);
    list_destroy(cola_exec);

    pthread_mutex_destroy(&mutex_cola_block);
    pthread_mutex_destroy(&mutex_cola_susp_block);
    pthread_mutex_destroy(&mutex_cola_susp_ready);
    pthread_mutex_destroy(&mutex_cola_ready);
    pthread_mutex_destroy(&mutex_cola_new);
    pthread_mutex_destroy(&mutex_cola_ready_fifo);
    pthread_mutex_destroy(&mutex_cola_ready_rr);
    pthread_mutex_destroy(&mutex_cola_exec);
    //pthread_mutex_destroy(&mutex_socket_cpu);
    pthread_mutex_destroy(&mutex_lista_cpus);
    pthread_mutex_destroy(&mutex_socket_kernel_memory);
    pthread_mutex_destroy(&mutex_sockets_io);
    pthread_mutex_destroy(&mutex_io_sleep);
    pthread_mutex_destroy(&mutex_io_stdout);
    pthread_mutex_destroy(&mutex_io_stdin);
    pthread_mutex_destroy(&mutex_lista_mutex_kernel);
    pthread_mutex_destroy(&mutex_compactacion);
    pthread_cond_destroy(&cond_fin_compactacion);

    pthread_mutex_destroy(&mutex_desalojos_compactacion);
    pthread_cond_destroy(&cond_desalojos_compactacion);

    sem_destroy(&sem_procesos_new);
    sem_destroy(&sem_procesos_ready);
    //sem_destroy(&sem_cpu_conectada);
    sem_destroy(&sem_cpus_libres);
}

// Funciones auxiliares de planificación

static void registrar_cambio_prioridad(t_pcb* pcb, uint32_t nueva_prioridad) {
    if (pcb == NULL || pcb->prioridad == nueva_prioridad) {
        return;
    }

    uint32_t anterior = pcb->prioridad;
    pcb->prioridad = nueva_prioridad;
    log_info(logger, "## %u Cambio de prioridad: %u - %u", pcb->pid, anterior, nueva_prioridad);
}

static t_pcb* buscar_pcb_en_lista(t_list* lista, uint32_t pid) {
    for (int i = 0; i < list_size(lista); i++) {
        t_pcb* pcb = list_get(lista, i);
        if (pcb != NULL && pcb->pid == pid) {
            return pcb;
        }
    }
    return NULL;
}

static t_pcb* buscar_pcb_en_cola(t_queue* cola, uint32_t pid) {
    if (cola == NULL || queue_is_empty(cola)) {
        return NULL;
    }

    //t_list* copia = queue_elements(cola);
    t_list* elementos = cola->elements;
    for (int i = 0; i < list_size(elementos); i++) {
        t_pcb* pcb = list_get(elementos, i);
        if (pcb != NULL && pcb->pid == pid) {
            //list_destroy(copia);
            return pcb;
        }
    }
    //list_destroy(copia);
    return NULL;
}

static t_pcb* buscar_pcb_por_pid(uint32_t pid) {
    t_pcb* pcb = NULL;

    pthread_mutex_lock(&mutex_cola_exec);
    pcb = buscar_pcb_en_lista(cola_exec, pid);
    pthread_mutex_unlock(&mutex_cola_exec);
    if (pcb != NULL) return pcb;

    pthread_mutex_lock(&mutex_cola_block);
    pcb = buscar_pcb_en_lista(cola_block, pid);
    pthread_mutex_unlock(&mutex_cola_block);
    if (pcb != NULL) return pcb;

    pthread_mutex_lock(&mutex_cola_susp_block);
    pcb = buscar_pcb_en_lista(cola_susp_block, pid);
    pthread_mutex_unlock(&mutex_cola_susp_block);
    if (pcb != NULL) return pcb;

    pthread_mutex_lock(&mutex_cola_susp_ready);
    pcb = buscar_pcb_en_lista(cola_susp_ready, pid);
    pthread_mutex_unlock(&mutex_cola_susp_ready);
    if (pcb != NULL) return pcb;

    pthread_mutex_lock(&mutex_cola_ready_fifo);
    pcb = buscar_pcb_en_cola(cola_ready_fifo, pid);
    pthread_mutex_unlock(&mutex_cola_ready_fifo);
    if (pcb != NULL) return pcb;

    pthread_mutex_lock(&mutex_cola_ready_rr);
    pcb = buscar_pcb_en_cola(cola_ready_rr, pid);
    pthread_mutex_unlock(&mutex_cola_ready_rr);
    if (pcb != NULL) return pcb;

    if (config_kernel != NULL && config_kernel->planification_algorithm == PLAN_CMN) {
        for (uint32_t nivel = 0; nivel < config_kernel->cantidad_colas; nivel++) {
            pthread_mutex_lock(&mutex_colas_ready_cmn[nivel]);
            pcb = buscar_pcb_en_cola(colas_ready_cmn[nivel], pid);
            pthread_mutex_unlock(&mutex_colas_ready_cmn[nivel]);
            if (pcb != NULL) return pcb;
        }
    }

    return NULL;
}

/*static bool hay_proceso_mayor_prioridad_ready(t_pcb* pcb_en_exec) {
    if (pcb_en_exec == NULL || config_kernel == NULL ||
        !config_kernel->queue_preemption ||
        config_kernel->planification_algorithm != PLAN_CMN) {
        return false;
    }

    for (uint32_t nivel = 0; nivel < pcb_en_exec->prioridad; nivel++) {
        pthread_mutex_lock(&mutex_colas_ready_cmn[nivel]);
        bool hay = !queue_is_empty(colas_ready_cmn[nivel]);
        pthread_mutex_unlock(&mutex_colas_ready_cmn[nivel]);
        if (hay) {
            return true;
        }
    }

    return false;
}*/

static void* hilo_aging_cmn(void* arg) {
    (void)arg;

    while (1) {
        if (config_kernel == NULL) {
            usleep(1000 * 1000);
            continue;
        }

        usleep(config_kernel->rr_quantum * 1000);

        if (config_kernel->planification_algorithm != PLAN_CMN) {
            continue;
        }

        for (int nivel = (int)config_kernel->cantidad_colas - 1; nivel > 0; nivel--) {
            pthread_mutex_lock(&mutex_colas_ready_cmn[nivel]);
            t_pcb* pcb = queue_is_empty(colas_ready_cmn[nivel])
                             ? NULL
                             : queue_pop(colas_ready_cmn[nivel]);
            pthread_mutex_unlock(&mutex_colas_ready_cmn[nivel]);

            if (pcb == NULL) {
                continue;
            }

            registrar_cambio_prioridad(pcb, (uint32_t)(nivel - 1));

            pthread_mutex_lock(&mutex_colas_ready_cmn[pcb->prioridad]);
            queue_push(colas_ready_cmn[pcb->prioridad], pcb);
            pthread_mutex_unlock(&mutex_colas_ready_cmn[pcb->prioridad]);
        }
    }

    return NULL;
}

// Función para bloquear proceso
void bloquear_proceso(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pcb->estado = BLOCK;

    bool iniciar_timeout = false;
    pthread_mutex_lock(&mutex_cola_block);
    if (!pcb_esta_en_cola_block_unlocked(pcb)) {
        list_add(cola_block, pcb);
        iniciar_timeout = true;
    }
    pthread_mutex_unlock(&mutex_cola_block);

    if (!iniciar_timeout) {
        return;
    }

    pthread_t hilo_timeout;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    uint32_t* pid = malloc(sizeof(uint32_t));
    if (pid != NULL) {
        *pid = pcb->pid;
        pthread_create(&hilo_timeout, &attr, hilo_suspension_timeout, pid);
    }
    pthread_attr_destroy(&attr);
}

// Hilo para manejar el timeout de suspensión
static void* hilo_suspension_timeout(void* arg) {
    uint32_t pid = *(uint32_t*)arg;
    free(arg);

    usleep(config_kernel->suspension_timeout * 1000); // milisegundos a microsegundos

    pthread_mutex_lock(&mutex_cola_block);
    t_pcb* pcb = NULL;
    int index = -1;
    for (int i = 0; i < list_size(cola_block); i++) {
        t_pcb* p = list_get(cola_block, i);
        if (p->pid == pid) {
            pcb = p;
            index = i;
            break;
        }
    }
    if (pcb != NULL) {
        int resultado = suspender_proceso_en_memoria(pid);

        if (resultado != MEM_RESULT_OK) {
            pthread_mutex_unlock(&mutex_cola_block);
            log_error(logger, "## (%u) No se pudo suspender en memoria (resultado: %d)", pid, resultado);
            return NULL;
        }

        list_remove(cola_block, index);
        pthread_mutex_unlock(&mutex_cola_block);

        pcb->estado = SUSP_BLOCK;
        pcb->tiempo_suspendido = time(NULL);

        pthread_mutex_lock(&mutex_cola_susp_block);
        list_add(cola_susp_block, pcb);
        pthread_mutex_unlock(&mutex_cola_susp_block);

        log_info(logger, "## (%u) Pasa del estado BLOCK al estado SUSP. BLOCK", pcb->pid);
    } else {
        pthread_mutex_unlock(&mutex_cola_block);
    }

    return NULL;
}

// Función para intentar desuspender procesos
void intentar_desuspender_procesos() {
    pthread_mutex_lock(&mutex_desuspension);

    t_list* procesos_a_desuspender = list_create();

    if (procesos_a_desuspender == NULL) {
        pthread_mutex_unlock(&mutex_desuspension);
        return;
    }

    pthread_mutex_lock(&mutex_cola_susp_ready);
    list_add_all(procesos_a_desuspender, cola_susp_ready);
    pthread_mutex_unlock(&mutex_cola_susp_ready);

    list_sort(procesos_a_desuspender, (void*)comparar_prioridad_tiempo);

    for (int i = 0; i < list_size(procesos_a_desuspender); i++) {
        t_pcb* pcb = list_get(procesos_a_desuspender, i);

        if (pcb == NULL) {
            continue;
        }

        if (pcb->estado != SUSP_READY) {
            continue;
        }

        int resultado = desuspender_proceso_en_memoria(pcb->pid);

        if (resultado == MEM_RESULT_OK) {
            pthread_mutex_lock(&mutex_cola_susp_ready);
            list_remove_element(cola_susp_ready, pcb);
            pthread_mutex_unlock(&mutex_cola_susp_ready);

            encolar_en_ready_por_algoritmo(pcb);

            log_info(logger, "## (%u) Pasa del estado SUSP. READY al estado READY", pcb->pid);

        } else if (resultado != MEM_RESULT_SIN_ESPACIO) {
            log_error(logger, "## (%u) Error al consultar espacio en memoria (resultado: %d)",
                      pcb->pid, resultado);
        }
    }

    list_destroy(procesos_a_desuspender);

    pthread_mutex_unlock(&mutex_desuspension);
}

// Función de comparación para ordenar: mayor prioridad primero, desempate mayor tiempo_suspendido
static bool comparar_prioridad_tiempo(void* a, void* b) {
    t_pcb* pcb_a = (t_pcb*)a;
    t_pcb* pcb_b = (t_pcb*)b;

    if (pcb_a->prioridad != pcb_b->prioridad) {
        return pcb_a->prioridad < pcb_b->prioridad;
    }
    return pcb_a->tiempo_suspendido > pcb_b->tiempo_suspendido;
}

bool consultar_espacio_memoria(t_pcb* pcb) {
    if (pcb == NULL) {
        return false;
    }

    int resultado = desuspender_proceso_en_memoria(pcb->pid);

    if (resultado == MEM_RESULT_OK) {
        return true;
    }

    if (resultado != MEM_RESULT_SIN_ESPACIO) {
        log_error(logger, "## (%u) Error al consultar espacio en memoria (resultado: %d)",
                  pcb->pid, resultado);
    }

    return false;
}
