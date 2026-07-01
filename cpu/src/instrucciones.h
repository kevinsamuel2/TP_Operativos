#ifndef INSTRUCCIONES_H_
#define INSTRUCCIONES_H_

#include "cpu.h"

typedef enum
{
    INST_NOOP,
    INST_SET,
    INST_SUM,
    INST_SUB,
    INST_JNZ,
    INST_EXIT,
    INST_SYSCALL,
    INST_MOV_IN,
    INST_MOV_OUT,
    INST_COPY_MEM,
    INST_PENDIENTE_MEMORIA,
    INST_DESCONOCIDA
} t_tipo_instruccion;

typedef enum
{
    RES_CONTINUAR,
    RES_FIN_PROCESO,
    RES_SYSCALL,
    RES_ERROR,
    RES_SEG_FAULT
} t_resultado_instruccion;

typedef struct
{
    t_tipo_instruccion tipo;
    char opcode[32];
    char arg1[64];
    char arg2[64];
} t_instruccion_decodificada;

void inicializar_registros(t_registros_cpu* registros);
t_instruccion_decodificada decodificar_instruccion(const char* texto);

t_resultado_instruccion ejecutar_instruccion(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada instruccion,
    bool* pc_modificado
);

t_resultado_instruccion preparar_syscall_para_scheduler(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada* instruccion
);

#endif
