#include "registros_cpu.h"

#include <string.h>

bool registros_existe(const char* nombre_registro)
{
    if (nombre_registro == NULL) {
        return false;
    }

    return strcmp(nombre_registro, "PC") == 0 ||
           strcmp(nombre_registro, "AX") == 0 ||
           strcmp(nombre_registro, "BX") == 0 ||
           strcmp(nombre_registro, "CX") == 0 ||
           strcmp(nombre_registro, "DX") == 0 ||
           strcmp(nombre_registro, "EAX") == 0 ||
           strcmp(nombre_registro, "EBX") == 0 ||
           strcmp(nombre_registro, "ECX") == 0 ||
           strcmp(nombre_registro, "EDX") == 0 ||
           strcmp(nombre_registro, "SI") == 0 ||
           strcmp(nombre_registro, "DI") == 0;
}

int registros_obtener_tamanio(const char* nombre_registro)
{
    if (nombre_registro == NULL) {
        return -1;
    }

    if (strcmp(nombre_registro, "AX") == 0 ||
        strcmp(nombre_registro, "BX") == 0 ||
        strcmp(nombre_registro, "CX") == 0 ||
        strcmp(nombre_registro, "DX") == 0) {
        return 1;
    }

    if (strcmp(nombre_registro, "PC") == 0 ||
        strcmp(nombre_registro, "EAX") == 0 ||
        strcmp(nombre_registro, "EBX") == 0 ||
        strcmp(nombre_registro, "ECX") == 0 ||
        strcmp(nombre_registro, "EDX") == 0 ||
        strcmp(nombre_registro, "SI") == 0 ||
        strcmp(nombre_registro, "DI") == 0) {
        return 4;
    }

    return -1;
}

bool registros_obtener_valor(
    t_registros_cpu* registros,
    const char* nombre_registro,
    uint32_t* valor_out
)
{
    if (registros == NULL || nombre_registro == NULL || valor_out == NULL) {
        return false;
    }

    if (strcmp(nombre_registro, "PC") == 0) {
        *valor_out = registros->pc;
        return true;
    }

    if (strcmp(nombre_registro, "AX") == 0) {
        *valor_out = registros->ax;
        return true;
    }

    if (strcmp(nombre_registro, "BX") == 0) {
        *valor_out = registros->bx;
        return true;
    }

    if (strcmp(nombre_registro, "CX") == 0) {
        *valor_out = registros->cx;
        return true;
    }

    if (strcmp(nombre_registro, "DX") == 0) {
        *valor_out = registros->dx;
        return true;
    }

    if (strcmp(nombre_registro, "EAX") == 0) {
        *valor_out = registros->eax;
        return true;
    }

    if (strcmp(nombre_registro, "EBX") == 0) {
        *valor_out = registros->ebx;
        return true;
    }

    if (strcmp(nombre_registro, "ECX") == 0) {
        *valor_out = registros->ecx;
        return true;
    }

    if (strcmp(nombre_registro, "EDX") == 0) {
        *valor_out = registros->edx;
        return true;
    }

    if (strcmp(nombre_registro, "SI") == 0) {
        *valor_out = registros->si;
        return true;
    }

    if (strcmp(nombre_registro, "DI") == 0) {
        *valor_out = registros->di;
        return true;
    }

    return false;
}

bool registros_setear_valor(
    t_registros_cpu* registros,
    const char* nombre_registro,
    uint32_t valor
)
{
    if (registros == NULL || nombre_registro == NULL) {
        return false;
    }

    if (strcmp(nombre_registro, "PC") == 0) {
        registros->pc = valor;
        return true;
    }

    if (strcmp(nombre_registro, "AX") == 0) {
        registros->ax = (uint8_t)valor;
        return true;
    }

    if (strcmp(nombre_registro, "BX") == 0) {
        registros->bx = (uint8_t)valor;
        return true;
    }

    if (strcmp(nombre_registro, "CX") == 0) {
        registros->cx = (uint8_t)valor;
        return true;
    }

    if (strcmp(nombre_registro, "DX") == 0) {
        registros->dx = (uint8_t)valor;
        return true;
    }

    if (strcmp(nombre_registro, "EAX") == 0) {
        registros->eax = valor;
        return true;
    }

    if (strcmp(nombre_registro, "EBX") == 0) {
        registros->ebx = valor;
        return true;
    }

    if (strcmp(nombre_registro, "ECX") == 0) {
        registros->ecx = valor;
        return true;
    }

    if (strcmp(nombre_registro, "EDX") == 0) {
        registros->edx = valor;
        return true;
    }

    if (strcmp(nombre_registro, "SI") == 0) {
        registros->si = valor;
        return true;
    }

    if (strcmp(nombre_registro, "DI") == 0) {
        registros->di = valor;
        return true;
    }

    return false;
}