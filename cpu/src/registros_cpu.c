#include "registros_cpu.h"
#include <string.h>
#include <commons/log.h>

registros_cpu_t registros_cpu = {
    .PC = 0,
    .EAX = 0,
    .EBX = 0,
    .ECX = 0,
    .EDX = 0,
    .SI = 0,
    .DI = 0,
    .AX = 0,
    .BX = 0,
    .CX = 0,
    .DX = 0
};

bool registros_existe(const char *nombre_registro) {
    if (nombre_registro == NULL) {
        return false;
    }
    
    return (strcmp(nombre_registro, "PC") == 0 ||
            strcmp(nombre_registro, "EAX") == 0 ||
            strcmp(nombre_registro, "EBX") == 0 ||
            strcmp(nombre_registro, "ECX") == 0 ||
            strcmp(nombre_registro, "EDX") == 0 ||
            strcmp(nombre_registro, "SI") == 0 ||
            strcmp(nombre_registro, "DI") == 0 ||
            strcmp(nombre_registro, "AX") == 0 ||
            strcmp(nombre_registro, "BX") == 0 ||
            strcmp(nombre_registro, "CX") == 0 ||
            strcmp(nombre_registro, "DX") == 0);
}

int registros_obtener_tamaño(const char *nombre_registro) {
    if (!registros_existe(nombre_registro)) {
        return -1;
    }
    
    if (strcmp(nombre_registro, "PC") == 0 ||
        strcmp(nombre_registro, "EAX") == 0 ||
        strcmp(nombre_registro, "EBX") == 0 ||
        strcmp(nombre_registro, "ECX") == 0 ||
        strcmp(nombre_registro, "EDX") == 0 ||
        strcmp(nombre_registro, "SI") == 0 ||
        strcmp(nombre_registro, "DI") == 0) {
        return sizeof(uint32_t);
    }
    
    if (strcmp(nombre_registro, "AX") == 0 ||
        strcmp(nombre_registro, "BX") == 0 ||
        strcmp(nombre_registro, "CX") == 0 ||
        strcmp(nombre_registro, "DX") == 0) {
        return sizeof(uint8_t);
    }
    
    return -1;
}

void *registros_obtener_valor(const char *nombre_registro) {
    if (!registros_existe(nombre_registro)) {
        return NULL;
    }
    
    if (strcmp(nombre_registro, "PC") == 0) return &registros_cpu.PC;
    if (strcmp(nombre_registro, "EAX") == 0) return &registros_cpu.EAX;
    if (strcmp(nombre_registro, "EBX") == 0) return &registros_cpu.EBX;
    if (strcmp(nombre_registro, "ECX") == 0) return &registros_cpu.ECX;
    if (strcmp(nombre_registro, "EDX") == 0) return &registros_cpu.EDX;
    if (strcmp(nombre_registro, "SI") == 0) return &registros_cpu.SI;
    if (strcmp(nombre_registro, "DI") == 0) return &registros_cpu.DI;
    if (strcmp(nombre_registro, "AX") == 0) return &registros_cpu.AX;
    if (strcmp(nombre_registro, "BX") == 0) return &registros_cpu.BX;
    if (strcmp(nombre_registro, "CX") == 0) return &registros_cpu.CX;
    if (strcmp(nombre_registro, "DX") == 0) return &registros_cpu.DX;
    
    return NULL;
}

bool registros_setear_valor(const char *nombre_registro, uint32_t valor) {
    if (!registros_existe(nombre_registro)) {
        return false;
    }
    if (strcmp(nombre_registro, "PC") == 0) {
        registros_cpu.PC = valor;
    } else if (strcmp(nombre_registro, "EAX") == 0) {
        registros_cpu.EAX = valor;
    } else if (strcmp(nombre_registro, "EBX") == 0) {
        registros_cpu.EBX = valor;
    } else if (strcmp(nombre_registro, "ECX") == 0) {
        registros_cpu.ECX = valor;
    } else if (strcmp(nombre_registro, "EDX") == 0) {
        registros_cpu.EDX = valor;
    } else if (strcmp(nombre_registro, "SI") == 0) {
        registros_cpu.SI = valor;
    } else if (strcmp(nombre_registro, "DI") == 0) {
        registros_cpu.DI = valor;
    } else if (strcmp(nombre_registro, "AX") == 0) {
        registros_cpu.AX = (uint8_t)(valor & 0xFF);
    } else if (strcmp(nombre_registro, "BX") == 0) {
        registros_cpu.BX = (uint8_t)(valor & 0xFF);
    } else if (strcmp(nombre_registro, "CX") == 0) {
        registros_cpu.CX = (uint8_t)(valor & 0xFF);
    } else if (strcmp(nombre_registro, "DX") == 0) {
        registros_cpu.DX = (uint8_t)(valor & 0xFF);
    } else {
        return false;
    }
    
    return true;
}