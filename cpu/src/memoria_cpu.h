#ifndef MEMORIA_CPU_H_
#define MEMORIA_CPU_H_

#include "cpu.h"

int solicitar_instruccion(uint32_t pid, uint32_t pc, char** instruccion_out);
int solicitar_espacio_libre_mock(int* espacio_out);

int solicitar_lectura_memoria_mock(
    uint32_t pid,
    uint32_t direccion_logica,
    uint32_t tamanio,
    void* buffer_out
);

int solicitar_escritura_memoria_mock(
    uint32_t pid,
    uint32_t direccion_logica,
    uint32_t tamanio,
    const void* datos
);

#endif