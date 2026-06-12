#ifndef MMU_CPU_H_
#define MMU_CPU_H_

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t id_segmento;
    uint32_t base;
    uint32_t limite;
    bool presente;
} t_segmento_cpu;

typedef struct {
    t_segmento_cpu* segmentos;
    uint32_t cantidad_segmentos;
} t_tabla_segmentos_cpu;

uint32_t mmu_calcular_num_segmento(
    uint32_t direccion_logica,
    uint32_t tamanio_max_segmento
);

uint32_t mmu_calcular_desplazamiento(
    uint32_t direccion_logica,
    uint32_t tamanio_max_segmento
);

bool mmu_hay_seg_fault(
    uint32_t desplazamiento,
    uint32_t tamanio_acceso,
    uint32_t tamanio_segmento
);

bool mmu_traducir_direccion(
    t_tabla_segmentos_cpu* tabla_segmentos,
    uint32_t direccion_logica,
    uint32_t tamanio_acceso,
    uint32_t tamanio_max_segmento,
    uint32_t* direccion_fisica_out
);

void mmu_cpu_deshabilitar(void);
void mmu_cpu_limpiar(void);

bool mmu_cpu_configurar_tabla(
    uint32_t tamanio_max_segmento,
    t_segmento_cpu* segmentos,
    uint32_t cantidad_segmentos
);

bool mmu_cpu_esta_habilitada(void);

bool mmu_cpu_traducir_direccion_actual(
    uint32_t direccion_logica,
    uint32_t tamanio_acceso,
    uint32_t* direccion_fisica_out
);

#endif
