#include "memoria_sticks_cpu.h"

#include "cpu.h"

#include <commons/collections/list.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

#include <utils/hello.h>

#define STICK_OP_ESCRITURA 1
#define STICK_OP_LECTURA 2
#define STICK_RESPUESTA_OK 0

typedef struct {
    int socket;
    uint32_t base_global;
    uint32_t tamanio;
    char* ip;
    char* puerto;
    pthread_mutex_t mutex;
} t_stick_cpu;

typedef struct {
    t_stick_cpu* stick;
    uint32_t offset_en_stick;
    uint32_t tamanio_a_transferir;
} t_rango_stick_cpu;

static t_list* sticks_conectados = NULL;
static pthread_mutex_t mutex_sticks = PTHREAD_MUTEX_INITIALIZER;

static int recibir_entero(int socket, int* valor)
{
    if (recv(socket, valor, sizeof(int), MSG_WAITALL) <= 0) {
        return -1;
    }

    return 0;
}

static int recibir_string(int socket, char** texto_out)
{
    int longitud = 0;

    if (recibir_entero(socket, &longitud) != 0 || longitud < 0) {
        return -1;
    }

    if (longitud == 0) {
        *texto_out = strdup("");
        return *texto_out == NULL ? -1 : 0;
    }

    char* buffer = malloc((size_t)longitud + 1);
    if (buffer == NULL) {
        return -1;
    }

    if (recv(socket, buffer, (size_t)longitud, MSG_WAITALL) <= 0) {
        free(buffer);
        return -1;
    }

    buffer[longitud] = '\0';
    *texto_out = buffer;
    return 0;
}

static void destruir_stick_cpu(t_stick_cpu* stick)
{
    if (stick == NULL) {
        return;
    }

    if (stick->socket >= 0) {
        close(stick->socket);
        stick->socket = -1;
    }

    pthread_mutex_destroy(&stick->mutex);
    free(stick->ip);
    free(stick->puerto);
    free(stick);
}

static void liberar_rangos(t_list* rangos)
{
    if (rangos == NULL) {
        return;
    }

    while (!list_is_empty(rangos)) {
        t_rango_stick_cpu* rango = list_remove(rangos, 0);
        free(rango);
    }

    list_destroy(rangos);
}

static t_list* mapear_direccion_a_sticks(uint32_t dir_fisica, uint32_t tamanio)
{
    t_list* rangos = list_create();
    uint32_t restante = tamanio;
    uint32_t dir_actual = dir_fisica;

    pthread_mutex_lock(&mutex_sticks);

    while (restante > 0) {
        t_stick_cpu* stick_encontrado = NULL;
        uint32_t offset_en_stick = 0;

        for (int i = 0; i < list_size(sticks_conectados); i++) {
            t_stick_cpu* stick = list_get(sticks_conectados, i);
            uint32_t base = stick->base_global;
            uint32_t limite = stick->base_global + stick->tamanio;

            if (dir_actual >= base && dir_actual < limite) {
                stick_encontrado = stick;
                offset_en_stick = dir_actual - base;
                break;
            }
        }

        if (stick_encontrado == NULL) {
            pthread_mutex_unlock(&mutex_sticks);
            liberar_rangos(rangos);
            return NULL;
        }

        uint32_t espacio_en_stick = stick_encontrado->tamanio - offset_en_stick;
        uint32_t bytes_en_rango = restante < espacio_en_stick ? restante : espacio_en_stick;

        t_rango_stick_cpu* rango = malloc(sizeof(t_rango_stick_cpu));
        if (rango == NULL) {
            pthread_mutex_unlock(&mutex_sticks);
            liberar_rangos(rangos);
            return NULL;
        }

        rango->stick = stick_encontrado;
        rango->offset_en_stick = offset_en_stick;
        rango->tamanio_a_transferir = bytes_en_rango;
        list_add(rangos, rango);

        dir_actual += bytes_en_rango;
        restante -= bytes_en_rango;
    }

    pthread_mutex_unlock(&mutex_sticks);
    return rangos;
}

static int conectar_a_stick(const char* ip, const char* puerto)
{
    int socket_stick = crear_conexion(ip, puerto);
    if (socket_stick < 0) {
        return -1;
    }

    int32_t cpu_id = (int32_t)atoi(config_cpu->id_cpu);
    if (send(socket_stick, &cpu_id, sizeof(cpu_id), 0) <= 0) {
        close(socket_stick);
        return -1;
    }

    return socket_stick;
}

static int leer_desde_sticks(t_list* rangos, void* buffer_destino)
{
    uint32_t pos_buffer = 0;

    for (int i = 0; i < list_size(rangos); i++) {
        t_rango_stick_cpu* rango = list_get(rangos, i);

        if (rango->stick->socket < 0) {
            return -1;
        }

        pthread_mutex_lock(&rango->stick->mutex);

        uint32_t operacion = STICK_OP_LECTURA;

        if (send(rango->stick->socket, &operacion, sizeof(uint32_t), 0) <= 0 ||
            send(rango->stick->socket, &rango->offset_en_stick, sizeof(uint32_t), 0) <= 0 ||
            send(rango->stick->socket, &rango->tamanio_a_transferir, sizeof(uint32_t), 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex);
            return -1;
        }

        uint32_t estado = 0;
        uint32_t tamanio_recibido = 0;

        if (recv(rango->stick->socket, &estado, sizeof(uint32_t), MSG_WAITALL) <= 0 ||
            recv(rango->stick->socket, &tamanio_recibido, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex);
            return -1;
        }

        if (estado != STICK_RESPUESTA_OK || tamanio_recibido != rango->tamanio_a_transferir) {
            pthread_mutex_unlock(&rango->stick->mutex);
            return -1;
        }

        void* buffer_parcial = (char*)buffer_destino + pos_buffer;
        if (recv(rango->stick->socket, buffer_parcial, rango->tamanio_a_transferir, MSG_WAITALL) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex);
            return -1;
        }

        pthread_mutex_unlock(&rango->stick->mutex);
        pos_buffer += rango->tamanio_a_transferir;
    }

    return 0;
}

static int escribir_en_sticks(t_list* rangos, const void* buffer_origen)
{
    uint32_t pos_buffer = 0;

    for (int i = 0; i < list_size(rangos); i++) {
        t_rango_stick_cpu* rango = list_get(rangos, i);

        if (rango->stick->socket < 0) {
            return -1;
        }

        pthread_mutex_lock(&rango->stick->mutex);

        uint32_t operacion = STICK_OP_ESCRITURA;
        const void* buffer_parcial = (const char*)buffer_origen + pos_buffer;
        uint32_t estado = 0;

        if (send(rango->stick->socket, &operacion, sizeof(uint32_t), 0) <= 0 ||
            send(rango->stick->socket, &rango->offset_en_stick, sizeof(uint32_t), 0) <= 0 ||
            send(rango->stick->socket, &rango->tamanio_a_transferir, sizeof(uint32_t), 0) <= 0 ||
            send(rango->stick->socket, buffer_parcial, rango->tamanio_a_transferir, 0) <= 0 ||
            recv(rango->stick->socket, &estado, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex);
            return -1;
        }

        pthread_mutex_unlock(&rango->stick->mutex);

        if (estado != STICK_RESPUESTA_OK) {
            return -1;
        }

        pos_buffer += rango->tamanio_a_transferir;
    }

    return 0;
}

void memoria_sticks_liberar(void)
{
    pthread_mutex_lock(&mutex_sticks);

    if (sticks_conectados != NULL) {
        while (!list_is_empty(sticks_conectados)) {
            t_stick_cpu* stick = list_remove(sticks_conectados, 0);
            destruir_stick_cpu(stick);
        }

        list_destroy(sticks_conectados);
        sticks_conectados = NULL;
    }

    pthread_mutex_unlock(&mutex_sticks);
}

int memoria_sticks_actualizar(int socket_kernel_memory)
{
    if (socket_kernel_memory < 0) {
        return -1;
    }

    int operacion = OP_GET_MEMORY_STICKS;
    if (send(socket_kernel_memory, &operacion, sizeof(int), 0) <= 0) {
        return -1;
    }

    int resultado = MEM_RESULT_ERROR;
    if (recv(socket_kernel_memory, &resultado, sizeof(int), MSG_WAITALL) <= 0) {
        return -1;
    }

    if (resultado != MEM_RESULT_OK) {
        return -1;
    }

    uint32_t cantidad_sticks = 0;
    if (recv(socket_kernel_memory, &cantidad_sticks, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return -1;
    }

    memoria_sticks_liberar();

    pthread_mutex_lock(&mutex_sticks);
    sticks_conectados = list_create();

    for (uint32_t i = 0; i < cantidad_sticks; i++) {
        uint32_t base_global = 0;
        uint32_t tamanio = 0;
        char* ip = NULL;
        char* puerto = NULL;

        if (recv(socket_kernel_memory, &base_global, sizeof(uint32_t), MSG_WAITALL) <= 0 ||
            recv(socket_kernel_memory, &tamanio, sizeof(uint32_t), MSG_WAITALL) <= 0 ||
            recibir_string(socket_kernel_memory, &ip) != 0 ||
            recibir_string(socket_kernel_memory, &puerto) != 0) {
            free(ip);
            free(puerto);
            pthread_mutex_unlock(&mutex_sticks);
            memoria_sticks_liberar();
            return -1;
        }

        t_stick_cpu* stick = calloc(1, sizeof(t_stick_cpu));
        if (stick == NULL) {
            free(ip);
            free(puerto);
            pthread_mutex_unlock(&mutex_sticks);
            memoria_sticks_liberar();
            return -1;
        }

        stick->base_global = base_global;
        stick->tamanio = tamanio;
        stick->ip = ip;
        stick->puerto = puerto;
        stick->socket = -1;
        pthread_mutex_init(&stick->mutex, NULL);

        stick->socket = conectar_a_stick(stick->ip, stick->puerto);
        if (stick->socket < 0) {
            log_error(logger, "No se pudo conectar a Memory Stick %s:%s", stick->ip, stick->puerto);
            destruir_stick_cpu(stick);
            pthread_mutex_unlock(&mutex_sticks);
            memoria_sticks_liberar();
            return -1;
        }

        log_info(logger, "## Conectado a Memory Stick %s:%s - Base: %u - Tamaño: %u",
                 stick->ip, stick->puerto, stick->base_global, stick->tamanio);

        list_add(sticks_conectados, stick);
    }

    pthread_mutex_unlock(&mutex_sticks);
    return 0;
}

int solicitar_lectura_memoria(
    uint32_t pid,
    uint32_t direccion_fisica,
    uint32_t tamanio,
    void* buffer_out
)
{
    if (buffer_out == NULL || tamanio == 0) {
        return -1;
    }

    t_list* rangos = mapear_direccion_a_sticks(direccion_fisica, tamanio);
    if (rangos == NULL) {
        log_error(logger, "PID %u - Dirección física %u fuera de rango de Memory Sticks", pid, direccion_fisica);
        return -1;
    }

    int resultado = leer_desde_sticks(rangos, buffer_out);
    liberar_rangos(rangos);

    return resultado == 0 ? 0 : -1;
}

int solicitar_escritura_memoria(
    uint32_t pid,
    uint32_t direccion_fisica,
    uint32_t tamanio,
    const void* datos
)
{
    if (datos == NULL || tamanio == 0) {
        return -1;
    }

    t_list* rangos = mapear_direccion_a_sticks(direccion_fisica, tamanio);
    if (rangos == NULL) {
        log_error(logger, "PID %u - Dirección física %u fuera de rango de Memory Sticks", pid, direccion_fisica);
        return -1;
    }

    int resultado = escribir_en_sticks(rangos, datos);
    liberar_rangos(rangos);

    return resultado == 0 ? 0 : -1;
}
