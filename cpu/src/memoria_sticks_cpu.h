#ifndef MEMORIA_STICKS_CPU_H_
#define MEMORIA_STICKS_CPU_H_

#include <stdint.h>

int memoria_sticks_actualizar(int socket_kernel_memory);
void memoria_sticks_liberar(void);

int solicitar_lectura_memoria(
    uint32_t pid,
    uint32_t direccion_fisica,
    uint32_t tamanio,
    void* buffer_out
);

int solicitar_escritura_memoria(
    uint32_t pid,
    uint32_t direccion_fisica,
    uint32_t tamanio,
    const void* datos
);

#endif
