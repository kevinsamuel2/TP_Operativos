#include "cpu.h"
#include "instrucciones.h"
#include "ciclo_instruccion.h"
#include "mmu_cpu.h"
#include "memoria_sticks_cpu.h"

// Variables globales
t_log* logger;
t_config_cpu* config_cpu;
int socket_kernel_scheduler = -1;
int socket_kernel_memory = -1;

static int recibir_uint32(int socket, uint32_t* valor);
static void abortar_sistema_cpu(const char* mensaje);
static int recibir_contexto_de_memoria(uint32_t pid, t_registros_cpu* registros);
static int actualizar_contexto_en_memoria(uint32_t pid, t_registros_cpu* registros);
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

    int id_cpu_num = atoi(config_cpu->id_cpu);
    resultado = send(socket_kernel_memory, &id_cpu_num, sizeof(int), 0);
    if (resultado <= 0)
    {
        log_error(logger, "Error enviando ID de CPU a Kernel Memory");
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
        return -1;
    }

    log_info(logger, "CPU identificada ante Kernel Memory: %d", id_cpu_num);
    return 0;
}

static int recibir_contexto_de_memoria(uint32_t pid, t_registros_cpu* registros)
{
    if (registros == NULL) {
        return -1;
    }

    int operacion = OP_GET_CONTEXT;
    int pid_int = (int)pid;

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &pid_int, sizeof(int), 0) <= 0) return -1;

    int resultado = MEM_RESULT_ERROR;

    if (recv(socket_kernel_memory, &resultado, sizeof(int), MSG_WAITALL) <= 0) return -1;

    if (resultado != MEM_RESULT_OK) {
        return -1;
    }

    if (recv(socket_kernel_memory, &registros->pc, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->ax, sizeof(uint8_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->bx, sizeof(uint8_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->cx, sizeof(uint8_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->dx, sizeof(uint8_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->eax, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->ebx, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->ecx, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->edx, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->si, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &registros->di, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;

    uint32_t tamanio_max_segmento = 0;
    uint32_t cantidad_segmentos = 0;

    if (recv(socket_kernel_memory, &tamanio_max_segmento, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;
    if (recv(socket_kernel_memory, &cantidad_segmentos, sizeof(uint32_t), MSG_WAITALL) <= 0) return -1;

    t_segmento_cpu* segmentos = NULL;

    if (cantidad_segmentos > 0) {
        segmentos = malloc(sizeof(t_segmento_cpu) * cantidad_segmentos);
        if (segmentos == NULL) {
            return -1;
        }
    }

    for (uint32_t i = 0; i < cantidad_segmentos; i++) {
        if (recv(socket_kernel_memory, &segmentos[i].id_segmento, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            free(segmentos);
            return -1;
        }

        if (recv(socket_kernel_memory, &segmentos[i].base, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            free(segmentos);
            return -1;
        }

        if (recv(socket_kernel_memory, &segmentos[i].limite, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            free(segmentos);
            return -1;
        }

        segmentos[i].presente = true;
    }

    bool mmu_ok = mmu_cpu_configurar_tabla(tamanio_max_segmento, segmentos, cantidad_segmentos);

    free(segmentos);

    return mmu_ok ? 0 : -1;
}

static int actualizar_contexto_en_memoria(uint32_t pid, t_registros_cpu* registros)
{
    if (registros == NULL) {
        return -1;
    }

    int operacion = OP_UPDATE_CONTEXT;
    int pid_int = (int)pid;

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &pid_int, sizeof(int), 0) <= 0) return -1;

    if (send(socket_kernel_memory, &registros->pc, sizeof(uint32_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->ax, sizeof(uint8_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->bx, sizeof(uint8_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->cx, sizeof(uint8_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->dx, sizeof(uint8_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->eax, sizeof(uint32_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->ebx, sizeof(uint32_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->ecx, sizeof(uint32_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->edx, sizeof(uint32_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->si, sizeof(uint32_t), 0) <= 0) return -1;
    if (send(socket_kernel_memory, &registros->di, sizeof(uint32_t), 0) <= 0) return -1;

    int resultado = MEM_RESULT_ERROR;

    if (recv(socket_kernel_memory, &resultado, sizeof(int), MSG_WAITALL) <= 0) {
        return -1;
    }

    return resultado == MEM_RESULT_OK ? 0 : -1;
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
            abortar_sistema_cpu("Se perdió la conexión con el módulo. Abortando sistema...");
        }

        if (operacion == OP_CPU_INTERRUPT) {
            log_info(logger, "Interrupción descartada: CPU no estaba ejecutando un proceso");
            continue;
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

        if (memoria_sticks_actualizar(socket_kernel_memory) != 0)
        {
            log_error(logger, "Error actualizando Memory Sticks desde Kernel Memory - PID: %u", pid);
            enviar_resultado_a_scheduler(OP_CPU_ERROR, pid, pc);
            continue;
        }

        if (recibir_contexto_de_memoria(pid, registros) != 0)
        {
        log_error(logger, "Error recibiendo contexto desde Kernel Memory - PID: %u", pid);
        enviar_resultado_a_scheduler(OP_CPU_ERROR, pid, pc);
        continue;
        }

        registros->pc = pc;

        log_info(logger, "Proceso recibido - PID: %u - PC: %u", pid, registros->pc);

        t_instruccion_decodificada instruccion;
        memset(&instruccion, 0, sizeof(t_instruccion_decodificada));

        //t_resultado_ciclo resultado = ejecutar_ciclo_instruccion(pid, registros, &instruccion, quantum);
        t_resultado_ciclo resultado = ejecutar_ciclo_instruccion(
            pid,
            registros,
            &instruccion,
            quantum,
            socket_kernel_scheduler
        );

        if (actualizar_contexto_en_memoria(pid, registros) != 0)
        {       
        log_error(logger, "Error actualizando contexto en Kernel Memory - PID: %u", pid);
        }

        if (resultado == CICLO_FIN_PROCESO)
        {
            enviar_resultado_a_scheduler(OP_CPU_FINISHED, pid, registros->pc);
        }
        else if (resultado == CICLO_SYSCALL)
        {
            t_resultado_instruccion preparacion = preparar_syscall_para_scheduler(
                pid, registros, &instruccion);

            if (preparacion == RES_SEG_FAULT)
            {
                log_error(logger, "SEG_FAULT al preparar syscall %s - PID: %u",
                          instruccion.opcode, pid);
                enviar_resultado_a_scheduler(OP_CPU_ERROR, pid, registros->pc);
            }
            else if (preparacion != RES_CONTINUAR)
            {
                log_error(logger, "Error al preparar syscall %s - PID: %u",
                          instruccion.opcode, pid);
                enviar_resultado_a_scheduler(OP_CPU_ERROR, pid, registros->pc);
            }
            else
            {
                enviar_syscall_a_scheduler(pid, registros->pc, instruccion);
            }
        }
        else if (resultado == CICLO_QUANTUM_EXCEEDED)
        {
            enviar_resultado_a_scheduler(OP_CPU_QUANTUM_EXCEEDED, pid, registros->pc);
        }
        else if (resultado == CICLO_INTERRUPTED)
        {
            enviar_resultado_a_scheduler(OP_CPU_INTERRUPTED, pid, registros->pc);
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

static void abortar_sistema_cpu(const char* mensaje)
{
    if (logger != NULL) {
        log_error(logger, "%s", mensaje);
    } else {
        fprintf(stderr, "[CPU] %s\n", mensaje);
    }
    liberar_recursos_cpu();
    exit(EXIT_FAILURE);
}

static int recibir_uint32(int socket, uint32_t* valor)
{
    if (valor == NULL)
    {
        abortar_sistema_cpu("Recibir uint32 falló: puntero nulo");
        return -1;
    }

    ssize_t recibidos = recv(socket, valor, sizeof(uint32_t), MSG_WAITALL);
    if (recibidos != sizeof(uint32_t))
    {
        abortar_sistema_cpu("Se perdió la conexión con el módulo. Abortando sistema...");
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
    memoria_sticks_liberar();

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
