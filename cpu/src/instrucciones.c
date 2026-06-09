#include "instrucciones.h"
#include "registros_cpu.h"

static bool es_syscall(const char* opcode);
static bool obtener_registro(t_registros_cpu* registros, const char* nombre, uint32_t* valor);
static bool setear_registro(t_registros_cpu* registros, const char* nombre, uint32_t valor);

void inicializar_registros(t_registros_cpu* registros)
{
    if (registros == NULL)
    {
        return;
    }

    registros->pc = 0;
    registros->ax = 0;
    registros->bx = 0;
    registros->cx = 0;
    registros->dx = 0;
    registros->eax = 0;
    registros->ebx = 0;
    registros->ecx = 0;
    registros->edx = 0;
    registros->si = 0;
    registros->di = 0;
}

t_instruccion_decodificada decodificar_instruccion(const char* texto)
{
    t_instruccion_decodificada instruccion;
    memset(&instruccion, 0, sizeof(t_instruccion_decodificada));

    if (texto == NULL)
    {
        instruccion.tipo = INST_DESCONOCIDA;
        return instruccion;
    }

    char buffer[256];
    strncpy(buffer, texto, sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = '\0';

    char* token = strtok(buffer, " ");
    if (token == NULL)
    {
        instruccion.tipo = INST_DESCONOCIDA;
        return instruccion;
    }

    strncpy(instruccion.opcode, token, sizeof(instruccion.opcode) - 1);

    token = strtok(NULL, " ");
    if (token != NULL)
    {
        strncpy(instruccion.arg1, token, sizeof(instruccion.arg1) - 1);
    }

    token = strtok(NULL, " ");
    if (token != NULL)
    {
        strncpy(instruccion.arg2, token, sizeof(instruccion.arg2) - 1);
    }

    if (strcmp(instruccion.opcode, "NOOP") == 0)
        instruccion.tipo = INST_NOOP;
    else if (strcmp(instruccion.opcode, "SET") == 0)
        instruccion.tipo = INST_SET;
    else if (strcmp(instruccion.opcode, "SUM") == 0)
        instruccion.tipo = INST_SUM;
    else if (strcmp(instruccion.opcode, "SUB") == 0)
        instruccion.tipo = INST_SUB;
    else if (strcmp(instruccion.opcode, "JNZ") == 0)
        instruccion.tipo = INST_JNZ;
    else if (strcmp(instruccion.opcode, "EXIT") == 0)
        instruccion.tipo = INST_EXIT;
    else if (strcmp(instruccion.opcode, "MOV_IN") == 0)
    instruccion.tipo = INST_MOV_IN;
    else if (strcmp(instruccion.opcode, "MOV_OUT") == 0)
    instruccion.tipo = INST_MOV_OUT;
    else if (strcmp(instruccion.opcode, "COPY_MEM") == 0)
    instruccion.tipo = INST_COPY_MEM;
    else if (es_syscall(instruccion.opcode))
        instruccion.tipo = INST_SYSCALL;
    else
        instruccion.tipo = INST_DESCONOCIDA;

    return instruccion;
}

t_resultado_instruccion ejecutar_instruccion(uint32_t pid, t_registros_cpu* registros, t_instruccion_decodificada instruccion, bool* pc_modificado)
{
    (void)pid;
    if (registros == NULL || pc_modificado == NULL)
    {
        return RES_ERROR;
    }

    *pc_modificado = false;

    switch (instruccion.tipo)
    {
    case INST_NOOP:
        return RES_CONTINUAR;

    case INST_SET:
{
    uint32_t valor = (uint32_t)strtoul(instruccion.arg2, NULL, 10);

    if (!setear_registro(registros, instruccion.arg1, valor))
    {
        log_error(logger, "Registro invalido en SET: %s", instruccion.arg1);
        return RES_ERROR;
    }

    if (strcmp(instruccion.arg1, "PC") == 0)
    {
        *pc_modificado = true;
    }

    return RES_CONTINUAR;
}

    case INST_SUM:
    {
        uint32_t valor_destino = 0;
        uint32_t valor_origen = 0;

        if (!obtener_registro(registros, instruccion.arg1, &valor_destino) ||
            !obtener_registro(registros, instruccion.arg2, &valor_origen))
        {
            log_error(logger, "Registro invalido en SUM");
            return RES_ERROR;
        }

        if (!setear_registro(registros, instruccion.arg1, valor_destino + valor_origen))
        {
            log_error(logger, "No se pudo actualizar registro en SUM");
            return RES_ERROR;
        }

        return RES_CONTINUAR;
    }

    case INST_SUB:
    {
        uint32_t valor_destino = 0;
        uint32_t valor_origen = 0;

        if (!obtener_registro(registros, instruccion.arg1, &valor_destino) ||
            !obtener_registro(registros, instruccion.arg2, &valor_origen))
        {
            log_error(logger, "Registro invalido en SUB");
            return RES_ERROR;
        }

        if (!setear_registro(registros, instruccion.arg1, valor_destino - valor_origen))
        {
            log_error(logger, "No se pudo actualizar registro en SUB");
            return RES_ERROR;
        }

        return RES_CONTINUAR;
    }

    case INST_JNZ:
    {
        uint32_t valor_registro = 0;
        if (!obtener_registro(registros, instruccion.arg1, &valor_registro))
        {
            log_error(logger, "Registro invalido en JNZ");
            return RES_ERROR;
        }

        if (valor_registro != 0)
        {
            registros->pc = (uint32_t)strtoul(instruccion.arg2, NULL, 10);
            *pc_modificado = true;
        }

        return RES_CONTINUAR;
    }

    case INST_EXIT:
        return RES_FIN_PROCESO;

    case INST_SYSCALL:
        return RES_SYSCALL;

    case INST_MOV_IN:
    case INST_MOV_OUT:
    case INST_COPY_MEM:
    case INST_PENDIENTE_MEMORIA:
    log_error(logger, "La instruccion requiere acceso a memoria: %s", instruccion.opcode);
    return RES_ERROR;

    case INST_DESCONOCIDA:
    default:
        log_error(logger, "Instruccion desconocida: %s", instruccion.opcode);
        return RES_ERROR;
    }
}

static bool es_syscall(const char* opcode)
{
    return strcmp(opcode, "MUTEX_CREATE") == 0 ||
           strcmp(opcode, "MUTEX_LOCK") == 0 ||
           strcmp(opcode, "MUTEX_UNLOCK") == 0 ||
           strcmp(opcode, "MEM_ALLOC") == 0 ||
           strcmp(opcode, "MEM_FREE") == 0 ||
           strcmp(opcode, "SLEEP") == 0 ||
           strcmp(opcode, "STDOUT") == 0 ||
           strcmp(opcode, "STDIN") == 0 ||
           strcmp(opcode, "INIT_PROC") == 0;
}

static bool obtener_registro(t_registros_cpu* registros, const char* nombre, uint32_t* valor)
{
    return registros_obtener_valor(registros, nombre, valor);
}

static bool setear_registro(t_registros_cpu* registros, const char* nombre, uint32_t valor)
{
    return registros_setear_valor(registros, nombre, valor);
}