#include <ctype.h>
#include <stdint.h>
#include "kernel-scheduler.h"
#include "../../utils/src/utils/hello.h"
#include "../../utils/src/utils/handshakes.h"

#define OP_IO_SLEEP 10
#define OP_IO_STDOUT 11
#define OP_IO_STDIN 12
#define OP_IO_ACK 20
#define OP_IO_STDIN_RESULT 21

// Variables globales
static t_log* logger;
static t_config_kernel* config_kernel;
static int socket_kernel_memory = -1;
static int socket_cpu_dispatch = -1;
static pthread_mutex_t mutex_socket_cpu;
static sem_t sem_cpu_conectada;
static int socket_io_sleep = -1;
static int socket_io_stdout = -1;
static int socket_io_stdin = -1;
static pthread_mutex_t mutex_sockets_io;
static t_list* lista_mutex_kernel;
static pthread_mutex_t mutex_lista_mutex_kernel;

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
pthread_mutex_t mutex_cola_new;
pthread_mutex_t mutex_cola_ready_fifo;
pthread_mutex_t mutex_cola_ready_rr;
pthread_mutex_t* mutex_colas_ready_cmn;
pthread_mutex_t mutex_cola_exec;

sem_t sem_procesos_new;
sem_t sem_procesos_ready;
sem_t sem_grado_multiprogramacion;
typedef struct {
    t_pcb* pcb;
    uint32_t tiempo_ms;
} t_sleep_args;
typedef struct {
    t_pcb* pcb;
    char arg1[64];
    char arg2[64];
} t_stdout_args;
typedef struct {
    t_pcb* pcb;
    char arg1[64];
    char arg2[64];
} t_stdin_args;

static int cargar_configuracion(char* config_path);
static t_planification_algorithm parsear_planification_algorithm(const char* valor);
static int parsear_queues_algorithms(const char* raw, t_algoritmo_cola** algoritmos, uint32_t* cantidad);
static void inicializar_colas_cmn(void);
static void destruir_colas_cmn(void);
static bool prioridad_en_rango(uint32_t prioridad);
static void inicializar_logger(void);
static int conectar_a_memoria(void);
static void iniciar_servidor(void);
static void* manejar_cliente(void* arg);
static void liberar_recursos(void);
static void validar_argumentos(int argc, char* argv[]);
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
static void manejar_fin_rafaga(t_pcb* pcb, bool bloqueo, bool finalizo);
static int enviar_proceso_a_cpu(t_pcb* pcb);
static int recibir_respuesta_cpu(t_pcb* pcb, bool* bloqueo, bool* finalizo);
static char* recibir_string_de_cpu(int socket_cpu);
static int crear_proceso_en_memoria(uint32_t pid, const char* path_instrucciones);
static void manejar_syscall(t_pcb* pcb, const char* nombre_syscall, const char* arg1, const char* arg2, bool* bloqueo, bool* finalizo);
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
static void manejar_mutex_create(const char* nombre_mutex);
static bool manejar_mutex_lock(t_pcb* pcb, const char* nombre_mutex);
static void manejar_mutex_unlock(t_pcb* pcb, const char* nombre_mutex);
static t_mutex_kernel* buscar_mutex_por_nombre(const char* nombre_mutex);
static void destruir_mutex_kernel(void* elemento);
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

static int crear_proceso_en_memoria(uint32_t pid, const char* path_instrucciones) {
    if (socket_kernel_memory < 0 || path_instrucciones == NULL) {
        return -1;
    }

    int operacion = OP_CREATE_PROCESS;
    int pid_int = (int)pid;
    int path_len = strlen(path_instrucciones);

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0) {
        return -1;
    }

    if (send(socket_kernel_memory, &pid_int, sizeof(int), 0) <= 0) {
        return -1;
    }

    if (send(socket_kernel_memory, &path_len, sizeof(int), 0) <= 0) {
        return -1;
    }

    if (send(socket_kernel_memory, path_instrucciones, path_len, 0) <= 0) {
        return -1;
    }

    int respuesta = 0;
    if (recv(socket_kernel_memory, &respuesta, sizeof(int), MSG_WAITALL) <= 0) {
        return -1;
    }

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
            pcb->program_counter = 0;

            encolar_en_new(pcb);
        }

        return;
    }

    uint32_t pid = 1;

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
    pcb->program_counter = 0;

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
    pthread_mutex_init(&mutex_socket_cpu, NULL);
    pthread_mutex_init(&mutex_sockets_io, NULL);
    pthread_mutex_init(&mutex_cola_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_ready, NULL);
    pthread_mutex_init(&mutex_cola_ready, NULL);
    sem_init(&sem_procesos_new, 0, 0);
    sem_init(&sem_procesos_ready, 0, 0);
    sem_init(&sem_grado_multiprogramacion, 0, config_kernel->grado_multiprogramacion);
    sem_init(&sem_cpu_conectada, 0, 0);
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

    log_info(logger, "## (%d) Pasa al estado NEW", pcb->pid);
    sem_post(&sem_procesos_new);
}
static void* hilo_planificador_largo_plazo(void* arg) {
    (void)arg;

    while (1) {
        sem_wait(&sem_procesos_new);
        sem_wait(&sem_grado_multiprogramacion);

        pthread_mutex_lock(&mutex_cola_new);
        t_pcb* pcb = queue_pop(cola_new);
        pthread_mutex_unlock(&mutex_cola_new);

        if (pcb == NULL) {
            sem_post(&sem_grado_multiprogramacion);
            continue;
        }

        encolar_en_ready_por_algoritmo(pcb);

        log_info(logger, "## (%d) Pasa del estado NEW al estado READY", pcb->pid);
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

    log_info(logger, "## (%d) Pasa del estado READY al estado EXEC", pcb->pid);
}

static void quitar_de_exec(t_pcb* pcb) {
    pthread_mutex_lock(&mutex_cola_exec);
    list_remove_element(cola_exec, pcb);
    pthread_mutex_unlock(&mutex_cola_exec);
}

static void manejar_fin_rafaga(t_pcb* pcb, bool bloqueo, bool finalizo) {
    if (pcb == NULL) {
        return;
    }

    quitar_de_exec(pcb);

    if (finalizo) {
        pcb->estado = EXIT;
        log_info(logger, "## (%d) Pasa del estado EXEC al estado EXIT", pcb->pid);
        sem_post(&sem_grado_multiprogramacion);
        free(pcb);
        return;
    }

    if (bloqueo) {
        log_info(logger, "## (%d) Pasa del estado EXEC al estado BLOCK", pcb->pid);
        bloquear_proceso(pcb);
        return;
    }

    encolar_en_ready_por_algoritmo(pcb);
    log_info(logger, "## (%d) Pasa del estado EXEC al estado READY", pcb->pid);
    return;
}

static void* hilo_planificador_corto_plazo(void* arg) {
    (void)arg;

    while (1) {
        sem_wait(&sem_procesos_ready);

        t_pcb* pcb = obtener_siguiente_ready();
        if (pcb == NULL) {
            sem_post(&sem_procesos_ready);
            continue;
        }

        despachar_a_exec(pcb);

        if (enviar_proceso_a_cpu(pcb) != 0) {
            log_error(logger, "No se pudo enviar el proceso %d a CPU", pcb->pid);
            quitar_de_exec(pcb);
            encolar_en_ready_por_algoritmo(pcb);
            continue;
        }

        bool bloqueo = false;
        bool finalizo = false;

        if (recibir_respuesta_cpu(pcb, &bloqueo, &finalizo) != 0) {
            log_error(logger, "No se pudo recibir respuesta de CPU para el proceso %d", pcb->pid);
            quitar_de_exec(pcb);
            encolar_en_ready_por_algoritmo(pcb);
            continue;
        }

        manejar_fin_rafaga(pcb, bloqueo, finalizo);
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
    int grado_multiprogramacion = config_has_property(config, "GRADO_MULTIPROGRAMACION")
        ? config_get_int_value(config, "GRADO_MULTIPROGRAMACION")
        : 2;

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
    config_kernel->grado_multiprogramacion =
        grado_multiprogramacion > 0 ? (uint32_t)grado_multiprogramacion : 2;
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

    if (bytes_recibidos == sizeof(operacion)) {
        if (operacion == OP_HANDSHAKE_CPU) {
            int id_cpu;
            bytes_recibidos = recv(socket_cliente, &id_cpu, sizeof(id_cpu), 0);

            if (bytes_recibidos == sizeof(id_cpu)) {
                log_info(logger, "## CPU %d Conectada", id_cpu);

                pthread_mutex_lock(&mutex_socket_cpu);
                socket_cpu_dispatch = socket_cliente;
                pthread_mutex_unlock(&mutex_socket_cpu);

                sem_post(&sem_cpu_conectada);

                return NULL;
            }

        } else if (operacion == OP_HANDSHAKE_IO) {
            int32_t longitud_tipo;
            bytes_recibidos = recv(socket_cliente, &longitud_tipo, sizeof(longitud_tipo), 0);

            if (bytes_recibidos == sizeof(longitud_tipo) && longitud_tipo > 0) {
                char* tipo_io = malloc(longitud_tipo + 1);

                if (tipo_io != NULL) {
                
                if (recv(socket_cliente, tipo_io, longitud_tipo, 0) == longitud_tipo) {
                tipo_io[longitud_tipo] = '\0';
                log_info(logger, "## IO conectada (tipo=%s)", tipo_io);

                guardar_socket_io(tipo_io, socket_cliente);

                free(tipo_io);
                return NULL;
            } else {
            log_error(logger, "Error al recibir tipo de IO");
            }       
            free(tipo_io);
                } else {
                    log_error(logger, "Error al reservar memoria para tipo IO");
                }
            } else {
                log_error(logger, "Handshake IO invalido");
            }
        }
    }

    close(socket_cliente);
    return NULL;
}

static int enviar_proceso_a_cpu(t_pcb* pcb) {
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

    if (send(socket_cpu, &pcb->quantum_restante, sizeof(uint32_t), 0) <= 0) {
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

static int recibir_respuesta_cpu(t_pcb* pcb, bool* bloqueo, bool* finalizo) {
    if (pcb == NULL || bloqueo == NULL || finalizo == NULL) {
        return -1;
    }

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

    log_info(logger, "[DEBUG] Mensaje recibido de CPU: operacion=%d, pid=%u, pc=%u", operacion, pid, pc);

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

        log_info(logger, "## (%d) - Solicitó syscall: %s", pcb->pid, nombre_syscall);

        if (strlen(arg1) > 0 && strlen(arg2) > 0) {
            log_info(logger, "Syscall %s recibida con parametros: %s %s", nombre_syscall, arg1, arg2);
        } else if (strlen(arg1) > 0) {
            log_info(logger, "Syscall %s recibida con parametro: %s", nombre_syscall, arg1);
        }

        manejar_syscall(pcb, nombre_syscall, arg1, arg2, bloqueo, finalizo);

        free(nombre_syscall);
        free(arg1);
        free(arg2);

        return 0;
    }

    if (operacion == OP_CPU_QUANTUM_EXCEEDED) {
        log_info(logger, "## (%d) Desalojado por fin de quantum", pcb->pid);
        pcb->quantum_restante = config_kernel->rr_quantum;
        *bloqueo = false;
        *finalizo = false;
        return 0;
    }

    log_error(logger, "Operacion desconocida recibida desde CPU: %d", operacion);
    return -1;
}

static void manejar_syscall(t_pcb* pcb, const char* nombre_syscall, const char* arg1, const char* arg2, bool* bloqueo, bool* finalizo) {
    *finalizo = false;
    *bloqueo = true;
    
    if (strcmp(nombre_syscall, "MUTEX_CREATE") == 0) {
    manejar_mutex_create(arg1);
    *bloqueo = false;
    *finalizo = false;
    return;
}

if (strcmp(nombre_syscall, "MUTEX_LOCK") == 0) {
    bool se_bloqueo = manejar_mutex_lock(pcb, arg1);
    *bloqueo = se_bloqueo;
    *finalizo = false;
    return;
}

if (strcmp(nombre_syscall, "MUTEX_UNLOCK") == 0) {
    manejar_mutex_unlock(pcb, arg1);
    *bloqueo = false;
    *finalizo = false;
    return;
}

    if (strcmp(nombre_syscall, "STDOUT") == 0) {
    iniciar_stdout(pcb, arg1, arg2);
    return;
}
if (strcmp(nombre_syscall, "STDIN") == 0) {
    iniciar_stdin(pcb, arg1, arg2);
    return;
}
    if (strcmp(nombre_syscall, "SLEEP") == 0) {
        uint32_t tiempo_ms = (uint32_t)strtoul(arg1, NULL, 10);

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

    (void)arg2;
}

static void* hilo_sleep(void* arg) {
    t_sleep_args* args = (t_sleep_args*)arg;

    t_pcb* pcb = args->pcb;
    uint32_t tiempo_ms = args->tiempo_ms;

    free(args);

    int socket_io = obtener_socket_io("SLEEP");

    if (socket_io < 0) {
        log_error(logger, "No hay IO SLEEP conectada");
        return NULL;
    }

    int32_t operacion = OP_IO_SLEEP;
    int32_t pid = (int32_t)pcb->pid;
    int32_t tiempo = (int32_t)tiempo_ms;

    if (!enviar_int32_a_socket(socket_io, operacion) ||
        !enviar_int32_a_socket(socket_io, pid) ||
        !enviar_int32_a_socket(socket_io, tiempo)) {
        log_error(logger, "Error enviando SLEEP a IO");
        return NULL;
    }

    int32_t respuesta = 0;
    int32_t pid_respuesta = 0;

    if (!recibir_int32_de_socket(socket_io, &respuesta) ||
        !recibir_int32_de_socket(socket_io, &pid_respuesta)) {
        log_error(logger, "Error recibiendo respuesta de IO SLEEP");
        return NULL;
    }

    if (respuesta != OP_IO_ACK || pid_respuesta != pid) {
        log_error(logger, "Respuesta invalida de IO SLEEP");
        return NULL;
    }

    desbloquear_proceso_por_io(pcb);

    return NULL;
}

static void guardar_socket_io(const char* tipo_io, int socket_cliente) {
    pthread_mutex_lock(&mutex_sockets_io);

    if (strcmp(tipo_io, "SLEEP") == 0) {
        socket_io_sleep = socket_cliente;
    } else if (strcmp(tipo_io, "STDOUT") == 0) {
        socket_io_stdout = socket_cliente;
    } else if (strcmp(tipo_io, "STDIN") == 0) {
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

static bool recibir_int32_de_socket(int socket, int32_t* valor) {
    if (valor == NULL) {
        return false;
    }

    ssize_t recibidos = recv(socket, valor, sizeof(int32_t), MSG_WAITALL);
    return recibidos == sizeof(int32_t);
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
        log_info(logger, "## (%d) finalizó IO y pasa a READY", pcb->pid);
        return;
    }

    pthread_mutex_lock(&mutex_cola_susp_block);
    bool estaba_en_susp_block = list_remove_element(cola_susp_block, pcb);
    pthread_mutex_unlock(&mutex_cola_susp_block);

    if (estaba_en_susp_block) {
        pcb->estado = SUSP_READY;

        pthread_mutex_lock(&mutex_cola_susp_ready);
        list_add(cola_susp_ready, pcb);
        pthread_mutex_unlock(&mutex_cola_susp_ready);

        log_info(logger, "## (%d) finalizó IO y pasa a SUSP_READY", pcb->pid);
    }
}

static void iniciar_stdout(t_pcb* pcb, const char* arg1, const char* arg2) {
    t_stdout_args* args = malloc(sizeof(t_stdout_args));

    if (args == NULL) {
        log_error(logger, "No se pudo reservar memoria para STDOUT");
        return;
    }

    args->pcb = pcb;
    strncpy(args->arg1, arg1, sizeof(args->arg1) - 1);
    args->arg1[sizeof(args->arg1) - 1] = '\0';

    strncpy(args->arg2, arg2, sizeof(args->arg2) - 1);
    args->arg2[sizeof(args->arg2) - 1] = '\0';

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

    char texto[128];
    snprintf(texto, sizeof(texto), "STDOUT %s %s\n", args->arg1, args->arg2);

    free(args);

    int socket_io = obtener_socket_io("STDOUT");

    if (socket_io < 0) {
        log_error(logger, "No hay IO STDOUT conectada");
        return NULL;
    }

    int32_t operacion = OP_IO_STDOUT;
    int32_t pid = (int32_t)pcb->pid;
    int32_t longitud_texto = (int32_t)strlen(texto);

    if (!enviar_int32_a_socket(socket_io, operacion) ||
        !enviar_int32_a_socket(socket_io, pid) ||
        !enviar_int32_a_socket(socket_io, longitud_texto) ||
        !enviar_buffer_a_socket(socket_io, texto, longitud_texto)) {
        log_error(logger, "Error enviando STDOUT a IO");
        return NULL;
    }

    int32_t respuesta = 0;
    int32_t pid_respuesta = 0;

    if (!recibir_int32_de_socket(socket_io, &respuesta) ||
        !recibir_int32_de_socket(socket_io, &pid_respuesta)) {
        log_error(logger, "Error recibiendo respuesta de IO STDOUT");
        return NULL;
    }

    if (respuesta != OP_IO_ACK || pid_respuesta != pid) {
        log_error(logger, "Respuesta invalida de IO STDOUT");
        return NULL;
    }

    desbloquear_proceso_por_io(pcb);

    return NULL;
}

static void iniciar_stdin(t_pcb* pcb, const char* arg1, const char* arg2) {
    t_stdin_args* args = malloc(sizeof(t_stdin_args));

    if (args == NULL) {
        log_error(logger, "No se pudo reservar memoria para STDIN");
        return;
    }

    args->pcb = pcb;

    strncpy(args->arg1, arg1, sizeof(args->arg1) - 1);
    args->arg1[sizeof(args->arg1) - 1] = '\0';

    strncpy(args->arg2, arg2, sizeof(args->arg2) - 1);
    args->arg2[sizeof(args->arg2) - 1] = '\0';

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
    int32_t tamanio = (int32_t)strtol(args->arg2, NULL, 10);

    free(args);

    int socket_io = obtener_socket_io("STDIN");

    if (socket_io < 0) {
        log_error(logger, "No hay IO STDIN conectada");
        return NULL;
    }

    int32_t operacion = OP_IO_STDIN;
    int32_t pid = (int32_t)pcb->pid;

    if (!enviar_int32_a_socket(socket_io, operacion) ||
        !enviar_int32_a_socket(socket_io, pid) ||
        !enviar_int32_a_socket(socket_io, tamanio)) {
        log_error(logger, "Error enviando STDIN a IO");
        return NULL;
    }

    int32_t respuesta = 0;
    int32_t pid_respuesta = 0;
    int32_t tamanio_respuesta = 0;

    if (!recibir_int32_de_socket(socket_io, &respuesta) ||
        !recibir_int32_de_socket(socket_io, &pid_respuesta) ||
        !recibir_int32_de_socket(socket_io, &tamanio_respuesta)) {
        log_error(logger, "Error recibiendo respuesta de IO STDIN");
        return NULL;
    }

    if (respuesta != OP_IO_STDIN_RESULT || pid_respuesta != pid) {
        log_error(logger, "Respuesta invalida de IO STDIN");
        return NULL;
    }

    char* texto = calloc((size_t)tamanio_respuesta + 1, 1);
    if (texto == NULL) {
        log_error(logger, "No se pudo reservar memoria para resultado STDIN");
        return NULL;
    }

    if (tamanio_respuesta > 0) {
        if (recv(socket_io, texto, (size_t)tamanio_respuesta, MSG_WAITALL) <= 0) {
            free(texto);
            log_error(logger, "Error recibiendo texto de IO STDIN");
            return NULL;
        }
    }

    log_info(logger, "## (%d) STDIN recibido: %s", pcb->pid, texto);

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

        log_info(logger, "## (%d) tomó mutex %s", pcb->pid, nombre_mutex);
        return false;
    }

    queue_push(mutex->cola_bloqueados, pcb);

    pthread_mutex_unlock(&mutex_lista_mutex_kernel);

    log_info(logger, "## (%d) bloqueado por mutex %s", pcb->pid, nombre_mutex);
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
        log_error(logger, "## (%d) intento liberar mutex %s sin ser duenio", pcb->pid, nombre_mutex);
        return;
    }

    if (!queue_is_empty(mutex->cola_bloqueados)) {
        t_pcb* pcb_desbloqueado = queue_pop(mutex->cola_bloqueados);

        mutex->tomado = true;
        mutex->pid_duenio = pcb_desbloqueado->pid;

        pthread_mutex_unlock(&mutex_lista_mutex_kernel);

        desbloquear_proceso_por_io(pcb_desbloqueado);

        log_info(logger, "## (%d) liberó mutex %s y se asignó a PID %d",
                 pcb->pid,
                 nombre_mutex,
                 pcb_desbloqueado->pid);

        return;
    }

    mutex->tomado = false;
    mutex->pid_duenio = 0;

    pthread_mutex_unlock(&mutex_lista_mutex_kernel);

    log_info(logger, "## (%d) liberó mutex %s", pcb->pid, nombre_mutex);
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

    if (socket_cpu_dispatch >= 0) {
    close(socket_cpu_dispatch);
    socket_cpu_dispatch = -1;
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
    pthread_mutex_destroy(&mutex_socket_cpu);
    pthread_mutex_destroy(&mutex_sockets_io);
    pthread_mutex_destroy(&mutex_lista_mutex_kernel);

    sem_destroy(&sem_procesos_new);
    sem_destroy(&sem_procesos_ready);
    sem_destroy(&sem_grado_multiprogramacion);
    sem_destroy(&sem_cpu_conectada);
}

// Funciones auxiliares
// static bool pcb_por_pid(void* item, void* pid) {
//     t_pcb* pcb = (t_pcb*)item;
//     return pcb->pid == *(uint32_t*)pid;
// }

// Función para bloquear proceso
void bloquear_proceso(t_pcb* pcb) {
    pthread_mutex_lock(&mutex_cola_block);
    list_add(cola_block, pcb);
    pthread_mutex_unlock(&mutex_cola_block);

    // Crear hilo detached para timeout
    pthread_t hilo_timeout;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    uint32_t* pid = malloc(sizeof(uint32_t));
    *pid = pcb->pid;
    pthread_create(&hilo_timeout, &attr, hilo_suspension_timeout, pid);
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
        list_remove(cola_block, index);
        pthread_mutex_unlock(&mutex_cola_block);

        pcb->estado = SUSP_BLOCK;
        pcb->tiempo_suspendido = time(NULL);

        pthread_mutex_lock(&mutex_cola_susp_block);
        list_add(cola_susp_block, pcb);
        pthread_mutex_unlock(&mutex_cola_susp_block);

        log_info(logger, "## (%d) Pasa del estado BLOCK al estado SUSP_BLOCK", pcb->pid);
    } else {
        pthread_mutex_unlock(&mutex_cola_block);
    }

    return NULL;
}

// Función para intentar desuspender procesos
void intentar_desuspender_procesos() {
    t_list* procesos_a_desuspender = list_create();

    // Juntar procesos de susp_block y susp_ready
    pthread_mutex_lock(&mutex_cola_susp_block);
    list_add_all(procesos_a_desuspender, cola_susp_block);
    pthread_mutex_unlock(&mutex_cola_susp_block);

    pthread_mutex_lock(&mutex_cola_susp_ready);
    list_add_all(procesos_a_desuspender, cola_susp_ready);
    pthread_mutex_unlock(&mutex_cola_susp_ready);

    // Ordenar por prioridad (mayor primero), desempate por tiempo_suspendido (mayor tiempo primero)
    list_sort(procesos_a_desuspender, (void*)comparar_prioridad_tiempo);

    // Iterar y desuspender si hay espacio
    for (int i = 0; i < list_size(procesos_a_desuspender); i++) {
        t_pcb* pcb = list_get(procesos_a_desuspender, i);
        if (consultar_espacio_memoria(pcb)) {
            estado_proceso estado_anterior = pcb->estado;

            if (pcb->estado == SUSP_BLOCK) {
                pthread_mutex_lock(&mutex_cola_susp_block);
                list_remove_element(cola_susp_block, pcb);
                pthread_mutex_unlock(&mutex_cola_susp_block);
            } else if (pcb->estado == SUSP_READY) {
                pthread_mutex_lock(&mutex_cola_susp_ready);
                list_remove_element(cola_susp_ready, pcb);
                pthread_mutex_unlock(&mutex_cola_susp_ready);
            }

            encolar_en_ready_por_algoritmo(pcb);

            const char* nombre_estado =
                (estado_anterior == SUSP_BLOCK) ? "SUSP_BLOCK" : "SUSP_READY";
            log_info(logger, "## (%d) Pasa del estado %s al estado READY", pcb->pid, nombre_estado);
        }
    }

    list_destroy(procesos_a_desuspender);
}

// Función de comparación para ordenar: mayor prioridad primero, desempate mayor tiempo_suspendido
static bool comparar_prioridad_tiempo(void* a, void* b) {
    t_pcb* pcb_a = (t_pcb*)a;
    t_pcb* pcb_b = (t_pcb*)b;

    if (pcb_a->prioridad != pcb_b->prioridad) {
        return pcb_a->prioridad > pcb_b->prioridad; // Mayor prioridad primero
    }
    return pcb_a->tiempo_suspendido > pcb_b->tiempo_suspendido; // Mayor tiempo primero
}

// Mock de consultar espacio memoria
bool consultar_espacio_memoria(t_pcb* pcb) {
    // Esqueleto: siempre devuelve true para testing
    return true;
}
