#define _POSIX_C_SOURCE 199309L
#include "ciclo_instruccion.h"
#include <errno.h>
#include <sys/socket.h>
#include <time.h>

static uint64_t tiempo_actual_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((uint64_t)ts.tv_sec * 1000ULL) + ((uint64_t)ts.tv_nsec / 1000000ULL);
}


static int chequear_interrupcion_cpu(int socket_kernel_scheduler) {
    int operacion = 0;

    ssize_t bytes = recv(socket_kernel_scheduler, &operacion, sizeof(int), MSG_DONTWAIT);

    if (bytes < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;
        }

        log_error(logger, "Error consultando interrupción desde Kernel Scheduler");
        return -1;
    }

    if (bytes == 0) {
        log_error(logger, "Kernel Scheduler desconectado al consultar interrupción");
        return -1;
    }

    if (bytes != sizeof(int)) {
        log_error(logger, "Interrupción incompleta recibida desde Kernel Scheduler");
        return -1;
    }

    if (operacion == OP_CPU_INTERRUPT) {
        return 1;
    }

    log_error(logger, "Operación inesperada recibida mientras CPU ejecutaba: %d", operacion);
    return -1;
}

t_resultado_ciclo ejecutar_ciclo_instruccion(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada* instruccion_salida,
    uint32_t quantum,
    int socket_kernel_scheduler
)
{
    if (registros == NULL)
    {
        return CICLO_ERROR;
    }

    uint64_t inicio_quantum_ms = tiempo_actual_ms();

    while (1)
    {
        char* texto_instruccion = NULL;

        log_info(logger, "## PID: %u - FETCH - Program Counter: %u.", pid, registros->pc);

        if (solicitar_instruccion(pid, registros->pc, &texto_instruccion) != 0)
        {
            log_error(logger, "No se pudo obtener la instruccion para PID %u en PC %u", pid, registros->pc);
            return CICLO_ERROR;
        }

        t_instruccion_decodificada instruccion = decodificar_instruccion(texto_instruccion);

        if (instruccion_salida != NULL)
        {
            *instruccion_salida = instruccion;
        }

        if (strlen(instruccion.arg1) > 0 && strlen(instruccion.arg2) > 0)
        {
            log_info(logger, "## PID: %u - Ejecutando: %s - %s %s", pid, instruccion.opcode, instruccion.arg1, instruccion.arg2);
        }
        else if (strlen(instruccion.arg1) > 0)
        {
            log_info(logger, "## PID: %u - Ejecutando: %s - %s", pid, instruccion.opcode, instruccion.arg1);
        }
        else
        {
            log_info(logger, "## PID: %u - Ejecutando: %s", pid, instruccion.opcode);
        }

        bool pc_modificado = false;
        t_resultado_instruccion resultado = ejecutar_instruccion(pid, registros, instruccion, &pc_modificado);

        free(texto_instruccion);

        if (!pc_modificado)
        {
            registros->pc++;
        }

        if (resultado == RES_FIN_PROCESO)
        {
            return CICLO_FIN_PROCESO;
        }

        if (resultado == RES_SYSCALL)
        {
            return CICLO_SYSCALL;
        }

        if (resultado == RES_SEG_FAULT)
        {
            return CICLO_SEG_FAULT;
        }

        if (resultado == RES_ERROR)
        {
            return CICLO_ERROR;
        }

        if (quantum > 0 && tiempo_actual_ms() - inicio_quantum_ms >= quantum)
        {
            log_info(logger, "## Interrupción recibida");
            return CICLO_QUANTUM_EXCEEDED;
        }

        int interrupcion = chequear_interrupcion_cpu(socket_kernel_scheduler);

        if (interrupcion < 0)
        {
            return CICLO_ERROR;
        }

        if (interrupcion == 1)
        {
            log_info(logger, "## Interrupción recibida");
            return CICLO_INTERRUPTED;
        }
            
            
    }
}
