#include "cpu.h"
#include "../../utils/src/utils/handshakes.h"
#include "../../utils/src/utils/hello.h"

// Variables globales
t_log* logger;
t_config_cpu* config_cpu;

int main(int argc, char* argv[])
{
    // CPU espera:
    // argv[0] = nombre del programa
    // argv[1] = archivo de configuración
    // argv[2] = identificador
    if (argc != 3)
    {
        fprintf(stderr, "Uso: %s [Archivo Config] [Identificador]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* config_path = argv[1];
    char* id_cpu = argv[2];

    // Crear config
    t_config* config = config_create(config_path);

    if (config == NULL)
    {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        return EXIT_FAILURE;
    }

    // Reservar memoria para estructura de config
    config_cpu = malloc(sizeof(t_config_cpu));
    if (config_cpu == NULL)
    {
        fprintf(stderr, "Error al reservar memoria para config_cpu\n");
        config_destroy(config);
        return EXIT_FAILURE;
    }

    // Cargar datos del config
    config_cpu->log_level = strdup(config_get_string_value(config, "LOG_LEVEL"));
    config_cpu->ip_kernel_scheduler = strdup(config_get_string_value(config, "IP_KERNEL_SCHEDULER"));
    config_cpu->puerto_kernel_scheduler = strdup(config_get_string_value(config, "PUERTO_KERNEL_SCHEDULER"));
    config_cpu->ip_kernel_memory = strdup(config_get_string_value(config, "IP_KERNEL_MEMORY"));
    config_cpu->puerto_kernel_memory = strdup(config_get_string_value(config, "PUERTO_KERNEL_MEMORY"));
    config_cpu->id_cpu = strdup(id_cpu);

    // Crear logger (uno por CPU)
    char nombre_log[50];
    snprintf(nombre_log, sizeof(nombre_log), "cpu_%s.log", config_cpu->id_cpu);

    logger = log_create(nombre_log, "CPU", true, log_level_from_string(config_cpu->log_level));

    if (logger == NULL)
    {
        fprintf(stderr, "Error al crear el logger\n");
        config_destroy(config);
        return EXIT_FAILURE;
    }

    // Logs iniciales
    log_info(logger, "=== INICIANDO MODULO CPU ===");
    log_info(logger, "Archivo de configuración: %s", config_path);
    log_info(logger, "Identificador CPU: %s", config_cpu->id_cpu);
    log_info(logger, "IP Kernel Scheduler: %s", config_cpu->ip_kernel_scheduler);
    log_info(logger, "Puerto Kernel Scheduler: %s", config_cpu->puerto_kernel_scheduler);
    log_info(logger, "IP Kernel Memory: %s", config_cpu->ip_kernel_memory);
    log_info(logger, "Puerto Kernel Memory: %s", config_cpu->puerto_kernel_memory);

    // Conectar a Kernel Scheduler
    if (conectar_a_kernel_scheduler() != 0)
    {
        log_error(logger, "Error al conectar con Kernel Scheduler");
        config_destroy(config);
        return EXIT_FAILURE;
    }

    // Conectar a Kernel Memory
    if (conectar_a_kernel_memory() != 0)
    {
        log_error(logger, "Error al conectar con Kernel Memory");
        config_destroy(config);
        return EXIT_FAILURE;
    }

    log_info(logger, "CPU lista para continuar con las siguientes etapas del TP");

    config_destroy(config);
    return EXIT_SUCCESS;
}

// =======================
// CONEXION A SCHEDULER
// =======================
int conectar_a_kernel_scheduler(void)
{
    int socket_scheduler = socket(AF_INET, SOCK_STREAM, 0);

    if (socket_scheduler == -1)
    {
        return -1;
    }

    struct sockaddr_in direccion_scheduler;
    memset(&direccion_scheduler, 0, sizeof(direccion_scheduler));

    direccion_scheduler.sin_family = AF_INET;
    direccion_scheduler.sin_port = htons(atoi(config_cpu->puerto_kernel_scheduler));

    if (inet_pton(AF_INET, config_cpu->ip_kernel_scheduler, &direccion_scheduler.sin_addr) <= 0)
    {
        close(socket_scheduler);
        return -1;
    }

    if (connect(socket_scheduler, (struct sockaddr*)&direccion_scheduler, sizeof(direccion_scheduler)) == -1)
    {
        close(socket_scheduler);
        return -1;
    }

    log_info(logger, "## Conectado a Kernel Scheduler");

    // Handshake
    int operacion = OP_HANDSHAKE_CPU;
    int resultado = send(socket_scheduler, &operacion, sizeof(int), 0);

    if (resultado <= 0)
    {
        log_error(logger, "Error enviando handshake a Kernel Scheduler");
        close(socket_scheduler);
        return -1;
    }

    // Enviar ID CPU (IMPORTANTE)
    int id_cpu_num = atoi(config_cpu->id_cpu);
    resultado = send(socket_scheduler, &id_cpu_num, sizeof(int), 0);

    if (resultado <= 0)
    {
        log_error(logger, "Error enviando ID de CPU a Kernel Scheduler");
        close(socket_scheduler);
        return -1;
    }

    log_info(logger, "Handshake enviado a Kernel Scheduler con ID CPU: %d", id_cpu_num);

    close(socket_scheduler);
    return 0;
}

// =======================
// CONEXION A MEMORY
// =======================
int conectar_a_kernel_memory(void)
{
    int socket_memory = socket(AF_INET, SOCK_STREAM, 0);

    if (socket_memory == -1)
    {
        return -1;
    }

    struct sockaddr_in direccion_memory;
    memset(&direccion_memory, 0, sizeof(direccion_memory));

    direccion_memory.sin_family = AF_INET;
    direccion_memory.sin_port = htons(atoi(config_cpu->puerto_kernel_memory));

    if (inet_pton(AF_INET, config_cpu->ip_kernel_memory, &direccion_memory.sin_addr) <= 0)
    {
        close(socket_memory);
        return -1;
    }

    if (connect(socket_memory, (struct sockaddr*)&direccion_memory, sizeof(direccion_memory)) == -1)
    {
        close(socket_memory);
        return -1;
    }

    log_info(logger, "## Conectado a Kernel Memory");

    int operacion = OP_HANDSHAKE_CPU;
    int resultado = send(socket_memory, &operacion, sizeof(int), 0);

    if (resultado <= 0)
    {
        log_error(logger, "Error enviando handshake a Kernel Memory");
        close(socket_memory);
        return -1;
    }

    log_info(logger, "Handshake enviado a Kernel Memory");

    close(socket_memory);
    return 0;
}