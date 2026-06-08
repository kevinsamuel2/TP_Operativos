#ifndef MMU_CPU_H_
#define MMU_CPU_H_

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t base;
    uint32_t limite;
    bool presente;
} segmento_t;

typedef struct {
    segmento_t *segmentos;
    uint32_t cantidad_segmentos;
} tabla_segmentos_t;

uint32_t mmu_calcular_num_segmento(uint32_t direccion_logica, uint32_t tamaño_max_segmento);
uint32_t mmu_calcular_desplazamiento(uint32_t direccion_logica, uint32_t tamaño_max_segmento);
bool mmu_validar_seg_fault(uint32_t desplazamiento, uint32_t tamaño_operacion, uint32_t tamaño_segmento);
uint32_t mmu_obtener_direccion_fisica(tabla_segmentos_t *tabla_seg, uint32_t num_segmento, uint32_t desplazamiento);

#endif