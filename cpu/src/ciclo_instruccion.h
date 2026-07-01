#ifndef CICLO_INSTRUCCION_H_
#define CICLO_INSTRUCCION_H_

#include "cpu.h"
#include "memoria_cpu.h"
#include "instrucciones.h"

typedef enum
{
    CICLO_FIN_PROCESO,
    CICLO_SYSCALL,
    CICLO_ERROR,
    CICLO_QUANTUM_EXCEEDED,
    CICLO_INTERRUPTED,
    CICLO_SEG_FAULT
} t_resultado_ciclo;

/*t_resultado_ciclo ejecutar_ciclo_instruccion(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada* instruccion_salida,
    uint32_t quantum
);*/

t_resultado_ciclo ejecutar_ciclo_instruccion(
    uint32_t pid,
    t_registros_cpu* registros,
    t_instruccion_decodificada* instruccion_salida,
    uint32_t quantum,
    int socket_kernel_scheduler
);
#endif
