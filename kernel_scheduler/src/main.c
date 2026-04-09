#include "kernel-scheduler.h"

// Variables globales
t_log* logger;
t_config_kernel* config_kernel;

// Función principal
int main(int argc, char* argv[]) {
    // Validar argumentos
    if (argc != 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Path Proceso Inicial]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* config_path = argv[1];
    char* proceso_inicial_path = argv[2];  // No usado en este checkpoint

    // Cargar configuración
    t_config* config = config_create(config_path);
    if (config == NULL) {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        return EXIT_FAILURE;
    }

    config_kernel = malloc(sizeof(t_config_kernel));
    config_kernel->log_level = strdup(config_get_string_value(config, "LOG_LEVEL"));
    config_kernel->planification_algorithm = strdup(config_get_string_value(config, "PLANIFICATION_ALGORITHM"));
    config_kernel->queues_algorithms = strdup(config_get_string_value(config, "QUEUES_ALGORITHMS"));
    config_kernel->rr_quantum = config_get_int_value(config, "RR_QUANTUM");
    config_kernel->queue_preemption = strdup(config_get_string_value(config, "QUEUE_PREEMPTION"));
    config_kernel->suspension_timeout = config_get_int_value(config, "SUSPENSION_TIMEOUT");
    config_kernel->ip_memoria = strdup(config_get_string_value(config, "IP_MEMORIA"));
    config_kernel->puerto_memoria = strdup(config_get_string_value(config, "PUERTO_MEMORIA"));
    config_kernel->puerto_escucha = strdup(config_get_string_value(config, "PUERTO_ESCUCHA"));

    // Inicializar logger
    logger = log_create("kernel_scheduler.log", "KERNEL_SCHEDULER", true, log_level_from_string(config_kernel->log_level));

    // Conectar a Kernel Memory
    if (conectar_a_memoria() != 0) {
        log_error(logger, "Error al conectar con Kernel Memory");
        return EXIT_FAILURE;
    }

    // Iniciar servidor para escuchar conexiones de CPU e IO
    iniciar_servidor();

    // Liberar recursos (nunca se llega aquí en este esqueleto)
    config_destroy(config);
    free(config_kernel->log_level);
    free(config_kernel->planification_algorithm);
    free(config_kernel->queues_algorithms);
    free(config_kernel->queue_preemption);
    free(config_kernel->ip_memoria);
    free(config_kernel->puerto_memoria);
    free(config_kernel->puerto_escucha);
    free(config_kernel);
    log_destroy(logger);

    return EXIT_SUCCESS;
}

// Función para conectar como cliente a Kernel Memory
int conectar_a_memoria() {
    // Crear socket
    int socket_memoria = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_memoria == -1) {
        return -1;
    }

    // Configurar dirección
    struct sockaddr_in direccion_memoria;
    direccion_memoria.sin_family = AF_INET;
    direccion_memoria.sin_port = htons(atoi(config_kernel->puerto_memoria));
    inet_pton(AF_INET, config_kernel->ip_memoria, &direccion_memoria.sin_addr);

    // Conectar
    if (connect(socket_memoria, (struct sockaddr*)&direccion_memoria, sizeof(direccion_memoria)) == -1) {
        close(socket_memoria);
        return -1;
    }

    // Log de conexión exitosa
    log_info(logger, "## Conectado a Kernel Memory");

    // Cerrar socket (por ahora, ya que no se usa más en este checkpoint)
    close(socket_memoria);

    return 0;
}

// Función para iniciar el servidor multihilo
void iniciar_servidor() {
    // Crear socket servidor
    int socket_servidor = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_servidor == -1) {
        log_error(logger, "Error al crear socket servidor");
        exit(EXIT_FAILURE);
    }

    // Configurar dirección
    struct sockaddr_in direccion_servidor;
    direccion_servidor.sin_family = AF_INET;
    direccion_servidor.sin_port = htons(atoi(config_kernel->puerto_escucha));
    direccion_servidor.sin_addr.s_addr = INADDR_ANY;

    // Bind
    if (bind(socket_servidor, (struct sockaddr*)&direccion_servidor, sizeof(direccion_servidor)) == -1) {
        log_error(logger, "Error en bind");
        close(socket_servidor);
        exit(EXIT_FAILURE);
    }

    // Listen
    if (listen(socket_servidor, SOMAXCONN) == -1) {
        log_error(logger, "Error en listen");
        close(socket_servidor);
        exit(EXIT_FAILURE);
    }

    log_info(logger, "Servidor iniciado, esperando conexiones...");

    // Bucle infinito para aceptar conexiones
    while (1) {
        struct sockaddr_in direccion_cliente;
        socklen_t tam_direccion = sizeof(direccion_cliente);

        int socket_cliente = accept(socket_servidor, (struct sockaddr*)&direccion_cliente, &tam_direccion);
        if (socket_cliente == -1) {
            log_error(logger, "Error en accept");
            continue;
        }

        // Crear hilo para manejar el cliente
        pthread_t hilo_cliente;
        int* socket_ptr = malloc(sizeof(int));
        *socket_ptr = socket_cliente;
        pthread_create(&hilo_cliente, NULL, manejar_cliente, socket_ptr);
        pthread_detach(hilo_cliente);  // Hilo independiente
    }

    close(socket_servidor);
}

// Función para manejar un cliente (CPU o IO) en un hilo separado
void* manejar_cliente(void* arg) {
    int socket_cliente = *(int*)arg;
    free(arg);

    // Esbozo: Recibir handshake
    // Asumir que el cliente envía OP_HANDSHAKE_CPU seguido de ID
    int operacion;
    recv(socket_cliente, &operacion, sizeof(int), 0);

    if (operacion == OP_HANDSHAKE_CPU) {
        int id_cpu;
        recv(socket_cliente, &id_cpu, sizeof(int), 0);
        log_info(logger, "## CPU %d Conectada", id_cpu);
    }

    // Cerrar socket (esbozo, en implementación real se manejaría la comunicación continua)
    close(socket_cliente);

    return NULL;
}
