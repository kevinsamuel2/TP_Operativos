#ifndef REGISTROS_CPU_H_
#define REGISTROS_CPU_H_

#include "cpu.h"

#include <stdbool.h>
#include <stdint.h>

bool registros_existe(const char* nombre_registro);

int registros_obtener_tamanio(const char* nombre_registro);

bool registros_obtener_valor(
    t_registros_cpu* registros,
    const char* nombre_registro,
    uint32_t* valor_out
);

bool registros_setear_valor(
    t_registros_cpu* registros,
    const char* nombre_registro,
    uint32_t valor
);

#endif