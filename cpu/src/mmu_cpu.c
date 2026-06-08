#include "mmu_cpu.h"

#include <stddef.h>

static bool buscar_segmento_por_id(
    t_tabla_segmentos_cpu* tabla_segmentos,
    uint32_t id_segmento,
    t_segmento_cpu* segmento_out
)
{
    if (tabla_segmentos == NULL ||
        tabla_segmentos->segmentos == NULL ||
        segmento_out == NULL) {
        return false;
    }

    for (uint32_t i = 0; i < tabla_segmentos->cantidad_segmentos; i++) {
        if (tabla_segmentos->segmentos[i].id_segmento == id_segmento) {
            *segmento_out = tabla_segmentos->segmentos[i];
            return true;
        }
    }

    return false;
}

uint32_t mmu_calcular_num_segmento(
    uint32_t direccion_logica,
    uint32_t tamanio_max_segmento
)
{
    if (tamanio_max_segmento == 0) {
        return 0;
    }

    return direccion_logica / tamanio_max_segmento;
}

uint32_t mmu_calcular_desplazamiento(
    uint32_t direccion_logica,
    uint32_t tamanio_max_segmento
)
{
    if (tamanio_max_segmento == 0) {
        return 0;
    }

    return direccion_logica % tamanio_max_segmento;
}

bool mmu_hay_seg_fault(
    uint32_t desplazamiento,
    uint32_t tamanio_acceso,
    uint32_t tamanio_segmento
)
{
    if (desplazamiento > tamanio_segmento) {
        return true;
    }

    if (tamanio_acceso > tamanio_segmento - desplazamiento) {
        return true;
    }

    return false;
}

bool mmu_traducir_direccion(
    t_tabla_segmentos_cpu* tabla_segmentos,
    uint32_t direccion_logica,
    uint32_t tamanio_acceso,
    uint32_t tamanio_max_segmento,
    uint32_t* direccion_fisica_out
)
{
    if (tabla_segmentos == NULL ||
        tabla_segmentos->segmentos == NULL ||
        direccion_fisica_out == NULL ||
        tamanio_max_segmento == 0) {
        return false;
    }

    uint32_t num_segmento = mmu_calcular_num_segmento(
        direccion_logica,
        tamanio_max_segmento
    );

    uint32_t desplazamiento = mmu_calcular_desplazamiento(
        direccion_logica,
        tamanio_max_segmento
    );

    t_segmento_cpu segmento;

    if (!buscar_segmento_por_id(tabla_segmentos, num_segmento, &segmento)) {
        return false;
    }

    if (!segmento.presente) {
        return false;
    }

    if (mmu_hay_seg_fault(desplazamiento, tamanio_acceso, segmento.limite)) {
        return false;
    }

    *direccion_fisica_out = segmento.base + desplazamiento;
    return true;
}