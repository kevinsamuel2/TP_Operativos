#define _POSIX_C_SOURCE 200809L

#include "io.h"
#include "../../utils/src/utils/hello.h"
#include "../../utils/src/utils/handshakes.h"
#include <sys/socket.h>

// Variables globales
static t_log* logger;
static t_config_io* config_io;
static int socket_kernel = -1;

// Declaraciones de funciones
static void mostrar_uso(const char* programa);
static int validar_argumentos(int argc);
static int cargar_configuracion(const char* config_path);
static int inicializar_logger(void);
static int conectar_a_kernel_scheduler(const char* tipo);
static int enviar_handshake(int socket, const char* tipo);
static void esperar_comunicacion(void);

static void inicializar_programa(int argc, char* argv[]);
static void configurar_programa(const char* config_path);
static void iniciar_logger();
static void conectar_kernel(const char* tipo);
static void ejecutar_programa();
static void finalizar_programa();

// Implementaciones
static void mostrar_uso(const char* programa) {
    fprintf(stderr, "Uso: %s [Archivo Config] [Tipo]\n", programa);
}

static int validar_argumentos(int argc) {
    return (argc == 3) ? 0 : -1;
}

static int cargar_configuracion(const char* config_path) {
    t_config* config = config_create((char*)config_path);
    if (config == NULL) {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        return -1;
    }

    config_io = malloc(sizeof(t_config_io));
    if (config_io == NULL) {
        config_destroy(config);
        fprintf(stderr, "Error de memoria al inicializar la configuración\n");
        return -1;
    }

    const char* log_level = config_get_string_value(config, "LOG_LEVEL");
    const char* ip_kernel = config_get_string_value(config, "IP_KERNEL");
    const char* puerto_kernel = config_get_string_value(config, "PUERTO_KERNEL");

    if (log_level == NULL || ip_kernel == NULL || puerto_kernel == NULL) {
        config_destroy(config);
        fprintf(stderr, "Falta una clave obligatoria en la configuración\n");
        free(config_io);
        config_io = NULL;
        return -1;
    }

    config_io->log_level = strdup(log_level);
    config_io->ip_kernel = strdup(ip_kernel);
    config_io->puerto_kernel = strdup(puerto_kernel);

    if (config_io->log_level == NULL || config_io->ip_kernel == NULL || config_io->puerto_kernel == NULL) {
        free(config_io->log_level);
        free(config_io->ip_kernel);
        free(config_io->puerto_kernel);
        free(config_io);
        config_io = NULL;
        config_destroy(config);
        fprintf(stderr, "Error de memoria al inicializar la configuración\n");
        return -1;
    }

    config_destroy(config);
    return 0;
}

static int inicializar_logger(void) {
    logger = log_create("io.log", "IO", true, log_level_from_string(config_io->log_level));
    if (logger == NULL) {
        fprintf(stderr, "Error al inicializar el logger\n");
        return -1;
    }
    return 0;
}

static int conectar_a_kernel_scheduler(const char* tipo) {
    socket_kernel = crear_conexion(config_io->ip_kernel, config_io->puerto_kernel);
    if (socket_kernel == -1) {
        return -1;
    }

    log_info(logger, "## Conectado a Kernel Scheduler");

    if (enviar_handshake(socket_kernel, tipo) != 0) {
        log_error(logger, "Error enviando handshake a Kernel Scheduler");
        close(socket_kernel);
        socket_kernel = -1;
        return -1;
    }

    return 0;
}

static int enviar_handshake(int socket, const char* tipo) {
    int32_t operacion = OP_HANDSHAKE_IO;
    int32_t longitud_tipo = tipo ? (int32_t)strlen(tipo) : 0;

    if (send(socket, &operacion, sizeof(operacion), 0) != sizeof(operacion)) {
        return -1;
    }

    if (send(socket, &longitud_tipo, sizeof(longitud_tipo), 0) != sizeof(longitud_tipo)) {
        return -1;
    }

    if (longitud_tipo > 0) {
        if (send(socket, tipo, longitud_tipo, 0) != longitud_tipo) {
            return -1;
        }
    }

    return 0;
}

static void esperar_comunicacion(void) {
    pause();
}

static void inicializar_programa(int argc, char* argv[]) {
    if (validar_argumentos(argc) != 0) {
        mostrar_uso(argv[0]);
        exit(EXIT_FAILURE);
    }
}

static void configurar_programa(const char* config_path) {
    if (cargar_configuracion(config_path) != 0) {
        exit(EXIT_FAILURE);
    }
}

static void iniciar_logger() {
    if (inicializar_logger() != 0) {
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
}

static void conectar_kernel(const char* tipo) {
    if (conectar_a_kernel_scheduler(tipo) != 0) {
        log_error(logger, "Error al conectar con Kernel Scheduler");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
}

static void ejecutar_programa() {
    esperar_comunicacion();
}

static void finalizar_programa() {
    liberar_recursos();
}

int main(int argc, char* argv[]) {
    inicializar_programa(argc, argv);
    configurar_programa(argv[1]);
    iniciar_logger();
    conectar_kernel(argv[2]);
    ejecutar_programa();
    finalizar_programa();
    return EXIT_SUCCESS;
}

void liberar_recursos(void) {
    if (socket_kernel > 0) {
        close(socket_kernel);
        socket_kernel = -1;
    }

    if (logger != NULL) {
        log_destroy(logger);
        logger = NULL;
    }

    if (config_io != NULL) {
        free(config_io->log_level);
        free(config_io->ip_kernel);
        free(config_io->puerto_kernel);
        free(config_io);
        config_io = NULL;
    }
}

