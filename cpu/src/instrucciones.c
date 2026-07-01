#include "instrucciones.h"
#include "registros_cpu.h"
#include "memoria_sticks_cpu.h"
#include "memoria_cpu.h"
#include "mmu_cpu.h"

#include <ctype.h>

static bool es_syscall(const char* opcode);
static bool obtener_registro(t_registros_cpu* registros, const char* nombre, uint32_t* valor);
static bool setear_registro(t_registros_cpu* registros, const char* nombre, uint32_t valor);
static bool argumento_es_numerico(const char* arg);
static bool resolver_valor_argumento(t_registros_cpu* registros, const char* arg, uint32_t* valor_out);

static t_resultado_instruccion traducir_direccion_mmu(
    uint32_t pid,
    uint32_t direccion_logica,
    uint32_t tamanio_acceso,
    uint32_t* direccion_fisica_out
);

static t_resultado_instruccion ejecutar_mov_in(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion
);

static t_resultado_instruccion ejecutar_mov_out(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion
);

static t_resultado_instruccion ejecutar_copy_mem(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion
);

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

t_resultado_instruccion ejecutar_instruccion(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion,
    bool* pc_modificado
)
{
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
        return ejecutar_mov_in(pid, registros, instruccion);

    case INST_MOV_OUT:
        return ejecutar_mov_out(pid, registros, instruccion);

    case INST_COPY_MEM:
        return ejecutar_copy_mem(pid, registros, instruccion);

    case INST_PENDIENTE_MEMORIA:
        log_error(logger, "La instruccion requiere acceso a memoria: %s", instruccion.opcode);
        return RES_ERROR;

    case INST_DESCONOCIDA:
    default:
        log_error(logger, "Instruccion desconocida: %s", instruccion.opcode);
        return RES_ERROR;
    }
}

static t_resultado_instruccion traducir_direccion_mmu(
    uint32_t pid,
    uint32_t direccion_logica,
    uint32_t tamanio_acceso,
    uint32_t* direccion_fisica_out
)
{
    if (!mmu_cpu_traducir_direccion_actual(
            direccion_logica,
            tamanio_acceso,
            direccion_fisica_out
        ))
    {
        log_error(
            logger,
            "PID: %u - SEG_FAULT - Direccion Logica: %u - Tamanio: %u",
            pid,
            direccion_logica,
            tamanio_acceso
        );

        return RES_SEG_FAULT;
    }

    return RES_CONTINUAR;
}

static t_resultado_instruccion ejecutar_mov_in(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion
)
{
    int tamanio_registro = registros_obtener_tamanio(instruccion.arg1);
    if (tamanio_registro != 1 && tamanio_registro != 4)
    {
        log_error(logger, "Registro invalido en MOV_IN: %s", instruccion.arg1);
        return RES_ERROR;
    }

    uint32_t direccion_logica = registros->si;
    uint32_t direccion_fisica = 0;

    t_resultado_instruccion resultado_mmu = traducir_direccion_mmu(
        pid,
        direccion_logica,
        (uint32_t)tamanio_registro,
        &direccion_fisica
    );

    if (resultado_mmu != RES_CONTINUAR)
    {
        return resultado_mmu;
    }

    if (tamanio_registro == 1)
    {
        uint8_t valor_8 = 0;

        if (solicitar_lectura_memoria(pid, direccion_fisica, 1, &valor_8) != 0)
        {
            log_error(logger, "No se pudo leer memoria en MOV_IN");
            return RES_ERROR;
        }

        if (!setear_registro(registros, instruccion.arg1, valor_8))
        {
            log_error(logger, "No se pudo setear registro en MOV_IN: %s", instruccion.arg1);
            return RES_ERROR;
        }

        log_info(logger, "PID: %u - Acción: LEER - Dirección Física: %u - Valor: %u", pid, direccion_fisica, valor_8);
    }
    else
    {
        uint32_t valor_32 = 0;

        if (solicitar_lectura_memoria(pid, direccion_fisica, 4, &valor_32) != 0)
        {
            log_error(logger, "No se pudo leer memoria en MOV_IN");
            return RES_ERROR;
        }

        if (!setear_registro(registros, instruccion.arg1, valor_32))
        {
            log_error(logger, "No se pudo setear registro en MOV_IN: %s", instruccion.arg1);
            return RES_ERROR;
        }

        log_info(logger, "PID: %u - Acción: LEER - Dirección Física: %u - Valor: %u", pid, direccion_fisica, valor_32);
    }

    return RES_CONTINUAR;
}

static t_resultado_instruccion ejecutar_mov_out(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion
)
{
    int tamanio_registro = registros_obtener_tamanio(instruccion.arg1);
    if (tamanio_registro != 1 && tamanio_registro != 4)
    {
        log_error(logger, "Registro invalido en MOV_OUT: %s", instruccion.arg1);
        return RES_ERROR;
    }

    uint32_t valor_registro = 0;
    if (!obtener_registro(registros, instruccion.arg1, &valor_registro))
    {
        log_error(logger, "No se pudo obtener registro en MOV_OUT: %s", instruccion.arg1);
        return RES_ERROR;
    }

    uint32_t direccion_logica = registros->di;
    uint32_t direccion_fisica = 0;

    t_resultado_instruccion resultado_mmu = traducir_direccion_mmu(
        pid,
        direccion_logica,
        (uint32_t)tamanio_registro,
        &direccion_fisica
    );

    if (resultado_mmu != RES_CONTINUAR)
    {
        return resultado_mmu;
    }

    if (tamanio_registro == 1)
    {
        uint8_t valor_8 = (uint8_t)valor_registro;

        if (solicitar_escritura_memoria(pid, direccion_fisica, 1, &valor_8) != 0)
        {
            log_error(logger, "No se pudo escribir memoria en MOV_OUT");
            return RES_ERROR;
        }

        log_info(logger, "PID: %u - Acción: ESCRIBIR - Dirección Física: %u - Valor: %u", pid, direccion_fisica, valor_8);
    }
    else
    {
        uint32_t valor_32 = valor_registro;

        if (solicitar_escritura_memoria(pid, direccion_fisica, 4, &valor_32) != 0)
        {
            log_error(logger, "No se pudo escribir memoria en MOV_OUT");
            return RES_ERROR;
        }

        log_info(logger, "PID: %u - Acción: ESCRIBIR - Dirección Física: %u - Valor: %u", pid, direccion_fisica, valor_32);
    }

    return RES_CONTINUAR;
}

static t_resultado_instruccion ejecutar_copy_mem(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion
)
{
    uint32_t tamanio = 0;

    if (!obtener_registro(registros, instruccion.arg1, &tamanio))
    {
        log_error(logger, "Registro invalido en COPY_MEM: %s", instruccion.arg1);
        return RES_ERROR;
    }

    if (tamanio == 0)
    {
        return RES_CONTINUAR;
    }

    uint32_t direccion_fisica_origen = 0;
    uint32_t direccion_fisica_destino = 0;

    t_resultado_instruccion resultado_mmu_origen = traducir_direccion_mmu(
        pid,
        registros->si,
        tamanio,
        &direccion_fisica_origen
    );

    if (resultado_mmu_origen != RES_CONTINUAR)
    {
        return resultado_mmu_origen;
    }

    t_resultado_instruccion resultado_mmu_destino = traducir_direccion_mmu(
        pid,
        registros->di,
        tamanio,
        &direccion_fisica_destino
    );

    if (resultado_mmu_destino != RES_CONTINUAR)
    {
        return resultado_mmu_destino;
    }

    uint8_t* buffer = malloc(tamanio);
    if (buffer == NULL)
    {
        log_error(logger, "No se pudo reservar memoria para COPY_MEM");
        return RES_ERROR;
    }

    if (solicitar_lectura_memoria(pid, direccion_fisica_origen, tamanio, buffer) != 0)
    {
        free(buffer);
        log_error(logger, "No se pudo leer memoria en COPY_MEM");
        return RES_ERROR;
    }

    if (solicitar_escritura_memoria(pid, direccion_fisica_destino, tamanio, buffer) != 0)
    {
        free(buffer);
        log_error(logger, "No se pudo escribir memoria en COPY_MEM");
        return RES_ERROR;
    }

    log_info(logger, "PID: %u - Acción: LEER - Dirección Física: %u - Valor: %u", pid, direccion_fisica_origen, buffer[0]);
    log_info(logger, "PID: %u - Acción: ESCRIBIR - Dirección Física: %u - Valor: %u", pid, direccion_fisica_destino, buffer[0]);

    free(buffer);
    return RES_CONTINUAR;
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

static bool argumento_es_numerico(const char* arg)
{
    if (arg == NULL || arg[0] == '\0') {
        return false;
    }

    for (size_t i = 0; arg[i] != '\0'; i++) {
        if (!isdigit((unsigned char)arg[i])) {
            return false;
        }
    }

    return true;
}

static bool resolver_valor_argumento(t_registros_cpu* registros, const char* arg, uint32_t* valor_out)
{
    if (valor_out == NULL || arg == NULL || arg[0] == '\0') {
        return false;
    }

    if (argumento_es_numerico(arg)) {
        *valor_out = (uint32_t)strtoul(arg, NULL, 10);
        return true;
    }

    return obtener_registro(registros, arg, valor_out);
}

t_resultado_instruccion preparar_syscall_para_scheduler(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada* instruccion
)
{
    if (registros == NULL || instruccion == NULL) {
        return RES_ERROR;
    }

    if (strcmp(instruccion->opcode, "STDIN") != 0 &&
        strcmp(instruccion->opcode, "STDOUT") != 0) {
        return RES_CONTINUAR;
    }

    uint32_t direccion_logica = 0;
    uint32_t tamanio = 0;
    uint32_t direccion_fisica = 0;

    if (!resolver_valor_argumento(registros, instruccion->arg1, &direccion_logica) ||
        !resolver_valor_argumento(registros, instruccion->arg2, &tamanio)) {
        log_error(logger, "Argumentos invalidos en %s: %s %s",
                  instruccion->opcode, instruccion->arg1, instruccion->arg2);
        return RES_ERROR;
    }

    if (tamanio == 0) {
        log_error(logger, "Tamanio invalido en %s para PID %u", instruccion->opcode, pid);
        return RES_ERROR;
    }

    t_resultado_instruccion resultado_mmu = traducir_direccion_mmu(
        pid,
        direccion_logica,
        tamanio,
        &direccion_fisica
    );

    if (resultado_mmu != RES_CONTINUAR) {
        return resultado_mmu;
    }

    snprintf(instruccion->arg1, sizeof(instruccion->arg1), "%u", direccion_fisica);
    snprintf(instruccion->arg2, sizeof(instruccion->arg2), "%u", tamanio);

    return RES_CONTINUAR;
}
