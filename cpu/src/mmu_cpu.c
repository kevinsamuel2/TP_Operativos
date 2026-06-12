#include "mmu_cpu.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static t_segmento_cpu* segmentos_actuales = NULL;
static uint32_t cantidad_segmentos_actuales = 0;
static uint32_t tamanio_max_segmento_actual = 0;
static bool mmu_habilitada = false;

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

void mmu_cpu_deshabilitar(void)
{
    if (segmentos_actuales != NULL) {
        free(segmentos_actuales);
        segmentos_actuales = NULL;
    }

    cantidad_segmentos_actuales = 0;
    tamanio_max_segmento_actual = 0;
    mmu_habilitada = false;
}

void mmu_cpu_limpiar(void)
{
    mmu_cpu_deshabilitar();
}

bool mmu_cpu_configurar_tabla(
    uint32_t tamanio_max_segmento,
    t_segmento_cpu* segmentos,
    uint32_t cantidad_segmentos
)
{
    if (tamanio_max_segmento == 0) {
        return false;
    }

    t_segmento_cpu* copia_segmentos = NULL;

    if (cantidad_segmentos > 0) {
        if (segmentos == NULL) {
            return false;
        }

        copia_segmentos = malloc(sizeof(t_segmento_cpu) * cantidad_segmentos);
        if (copia_segmentos == NULL) {
            return false;
        }

        memcpy(copia_segmentos, segmentos, sizeof(t_segmento_cpu) * cantidad_segmentos);
    }

    mmu_cpu_deshabilitar();

    segmentos_actuales = copia_segmentos;
    cantidad_segmentos_actuales = cantidad_segmentos;
    tamanio_max_segmento_actual = tamanio_max_segmento;
    mmu_habilitada = true;

    return true;
}

bool mmu_cpu_esta_habilitada(void)
{
    return mmu_habilitada;
}

bool mmu_cpu_traducir_direccion_actual(
    uint32_t direccion_logica,
    uint32_t tamanio_acceso,
    uint32_t* direccion_fisica_out
)
{
    if (direccion_fisica_out == NULL) {
        return false;
    }

    if (!mmu_habilitada) {
        *direccion_fisica_out = direccion_logica;
        return true;
    }

    t_tabla_segmentos_cpu tabla_segmentos;
    tabla_segmentos.segmentos = segmentos_actuales;
    tabla_segmentos.cantidad_segmentos = cantidad_segmentos_actuales;

    return mmu_traducir_direccion(
        &tabla_segmentos,
        direccion_logica,
        tamanio_acceso,
        tamanio_max_segmento_actual,
        direccion_fisica_out
    );
}
