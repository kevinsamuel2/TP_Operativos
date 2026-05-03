#include "cpu.h"
#include "../../utils/src/utils/handshakes.h"
#include "../../utils/src/utils/hello.h"

// Variables globales
t_log* logger;
t_config_cpu* config_cpu;
int socket_kernel_scheduler = -1;
int socket_kernel_memory = -1;

int main(int argc, char* argv[])
{
    if (argc != 3)
    {
        fprintf(stderr, "Uso: %s [Archivo Config] [Identificador]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* config_path = argv[1];
    char* id_cpu = argv[2];

    t_config* config = config_create(config_path);
    if (config == NULL)
    {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        return EXIT_FAILURE;
    }

    config_cpu = malloc(sizeof(t_config_cpu));
    if (config_cpu == NULL)
    {
        fprintf(stderr, "Error al reservar memoria para config_cpu\n");
        config_destroy(config);
        return EXIT_FAILURE;
    }

    config_cpu->log_level = strdup(config_get_string_value(config, "LOG_LEVEL"));
    config_cpu->ip_kernel_scheduler = strdup(config_get_string_value(config, "IP_KERNEL_SCHEDULER"));
    config_cpu->puerto_kernel_scheduler = strdup(config_get_string_value(config, "PUERTO_KERNEL_SCHEDULER"));
    config_cpu->ip_kernel_memory = strdup(config_get_string_value(config, "IP_KERNEL_MEMORY"));
    config_cpu->puerto_kernel_memory = strdup(config_get_string_value(config, "PUERTO_KERNEL_MEMORY"));
    config_cpu->id_cpu = strdup(id_cpu);

    char nombre_log[50];
    snprintf(nombre_log, sizeof(nombre_log), "cpu_%s.log", config_cpu->id_cpu);

    logger = log_create(nombre_log, "CPU", true, log_level_from_string(config_cpu->log_level));
    if (logger == NULL)
    {
        fprintf(stderr, "Error al crear el logger\n");
        config_destroy(config);
        return EXIT_FAILURE;
    }

    log_info(logger, "=== INICIANDO MODULO CPU ===");
    log_info(logger, "Archivo de configuración: %s", config_path);
    log_info(logger, "Identificador CPU: %s", config_cpu->id_cpu);
    log_info(logger, "IP Kernel Scheduler: %s", config_cpu->ip_kernel_scheduler);
    log_info(logger, "Puerto Kernel Scheduler: %s", config_cpu->puerto_kernel_scheduler);
    log_info(logger, "IP Kernel Memory: %s", config_cpu->ip_kernel_memory);
    log_info(logger, "Puerto Kernel Memory: %s", config_cpu->puerto_kernel_memory);

    if (conectar_a_kernel_scheduler() != 0)
    {
        log_error(logger, "Error al conectar con Kernel Scheduler");
        config_destroy(config);
        liberar_recursos_cpu();
        return EXIT_FAILURE;
    }

    if (conectar_a_kernel_memory() != 0)
    {
        log_error(logger, "Error al conectar con Kernel Memory");
        config_destroy(config);
        liberar_recursos_cpu();
        return EXIT_FAILURE;
    }

    t_registros_cpu registros;
    inicializar_registros(&registros);
    log_info(logger, "Registros inicializados en cero");

    /*
     * IMPORTANTE:
     * No arrancamos automaticamente ejecutar_ciclo_instruccion()
     * porque el Scheduler de ustedes todavia no hace dispatch real de procesos a CPU.
     *
     * Cuando tengan esa parte, el flujo va a ser algo asi:
     *
     * uint32_t pid = ... // recibido desde Kernel Scheduler
     * t_resultado_ciclo resultado = ejecutar_ciclo_instruccion(pid, &registros);
     */

    log_info(logger, "CPU lista para checkpoint 2: fetch/decode/execute preparados");

    config_destroy(config);
    liberar_recursos_cpu();
    return EXIT_SUCCESS;
}

int conectar_a_kernel_scheduler(void)
{
    socket_kernel_scheduler = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_kernel_scheduler == -1)
    {
        return -1;
    }

    struct sockaddr_in direccion_scheduler;
    memset(&direccion_scheduler, 0, sizeof(direccion_scheduler));

    direccion_scheduler.sin_family = AF_INET;
    direccion_scheduler.sin_port = htons(atoi(config_cpu->puerto_kernel_scheduler));

    if (inet_pton(AF_INET, config_cpu->ip_kernel_scheduler, &direccion_scheduler.sin_addr) <= 0)
    {
        close(socket_kernel_scheduler);
        socket_kernel_scheduler = -1;
        return -1;
    }

    if (connect(socket_kernel_scheduler, (struct sockaddr*)&direccion_scheduler, sizeof(direccion_scheduler)) == -1)
    {
        close(socket_kernel_scheduler);
        socket_kernel_scheduler = -1;
        return -1;
    }

    log_info(logger, "## Conectado a Kernel Scheduler");

    int operacion = OP_HANDSHAKE_CPU;
    int resultado = send(socket_kernel_scheduler, &operacion, sizeof(int), 0);
    if (resultado <= 0)
    {
        log_error(logger, "Error enviando handshake a Kernel Scheduler");
        close(socket_kernel_scheduler);
        socket_kernel_scheduler = -1;
        return -1;
    }

    int id_cpu_num = atoi(config_cpu->id_cpu);
    resultado = send(socket_kernel_scheduler, &id_cpu_num, sizeof(int), 0);
    if (resultado <= 0)
    {
        log_error(logger, "Error enviando ID de CPU a Kernel Scheduler");
        close(socket_kernel_scheduler);
        socket_kernel_scheduler = -1;
        return -1;
    }

    log_info(logger, "Handshake enviado a Kernel Scheduler con ID CPU: %d", id_cpu_num);
    return 0;
}

int conectar_a_kernel_memory(void)
{
    socket_kernel_memory = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_kernel_memory == -1)
    {
        return -1;
    }

    struct sockaddr_in direccion_memory;
    memset(&direccion_memory, 0, sizeof(direccion_memory));

    direccion_memory.sin_family = AF_INET;
    direccion_memory.sin_port = htons(atoi(config_cpu->puerto_kernel_memory));

    if (inet_pton(AF_INET, config_cpu->ip_kernel_memory, &direccion_memory.sin_addr) <= 0)
    {
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
        return -1;
    }

    if (connect(socket_kernel_memory, (struct sockaddr*)&direccion_memory, sizeof(direccion_memory)) == -1)
    {
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
        return -1;
    }

    log_info(logger, "## Conectado a Kernel Memory");

    int operacion = OP_HANDSHAKE_CPU;
    int resultado = send(socket_kernel_memory, &operacion, sizeof(int), 0);
    if (resultado <= 0)
    {
        log_error(logger, "Error enviando handshake a Kernel Memory");
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
        return -1;
    }

    log_info(logger, "Handshake enviado a Kernel Memory");
    return 0;
}

void liberar_recursos_cpu(void)
{
    if (socket_kernel_scheduler >= 0)
    {
        close(socket_kernel_scheduler);
        socket_kernel_scheduler = -1;
    }

    if (socket_kernel_memory >= 0)
    {
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
    }

    if (logger != NULL)
    {
        log_destroy(logger);
        logger = NULL;
    }

    if (config_cpu != NULL)
    {
        free(config_cpu->log_level);
        free(config_cpu->ip_kernel_scheduler);
        free(config_cpu->puerto_kernel_scheduler);
        free(config_cpu->ip_kernel_memory);
        free(config_cpu->puerto_kernel_memory);
        free(config_cpu->id_cpu);
        free(config_cpu);
        config_cpu = NULL;
    }
}