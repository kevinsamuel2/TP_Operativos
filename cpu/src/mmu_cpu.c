#include "mmu_cpu.h"
#include <commons/log.h>

uint32_t mmu_calcular_num_segmento(uint32_t direccion_logica, uint32_t tamaño_max_segmento) {
    if (tamaño_max_segmento == 0) {
        return 0;
    }
    return direccion_logica / tamaño_max_segmento;
}

uint32_t mmu_calcular_desplazamiento(uint32_t direccion_logica, uint32_t tamaño_max_segmento) {
    if (tamaño_max_segmento == 0) {
        return 0;
    }
    return direccion_logica % tamaño_max_segmento;
}


bool mmu_validar_seg_fault(uint32_t desplazamiento, uint32_t tamaño_operacion, uint32_t tamaño_segmento) {
    if ((desplazamiento + tamaño_operacion) > tamaño_segmento) {
        return true;
    }
    return false;
}

uint32_t mmu_obtener_direccion_fisica(tabla_segmentos_t *tabla_seg, uint32_t num_segmento, uint32_t desplazamiento) {
    if (tabla_seg == NULL || tabla_seg->segmentos == NULL) {
        return 0;
    }
    if (num_segmento >= tabla_seg->cantidad_segmentos) {
        return 0;
    }
    
    segmento_t segmento = tabla_seg->segmentos[num_segmento];
    if (!segmento.presente) {
        return 0;
    }
    
    return segmento.base + desplazamiento;
}