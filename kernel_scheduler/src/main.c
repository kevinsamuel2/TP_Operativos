#include <stdint.h>
#include "kernel-scheduler.h"
#include "../../utils/src/utils/hello.h"
#include "../../utils/src/utils/handshakes.h"

// Variables globales
static t_log* logger;
static t_config_kernel* config_kernel;
static int socket_kernel_memory = -1;

static int cargar_configuracion(char* config_path);
static void inicializar_logger(void);
static int conectar_a_memoria(void);
static void iniciar_servidor(void);
static void* manejar_cliente(void* arg);
static void liberar_recursos(void);
static void validar_argumentos(int argc, char* argv[]);
static void inicializar_sistema(char* config_path);
static void conectar_e_iniciar_servidor(void);

int main(int argc, char* argv[]) {
    validar_argumentos(argc, argv);
    inicializar_sistema(argv[1]);
    conectar_e_iniciar_servidor();
    return EXIT_SUCCESS;
}

static void validar_argumentos(int argc, char* argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Path Proceso Inicial]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
}

static void inicializar_sistema(char* config_path) {
    if (cargar_configuracion(config_path) != 0) {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        exit(EXIT_FAILURE);
    }
    inicializar_logger();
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

    if (log_level == NULL || ip_memoria == NULL || puerto_memoria == NULL || puerto_escucha == NULL) {
        config_destroy(config);
        free(config_kernel);
        return -1;
    }

    config_kernel->log_level = strdup(log_level);
    config_kernel->ip_memoria = strdup(ip_memoria);
    config_kernel->puerto_memoria = strdup(puerto_memoria);
    config_kernel->puerto_escucha = strdup(puerto_escucha);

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
}
