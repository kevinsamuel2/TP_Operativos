#include <ctype.h>
#include <stdint.h>
#include "kernel-scheduler.h"
#include "../../utils/src/utils/hello.h"
#include "../../utils/src/utils/handshakes.h"

// Variables globales
static t_log* logger;
static t_config_kernel* config_kernel;
static int socket_kernel_memory = -1;

// Colas globales
t_list* cola_block;
t_list* cola_susp_block;
t_list* cola_susp_ready;
t_queue* cola_ready;
t_queue* cola_new;
t_queue* cola_ready_fifo;
t_queue* cola_ready_rr;
t_list* cola_exec;
// Mutex para colas
pthread_mutex_t mutex_cola_block;
pthread_mutex_t mutex_cola_susp_block;
pthread_mutex_t mutex_cola_susp_ready;
pthread_mutex_t mutex_cola_ready;
pthread_mutex_t mutex_cola_new;
pthread_mutex_t mutex_cola_ready_fifo;
pthread_mutex_t mutex_cola_ready_rr;
pthread_mutex_t mutex_cola_exec;

sem_t sem_procesos_new;
sem_t sem_procesos_ready;
sem_t sem_grado_multiprogramacion;

static int cargar_configuracion(char* config_path);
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
static void conectar_e_iniciar_servidor(void);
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
int main(int argc, char* argv[]) {
    validar_argumentos(argc, argv);
    inicializar_sistema(argv[1], argv[2]);
    conectar_e_iniciar_servidor();
    return EXIT_SUCCESS;
}

static void validar_argumentos(int argc, char* argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Path Proceso Inicial]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
}

static void inicializar_sistema(char* config_path, char* proceso_inicial) {
    if (cargar_configuracion(config_path) != 0) {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        exit(EXIT_FAILURE);
    }
    inicializar_logger();
    inicializar_colas_y_mutex();
    iniciar_planificadores();
    crear_procesos_iniciales(proceso_inicial);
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

    FILE* f = fopen(spec, "r");
    if (f == NULL) {
        log_error(logger, "No se pudo abrir archivo de proceso inicial: %s", spec);
        return;
    }

    char linea[128];
    int creados = 0;
    while (fgets(linea, sizeof(linea), f) != NULL) {
        char* p = linea;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0' || *p == '\n' || *p == '#') {
            continue;
        }
        unsigned long pid = strtoul(p, NULL, 10);
        if (pid == 0 || pid > UINT32_MAX) {
            continue;
        }
        t_pcb* pcb = calloc(1, sizeof(t_pcb));
        if (pcb == NULL) {
            log_error(logger, "Sin memoria para PCB inicial");
            continue;
        }
        pcb->pid = (uint32_t)pid;
        pcb->prioridad = 1;
        pcb->program_counter = 0;
        encolar_en_new(pcb);
        creados++;
    }
    fclose(f);
    log_info(logger, "Procesos iniciales desde archivo: %d PCB(s)", creados);
}

static void inicializar_colas_y_mutex() {
    cola_block = list_create();
    cola_susp_block = list_create();
    cola_susp_ready = list_create();
    cola_ready = queue_create();
    cola_new = queue_create();
    cola_ready_fifo = queue_create();
    cola_ready_rr = queue_create();
    cola_exec = list_create();

    pthread_mutex_init(&mutex_cola_new, NULL);
    pthread_mutex_init(&mutex_cola_ready_fifo, NULL);
    pthread_mutex_init(&mutex_cola_ready_rr, NULL);
    pthread_mutex_init(&mutex_cola_exec, NULL);
    pthread_mutex_init(&mutex_cola_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_block, NULL);
    pthread_mutex_init(&mutex_cola_susp_ready, NULL);
    pthread_mutex_init(&mutex_cola_ready, NULL);
    sem_init(&sem_procesos_new, 0, 0);
    sem_init(&sem_procesos_ready, 0, 0);
    sem_init(&sem_grado_multiprogramacion, 0, config_kernel->grado_multiprogramacion);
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
}
static void encolar_en_ready_por_algoritmo(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    pcb->estado = READY;
    pcb->tiempo_llegada_ready = time(NULL);

    if (config_kernel->algoritmo_corto_plazo == FIFO_ALG) {
        pthread_mutex_lock(&mutex_cola_ready_fifo);
        queue_push(cola_ready_fifo, pcb);
        pthread_mutex_unlock(&mutex_cola_ready_fifo);
    } else {
        pcb->quantum_restante = config_kernel->rr_quantum_ms;
        pthread_mutex_lock(&mutex_cola_ready_rr);
        queue_push(cola_ready_rr, pcb);
        pthread_mutex_unlock(&mutex_cola_ready_rr);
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

    if (config_kernel->algoritmo_corto_plazo == FIFO_ALG) {
        pthread_mutex_lock(&mutex_cola_ready_fifo);
        if (!queue_is_empty(cola_ready_fifo)) {
            pcb = queue_pop(cola_ready_fifo);
        }
        pthread_mutex_unlock(&mutex_cola_ready_fifo);
    } else {
        pthread_mutex_lock(&mutex_cola_ready_rr);
        if (!queue_is_empty(cola_ready_rr)) {
            pcb = queue_pop(cola_ready_rr);
        }
        pthread_mutex_unlock(&mutex_cola_ready_rr);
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

    if (config_kernel->algoritmo_corto_plazo == RR_ALG) {
        log_info(logger, "## (%d) Desalojado por quantum. Pasa de EXEC a READY", pcb->pid);
        encolar_en_ready_por_algoritmo(pcb);
        return;
    }

    pcb->estado = EXIT;
    log_info(logger, "## (%d) Pasa del estado EXEC al estado EXIT (FIFO)", pcb->pid);
    sem_post(&sem_grado_multiprogramacion);
    free(pcb);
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

        if (config_kernel->algoritmo_corto_plazo == FIFO_ALG) {
            usleep(200 * 1000);
            manejar_fin_rafaga(pcb, false, true);
        } else {
            usleep(config_kernel->rr_quantum_ms * 1000);
            manejar_fin_rafaga(pcb, false, false);
        }
    }

    return NULL;
}
static void conectar_e_iniciar_servidor(void) {
    if (conectar_a_memoria() != 0) {
        log_error(logger, "Error al conectar con Kernel Memory");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
    iniciar_servidor();
}

static int cargar_configuracion(char* config_path) {
    t_config* config = config_create(config_path);
    if (config == NULL) {
        return -1;
    }

    config_kernel = malloc(sizeof(t_config_kernel));
    if (config_kernel == NULL) {
        config_destroy(config);
        return -1;
    }

    const char* log_level = config_get_string_value(config, "LOG_LEVEL");
    const char* ip_memoria = config_get_string_value(config, "IP_MEMORIA");
    const char* puerto_memoria = config_get_string_value(config, "PUERTO_MEMORIA");
    const char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    int suspension_timeout = config_get_int_value(config, "SUSPENSION_TIMEOUT");
    const char* algoritmo_corto_plazo = config_get_string_value(config, "ALGORITMO_CORTO_PLAZO");
    int rr_quantum_ms = config_has_property(config, "RR_QUANTUM_MS")
        ? config_get_int_value(config, "RR_QUANTUM_MS")
        : 1500;
    int grado_multiprogramacion = config_has_property(config, "GRADO_MULTIPROGRAMACION")
        ? config_get_int_value(config, "GRADO_MULTIPROGRAMACION")
        : 2;

    if (log_level == NULL || ip_memoria == NULL || puerto_memoria == NULL || puerto_escucha == NULL) {
        config_destroy(config);
        free(config_kernel);
        return -1;
    }

    config_kernel->log_level = strdup(log_level);
    config_kernel->ip_memoria = strdup(ip_memoria);
    config_kernel->puerto_memoria = strdup(puerto_memoria);
    config_kernel->puerto_escucha = strdup(puerto_escucha);
    config_kernel->suspension_timeout = suspension_timeout;
    config_kernel->algoritmo_corto_plazo = FIFO_ALG;
    if (algoritmo_corto_plazo != NULL && strcmp(algoritmo_corto_plazo, "RR") == 0) {
        config_kernel->algoritmo_corto_plazo = RR_ALG;
    }
    config_kernel->rr_quantum_ms = rr_quantum_ms > 0 ? (uint32_t)rr_quantum_ms : 1500;
    config_kernel->grado_multiprogramacion =
        grado_multiprogramacion > 0 ? (uint32_t)grado_multiprogramacion : 2;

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

static void liberar_recursos(void) {
    if (socket_kernel_memory >= 0) {
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
    }

    if (logger != NULL) {
        log_destroy(logger);
        logger = NULL;
    }

    if (config_kernel != NULL) {
        free(config_kernel->log_level);
        free(config_kernel->ip_memoria);
        free(config_kernel->puerto_memoria);
        free(config_kernel->puerto_escucha);
        free(config_kernel);
        config_kernel = NULL;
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

    sem_destroy(&sem_procesos_new);
    sem_destroy(&sem_procesos_ready);
    sem_destroy(&sem_grado_multiprogramacion);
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
