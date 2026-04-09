#include "io.h"

// Variables globales
t_log* logger;
t_config_io* config_io;
int socket_kernel = -1;

int main(int argc, char* argv[]) {
    if (validar_argumentos(argc) != 0) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Tipo]\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char* config_path = argv[1];
    const char* tipo = argv[2];
    (void) tipo; // Por ahora solo validamos que exista el argumento

    if (cargar_configuracion(config_path) != 0) {
        return EXIT_FAILURE;
    }

    if (inicializar_logger() != 0) {
        liberar_recursos();
        return EXIT_FAILURE;
    }

    if (conectar_a_kernel() != 0) {
        log_error(logger, "Error al conectar con Kernel Scheduler");
        liberar_recursos();
        return EXIT_FAILURE;
    }

    // Mantener el proceso vivo una vez establecida la conexión
    pause();

    liberar_recursos();
    return EXIT_SUCCESS;
}

int validar_argumentos(int argc) {
    return (argc == 3) ? 0 : -1;
}

int cargar_configuracion(const char* config_path) {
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

    config_destroy(config);

    return 0;

    return 0;
}

int inicializar_logger(void) {
    logger = log_create("io.log", "IO", true, log_level_from_string(config_io->log_level));
    if (logger == NULL) {
        fprintf(stderr, "Error al inicializar el logger\n");
        return -1;
    }
    return 0;
}

int conectar_a_kernel(void) {
    socket_kernel = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_kernel == -1) {
        return -1;
    }

    struct sockaddr_in direccion_kernel;
    direccion_kernel.sin_family = AF_INET;
    direccion_kernel.sin_port = htons(atoi(config_io->puerto_kernel));
    inet_pton(AF_INET, config_io->ip_kernel, &direccion_kernel.sin_addr);

    if (connect(socket_kernel, (struct sockaddr*)&direccion_kernel, sizeof(direccion_kernel)) == -1) {
        close(socket_kernel);
        return -1;
    }

    log_info(logger, "## Conectado a Kernel Scheduler");
    return 0;
}

void liberar_recursos(void) {
    if (socket_kernel > 0) {
        close(socket_kernel);
        socket_kernel = 0;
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
