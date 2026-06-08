#ifndef REGISTROS_CPU_H_
#define REGISTROS_CPU_H_

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t PC;
    uint32_t EAX;
    uint32_t EBX;
    uint32_t ECX;
    uint32_t EDX;
    uint32_t SI;
    uint32_t DI;
    uint8_t AX;
    uint8_t BX;
    uint8_t CX;
    uint8_t DX;
} registros_cpu_t;

extern registros_cpu_t registros_cpu;

bool registros_existe(const char *nombre_registro);
int registros_obtener_tamaño(const char *nombre_registro);
void *registros_obtener_valor(const char *nombre_registro);
bool registros_setear_valor(const char *nombre_registro, uint32_t valor);

#endif