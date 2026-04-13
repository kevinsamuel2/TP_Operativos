#define _POSIX_C_SOURCE 200112L //Para que no tire error getadrrinfo

#include <utils/hello.h>
#include <commons/config.h>
#include <commons/log.h>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>

#include "memory_stick.h"
#include "../../utils/tcp_client/tcp_client.h"
#include "../../utils/tcp_server/tcp_server.h"

t_config *config = NULL;
t_log *logger = NULL;
void *memoria_principal = NULL;
int socket_kernel_memory = -1;
uint32_t memory_delay = 0;
char *ip_kernel_memory = NULL;
char *puerto_kernel_memory = NULL;
char *puerto_escucha = NULL;

void report_error(const char *mensaje)
{
    if (logger != NULL) {
        log_error(logger, "%s: %s", mensaje, strerror(errno));
    } else {
        fprintf(stderr, "[STICK] %s: %s\n", mensaje, strerror(errno));
    }
    liberar_recursos();
    exit(EXIT_FAILURE);
}

void validar_argumentos(int argc, char *argv[])
{
    if (argc != 3) {
        fprintf(stderr, "[STICK] Uso: %s <archivo_config> <tamanio_memoria>\n", argc > 0 ? argv[0] : "memory_stick");
        exit(EXIT_FAILURE);
    }
}

void cargar_config(const char *config_path)
{
    config = config_create((char *)config_path);
    if (config == NULL) {
        fprintf(stderr, "[STICK] No se pudo leer el archivo de configuración: %s\n", config_path);
        exit(EXIT_FAILURE);
    }

    ip_kernel_memory = config_get_string_value(config, "IP_KERNEL_MEMORY");
    puerto_kernel_memory = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");
    puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    char *delay_str = config_get_string_value(config, "MEMORY_DELAY");

    if (ip_kernel_memory == NULL || puerto_kernel_memory == NULL || puerto_escucha == NULL || delay_str == NULL) {
        fprintf(stderr, "[STICK] Falta una clave obligatoria en la configuración. Requiere: LOG_LEVEL, MEMORY_DELAY, IP_KERNEL_MEMORY, PUERTO_KERNEL_MEMORY, PUERTO_ESCUCHA\n");
        config_destroy(config);
        exit(EXIT_FAILURE);
    }

    errno = 0;
    unsigned long delay = strtoul(delay_str, NULL, 10);
    if (errno != 0 || delay == 0) {
        fprintf(stderr, "[STICK] MEMORY_DELAY debe ser un número válido mayor a 0\n");
        config_destroy(config);
        exit(EXIT_FAILURE);
    }
    memory_delay = (uint32_t)delay;
}

void inicializar_logger(void)
{
    char *log_level_str = config_get_string_value(config, "LOG_LEVEL");
    t_log_level log_level = LOG_LEVEL_INFO;
    if (log_level_str != NULL) {
        log_level = log_level_from_string(log_level_str);
    }

    logger = log_create("memory_stick.log", "MEMORY_STICK", false, log_level);
    if (logger == NULL) {
        fprintf(stderr, "[STICK] No se pudo crear el logger\n");
        config_destroy(config);
        exit(EXIT_FAILURE);
    }
}

void reservar_memoria(const char *tamanio_str)
{
    errno = 0;
    char *endptr = NULL;
    unsigned long tamanio = strtoul(tamanio_str, &endptr, 10);
    if (errno != 0 || endptr == tamanio_str || *endptr != '\0' || tamanio == 0) {
        fprintf(stderr, "[STICK] <tamanio_memoria> debe ser un número entero positivo\n");
        exit(EXIT_FAILURE);
    }

    memoria_principal = malloc((size_t)tamanio);
    if (memoria_principal == NULL) {
        report_error("[STICK] Error al reservar memoria");
    }
}

int crear_conexion(const char *ip, const char *puerto)
{
    if (ip == NULL || puerto == NULL) {
        return -1;
    }

    struct addrinfo hints;
    struct addrinfo *result = NULL;
    int socket_cliente = -1;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    int rc = getaddrinfo(ip, puerto, &hints, &result);
    if (rc != 0 || result == NULL) {
        return -1;
    }

    for (struct addrinfo *rp = result; rp != NULL; rp = rp->ai_next) {
        socket_cliente = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (socket_cliente == -1) {
            continue;
        }

        if (connect(socket_cliente, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;
        }

        close(socket_cliente);
        socket_cliente = -1;
    }

    freeaddrinfo(result);
    return socket_cliente;
}

void conectar_a_kernel_memory(void)
{
    socket_kernel_memory = crear_conexion(ip_kernel_memory, puerto_kernel_memory);
    if (socket_kernel_memory < 0) {
        report_error("[STICK] Error conectando con Kernel Memory");
    }

    log_info(logger, "## Conectado a Kernel Memory");
}

void *atender_cpu(void *arg)
{
    if (arg == NULL) {
        return NULL;
    }

    int cliente_fd = *((int *)arg);
    free(arg);

    int32_t cpu_id = 0;
    ssize_t recibido = recv(cliente_fd, &cpu_id, sizeof(cpu_id), MSG_WAITALL);
    if (recibido != sizeof(cpu_id)) {
        log_error(logger, "[STICK] Error recibiendo handshake de CPU");
        close(cliente_fd);
        return NULL;
    }

    log_info(logger, "## CPU %d Conectada", cpu_id);
    close(cliente_fd);
    return NULL;
}

void iniciar_servidor_cpu(void)
{
    int servidor_fd = tcp_iniciar_servidor(puerto_escucha);
    if (servidor_fd < 0) {
        report_error("[STICK] No se pudo iniciar el servidor de CPU");
    }

    log_info(logger, "[STICK] Memory Stick escuchando conexiones de CPU en el puerto %s", puerto_escucha);

    while (1) {
        int cliente_fd = tcp_esperar_cliente(servidor_fd);
        if (cliente_fd < 0) {
            log_error(logger, "[STICK] Error aceptando conexión de CPU: %s", strerror(errno));
            continue;
        }

        int *ptr_fd = malloc(sizeof(int));
        if (ptr_fd == NULL) {
            log_error(logger, "[STICK] Error al reservar memoria para hilo de CPU");
            close(cliente_fd);
            continue;
        }

        *ptr_fd = cliente_fd;
        pthread_t thread;
        if (pthread_create(&thread, NULL, atender_cpu, ptr_fd) != 0) {
            log_error(logger, "[STICK] Error creando hilo para CPU");
            close(cliente_fd);
            free(ptr_fd);
            continue;
        }
        pthread_detach(thread);
    }
}

void liberar_recursos(void)
{
    if (socket_kernel_memory >= 0) {
        close(socket_kernel_memory);
        socket_kernel_memory = -1;
    }

    if (memoria_principal != NULL) {
        free(memoria_principal);
        memoria_principal = NULL;
    }

    if (logger != NULL) {
        log_destroy(logger);
        logger = NULL;
    }

    if (config != NULL) {
        config_destroy(config);
        config = NULL;
    }
}

int main(int argc, char *argv[])
{
    saludar("memory_stick");
    validar_argumentos(argc, argv);
    cargar_config(argv[1]);
    inicializar_logger();
    reservar_memoria(argv[2]);
    conectar_a_kernel_memory();
    iniciar_servidor_cpu();
    liberar_recursos();
    return EXIT_SUCCESS;
}
