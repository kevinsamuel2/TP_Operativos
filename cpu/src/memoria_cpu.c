#include "memoria_cpu.h"

int solicitar_instruccion(uint32_t pid, uint32_t pc, char** instruccion_out)
{
    if (socket_kernel_memory < 0 || instruccion_out == NULL)
    {
        return -1;
    }

    int operacion = OP_GET_INSTRUCTION;

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &pid, sizeof(uint32_t), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &pc, sizeof(uint32_t), 0) <= 0)
    {
        return -1;
    }

    int longitud = 0;
    if (recv(socket_kernel_memory, &longitud, sizeof(int), MSG_WAITALL) <= 0)
    {
        return -1;
    }

    if (longitud < 0)
    {
        return -1;
    }

    char* buffer = malloc(longitud + 1);
    if (buffer == NULL)
    {
        return -1;
    }

    if (recv(socket_kernel_memory, buffer, longitud, MSG_WAITALL) <= 0)
    {
        free(buffer);
        return -1;
    }

    buffer[longitud] = '\0';
    *instruccion_out = buffer;

    return 0;
}

int solicitar_espacio_libre_mock(int* espacio_out)
{
    if (socket_kernel_memory < 0 || espacio_out == NULL)
    {
        return -1;
    }

    int operacion = OP_GET_FREE_SPACE;

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (recv(socket_kernel_memory, espacio_out, sizeof(int), MSG_WAITALL) <= 0)
    {
        return -1;
    }

    return 0;
}

int solicitar_lectura_memoria_mock(
    uint32_t pid,
    uint32_t direccion_logica,
    uint32_t tamanio,
    void* buffer_out
)
{
    if (socket_kernel_memory < 0 || buffer_out == NULL)
    {
        return -1;
    }

    int operacion = OP_READ_MEMORY_MOCK;
    int pid_int = (int)pid;
    int direccion_logica_int = (int)direccion_logica;
    int tamanio_int = (int)tamanio;

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &pid_int, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &direccion_logica_int, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &tamanio_int, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    int respuesta = 0;

    if (recv(socket_kernel_memory, &respuesta, sizeof(int), MSG_WAITALL) <= 0)
    {
        return -1;
    }

    if (respuesta != 1)
    {
        return -1;
    }

    if (recv(socket_kernel_memory, buffer_out, tamanio, MSG_WAITALL) <= 0)
    {
        return -1;
    }

    return 0;
}

int solicitar_escritura_memoria_mock(
    uint32_t pid,
    uint32_t direccion_logica,
    uint32_t tamanio,
    const void* datos
)
{
    if (socket_kernel_memory < 0 || datos == NULL)
    {
        return -1;
    }

    int operacion = OP_WRITE_MEMORY_MOCK;
    int pid_int = (int)pid;
    int direccion_logica_int = (int)direccion_logica;
    int tamanio_int = (int)tamanio;

    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &pid_int, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &direccion_logica_int, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, &tamanio_int, sizeof(int), 0) <= 0)
    {
        return -1;
    }

    if (send(socket_kernel_memory, datos, tamanio, 0) <= 0)
    {
        return -1;
    }

    int respuesta = 0;

    if (recv(socket_kernel_memory, &respuesta, sizeof(int), MSG_WAITALL) <= 0)
    {
        return -1;
    }

    return respuesta == 1 ? 0 : -1;
}