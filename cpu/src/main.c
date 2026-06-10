#include "cpu.h"
#include "instrucciones.h"
#include "ciclo_instruccion.h"
#include "mmu_cpu.h"

// Variables globales
t_log* logger;
t_config_cpu* config_cpu;
int socket_kernel_scheduler = -1;
int socket_kernel_memory = -1;

static int recibir_uint32(int socket, uint32_t* valor);
static int enviar_resultado_a_scheduler(int operacion, uint32_t pid, uint32_t pc);
static int enviar_syscall_a_scheduler(uint32_t pid, uint32_t pc, t_instruccion_decodificada instruccion);
static int enviar_string_a_scheduler(const char* texto);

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
        liberar_recursos_cpu();
        return EXIT_FAILURE;
    }

    log_info(logger, "CPU iniciada");
    log_info(logger, "ID CPU: %s", config_cpu->id_cpu);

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
    mmu_cpu_deshabilitar();

    log_info(logger, "Registros inicializados");
    log_info(logger, "MMU preparada");

    esperar_procesos_del_scheduler(&registros);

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

    log_info(logger, "CPU identificada ante Kernel Scheduler: %d", id_cpu_num);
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

    log_info(logger, "CPU identificada ante Kernel Memory");
    return 0;
}

void esperar_procesos_del_scheduler(t_registros_cpu* registros)
{
    if (registros == NULL)
    {
        return;
    }

    while (1)
    {
        int operacion = 0;
        ssize_t recibidos = recv(socket_kernel_scheduler, &operacion, sizeof(int), MSG_WAITALL);

        if (recibidos <= 0)
        {
            log_info(logger, "Conexion con Kernel Scheduler finalizada");
            return;
        }

        if (operacion != OP_DISPATCH_PROCESS)
        {
            log_error(logger, "Operacion desconocida desde Kernel Scheduler: %d", operacion);
            continue;
        }

        uint32_t pid = 0;
        uint32_t pc = 0;
        uint32_t quantum = 0;

        if (recibir_uint32(socket_kernel_scheduler, &pid) != 0 ||
            recibir_uint32(socket_kernel_scheduler, &pc) != 0 ||
            recibir_uint32(socket_kernel_scheduler, &quantum) != 0)
        {
            log_error(logger, "Error recibiendo proceso desde Kernel Scheduler");
            return;
        }

        registros->pc = pc;

        log_info(logger, "Proceso recibido - PID: %u - PC: %u", pid, registros->pc);

        t_instruccion_decodificada instruccion;
        memset(&instruccion, 0, sizeof(t_instruccion_decodificada));

        t_resultado_ciclo resultado = ejecutar_ciclo_instruccion(pid, registros, &instruccion, quantum);

        if (resultado == CICLO_FIN_PROCESO)
        {
            enviar_resultado_a_scheduler(OP_CPU_FINISHED, pid, registros->pc);
        }
        else if (resultado == CICLO_SYSCALL)
        {
            enviar_syscall_a_scheduler(pid, registros->pc, instruccion);
        }
        else if (resultado == CICLO_QUANTUM_EXCEEDED)
        {
            enviar_resultado_a_scheduler(OP_CPU_QUANTUM_EXCEEDED, pid, registros->pc);
        }
        else if (resultado == CICLO_SEG_FAULT)
        {
            log_error(logger, "SEG_FAULT informado al Kernel Scheduler - PID: %u - PC: %u", pid, registros->pc);
            enviar_resultado_a_scheduler(OP_CPU_ERROR, pid, registros->pc);
        }
        else
        {
            enviar_resultado_a_scheduler(OP_CPU_ERROR, pid, registros->pc);
        }
    }
}

static int recibir_uint32(int socket, uint32_t* valor)
{
    if (valor == NULL)
    {
        return -1;
    }

    ssize_t recibidos = recv(socket, valor, sizeof(uint32_t), MSG_WAITALL);
    if (recibidos != sizeof(uint32_t))
    {
        return -1;
    }

    return 0;
}

static int enviar_resultado_a_scheduler(int operacion, uint32_t pid, uint32_t pc)
{
    if (send(socket_kernel_scheduler, &operacion, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_scheduler, &pid, sizeof(uint32_t), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_scheduler, &pc, sizeof(uint32_t), 0) <= 0)
    {
        return -1;
    }

    return 0;
}

static int enviar_string_a_scheduler(const char* texto)
{
    uint32_t longitud = 0;

    if (texto != NULL)
    {
        longitud = strlen(texto);
    }

    if (send(socket_kernel_scheduler, &longitud, sizeof(uint32_t), 0) <= 0)
    {
        return -1;
    }

    if (longitud > 0 &&
        send(socket_kernel_scheduler, texto, longitud, 0) <= 0)
    {
        return -1;
    }

    return 0;
}

static int enviar_syscall_a_scheduler(uint32_t pid, uint32_t pc, t_instruccion_decodificada instruccion)
{
    int operacion = OP_CPU_SYSCALL;
    log_info(logger, "[DEBUG] Enviando syscall %s (PID: %u, PC: %u, arg1: %s, arg2: %s)",
        instruccion.opcode, pid, pc, instruccion.arg1, instruccion.arg2);

    if (send(socket_kernel_scheduler, &operacion, sizeof(int), 0) <= 0)
    {
        log_error(logger, "[DEBUG] Error enviando operacion syscall a scheduler");
        return -1;
    }

    if (send(socket_kernel_scheduler, &pid, sizeof(uint32_t), 0) <= 0)
    {
        log_error(logger, "[DEBUG] Error enviando pid a scheduler");
        return -1;
    }

    if (send(socket_kernel_scheduler, &pc, sizeof(uint32_t), 0) <= 0)
    {
        log_error(logger, "[DEBUG] Error enviando pc a scheduler");
        return -1;
    }

    if (enviar_string_a_scheduler(instruccion.opcode) != 0)
    {
        log_error(logger, "[DEBUG] Error enviando opcode a scheduler");
        return -1;
    }

    if (enviar_string_a_scheduler(instruccion.arg1) != 0)
    {
        log_error(logger, "[DEBUG] Error enviando arg1 a scheduler");
        return -1;
    }

    if (enviar_string_a_scheduler(instruccion.arg2) != 0)
    {
        log_error(logger, "[DEBUG] Error enviando arg2 a scheduler");
        return -1;
    }

    return 0;
}

void liberar_recursos_cpu(void)
{
    mmu_cpu_limpiar();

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
