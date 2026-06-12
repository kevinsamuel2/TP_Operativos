#include "ciclo_instruccion.h"

t_resultado_ciclo ejecutar_ciclo_instruccion(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada* instruccion_salida,
    uint32_t quantum
)
{
    if (registros == NULL)
    {
        return CICLO_ERROR;
    }

    uint32_t instrucciones_ejecutadas = 0;

    while (1)
    {
        char* texto_instruccion = NULL;

        log_info(logger, "## PID: %u - FETCH - Program Counter: %u", pid, registros->pc);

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

        instrucciones_ejecutadas++;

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

        if (quantum > 0 && instrucciones_ejecutadas >= quantum)
        {
            log_info(logger, "## Interrupción recibida");
            return CICLO_QUANTUM_EXCEEDED;
        }
    }
}
