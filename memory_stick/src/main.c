#define _POSIX_C_SOURCE 200112L //Para que no tire error getadrrinfo

#include <utils/hello.h>
#include <commons/config.h>
#include <commons/log.h>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "memory_stick.h"
#include "../../utils/src/utils/hello.h"
#include "../../utils/src/utils/handshakes.h"

t_config *config = NULL;
t_log *logger = NULL;
void *memoria_principal = NULL;
uint32_t tamanio_memoria = 0;
int socket_kernel_memory = -1;
uint32_t memory_delay = 0;
char *ip_kernel_memory = NULL;
char *puerto_kernel_memory = NULL;
char *puerto_escucha = NULL;
char *ip_memory_stick = NULL;
pthread_mutex_t mutex_memoria = PTHREAD_MUTEX_INITIALIZER;
volatile sig_atomic_t debe_salir = 0;
int servidor_fd = -1;
pthread_mutex_t mutex_kernel_memory = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond_kernel_memory = PTHREAD_COND_INITIALIZER;
volatile int kernel_memory_conectado = 0;
pthread_t thread_kernel_memory_global = 0;

volatile sig_atomic_t senial_recibida = 0;

pthread_mutex_t mutex_hilos_cpu = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond_hilos_cpu = PTHREAD_COND_INITIALIZER;
unsigned int hilos_cpu_activos = 0;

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

void manejador_senial(int sig)
{
    if (logger != NULL) {
        log_error(logger, "Atrapé Ctrl+C. Apagando...");
    } else {
        fprintf(stderr, "[STICK] Atrapé Ctrl+C. Apagando...\n");
    }

    liberar_recursos();
    exit(EXIT_SUCCESS);
}

void configurar_manejadores_seniales(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = manejador_senial;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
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
    ip_memory_stick = config_get_string_value(config, "IP_MEMORY_STICK");
    puerto_kernel_memory = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");
    puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    char *log_level_str = config_get_string_value(config, "LOG_LEVEL");
    char *delay_str = config_get_string_value(config, "MEMORY_DELAY");
    if (log_level_str == NULL || ip_kernel_memory == NULL || puerto_kernel_memory == NULL ||
        puerto_escucha == NULL || delay_str == NULL || ip_memory_stick == NULL) {
        fprintf(stderr, "[STICK] Falta una clave obligatoria en la configuración. Requiere: LOG_LEVEL, MEMORY_DELAY, IP_KERNEL_MEMORY, PUERTO_KERNEL_MEMORY, PUERTO_ESCUCHA, IP_MEMORY_STICK\n");
        config_destroy(config);
        exit(EXIT_FAILURE);
    }

    errno = 0;
    char *endptr = NULL;
    unsigned long delay = strtoul(delay_str, &endptr, 10);
    if (errno != 0 || endptr == delay_str || *endptr != '\0' || delay > UINT32_MAX) {
        fprintf(stderr, "[STICK] MEMORY_DELAY debe ser un número válido\n");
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

    logger = log_create("memory_stick.log", "MEMORY_STICK", true, log_level);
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
    if (tamanio > UINT32_MAX) {
        fprintf(stderr, "[STICK] <tamanio_memoria> no puede superar %u bytes\n", UINT32_MAX);
        exit(EXIT_FAILURE);
    }
    memoria_principal = malloc((size_t)tamanio);
    if (memoria_principal == NULL) {
        report_error("[STICK] Error al reservar memoria");
    }
    tamanio_memoria = (uint32_t)tamanio;
    log_info(logger, "[STICK] Memoria reservada: %u bytes (%.2f MB)", tamanio_memoria, 
             (double)tamanio_memoria / (1024 * 1024));
}



void conectar_a_kernel_memory(void)
{
    socket_kernel_memory = crear_conexion(ip_kernel_memory, puerto_kernel_memory);
    if (socket_kernel_memory < 0) {
        report_error("[STICK] Error conectando con Kernel Memory");
    }

    enviar_handshake_kernel_memory();
    
    pthread_mutex_lock(&mutex_kernel_memory);
    kernel_memory_conectado = 1;
    pthread_cond_broadcast(&cond_kernel_memory);
    pthread_mutex_unlock(&mutex_kernel_memory);
    
    log_info(logger, "## Conectado a Kernel Memory");
}

static int enviar_string_handshake(int socket, const char* texto)
{
    int longitud = (int)strlen(texto);

    if (enviar_todo(socket, &longitud, sizeof(longitud)) != 0 ||
        enviar_todo(socket, texto, (size_t)longitud) != 0) {
        return -1;
    }

    return 0;
}

void enviar_handshake_kernel_memory(void)
{
    const char* ip_escucha = ip_memory_stick;
    uint32_t handshake = OP_HANDSHAKE_STICK;

    if (enviar_todo(socket_kernel_memory, &handshake, sizeof(handshake)) != 0 ||
        enviar_todo(socket_kernel_memory, &tamanio_memoria, sizeof(tamanio_memoria)) != 0 ||
        enviar_string_handshake(socket_kernel_memory, ip_escucha) != 0 ||
        enviar_string_handshake(socket_kernel_memory, puerto_escucha) != 0) {
        report_error("[STICK] Error enviando handshake a Kernel Memory");
    }
}

void iniciar_atencion_kernel_memory(void)
{
    if (pthread_create(&thread_kernel_memory_global, NULL, atender_kernel_memory, NULL) != 0) {
        report_error("[STICK] Error creando hilo para Kernel Memory");
    }
}

int recibir_todo(int socket, void *buffer, size_t tamanio)
{
    size_t recibido_total = 0;

    while (recibido_total < tamanio) {
        ssize_t recibido = recv(
            socket,
            (char *)buffer + recibido_total,
            tamanio - recibido_total,
            0
        );

        if (recibido < 0) {
            if (errno == EINTR) {
                continue;
            }

            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (debe_salir) {
                    return -1;
                }

                continue;
            }

            return -1;
        }

        if (recibido == 0) {
            return -1;
        }

        recibido_total += (size_t)recibido;
    }

    return 0;
}

int enviar_todo(int socket, const void *buffer, size_t tamanio)
{
    size_t enviado_total = 0;

    while (enviado_total < tamanio) {
        ssize_t enviado = send(socket, (const char *)buffer + enviado_total, tamanio - enviado_total, 0);
        if (enviado <= 0) {
            return -1;
        }
        enviado_total += (size_t)enviado;
    }
    return 0;
}

static int direccion_valida(uint32_t direccion, uint32_t tamanio)
{
    return direccion <= tamanio_memoria && tamanio <= tamanio_memoria - direccion;
}

static void aplicar_retardo_memoria(void)
{
    struct timespec retardo;
    retardo.tv_sec = memory_delay / 1000;
    retardo.tv_nsec = (long)(memory_delay % 1000) * 1000000L;

    while (nanosleep(&retardo, &retardo) == -1 && errno == EINTR) {
    }
}

static int enviar_estado(int socket, uint32_t estado)
{
    return enviar_todo(socket, &estado, sizeof(estado));
}

int atender_escritura(int socket)
{
    uint32_t direccion = 0;
    uint32_t tamanio = 0;

    if (recibir_todo(socket, &direccion, sizeof(direccion)) != 0 ||
        recibir_todo(socket, &tamanio, sizeof(tamanio)) != 0) {
        return -1;
    }

    if (!direccion_valida(direccion, tamanio)) {
        log_error(logger, "[STICK] Escritura fuera de rango. Direccion=%u Tamanio=%u Memoria=%u",
                  direccion, tamanio, tamanio_memoria);
        aplicar_retardo_memoria();
        return enviar_estado(socket, RESPUESTA_ERROR);
    }

    void *contenido = malloc(tamanio);
    if (contenido == NULL && tamanio > 0) {
        log_error(logger, "[STICK] No se pudo reservar buffer para escritura");
        aplicar_retardo_memoria();
        return enviar_estado(socket, RESPUESTA_ERROR);
    }

    if (recibir_todo(socket, contenido, tamanio) != 0) {
        free(contenido);
        return -1;
    }

    if (tamanio > 0) {
        pthread_mutex_lock(&mutex_memoria);
        memcpy((char *)memoria_principal + direccion, contenido, tamanio);
        pthread_mutex_unlock(&mutex_memoria);
    }
    free(contenido);

    log_info(logger, "## Escritura de %u bytes", tamanio);
    aplicar_retardo_memoria();
    return enviar_estado(socket, RESPUESTA_OK);
}

int atender_lectura(int socket)
{
    uint32_t direccion = 0;
    uint32_t tamanio = 0;

    if (recibir_todo(socket, &direccion, sizeof(direccion)) != 0 ||
        recibir_todo(socket, &tamanio, sizeof(tamanio)) != 0) {
        return -1;
    }

    if (!direccion_valida(direccion, tamanio)) {
        log_error(logger, "[STICK] Lectura fuera de rango. Direccion=%u Tamanio=%u Memoria=%u",
                  direccion, tamanio, tamanio_memoria);
        aplicar_retardo_memoria();
        return enviar_estado(socket, RESPUESTA_ERROR);
    }

    void *contenido = malloc(tamanio);
    if (contenido == NULL && tamanio > 0) {
        log_error(logger, "[STICK] No se pudo reservar buffer para lectura");
        aplicar_retardo_memoria();
        return enviar_estado(socket, RESPUESTA_ERROR);
    }

    if (tamanio > 0) {
        pthread_mutex_lock(&mutex_memoria);
        memcpy(contenido, (char *)memoria_principal + direccion, tamanio);
        pthread_mutex_unlock(&mutex_memoria);
    }

    log_info(logger, "## Lectura de %u bytes", tamanio);
    aplicar_retardo_memoria();

    uint32_t estado = RESPUESTA_OK;
    if (enviar_todo(socket, &estado, sizeof(estado)) != 0 ||
        enviar_todo(socket, &tamanio, sizeof(tamanio)) != 0 ||
        enviar_todo(socket, contenido, tamanio) != 0) {
        free(contenido);
        return -1;
    }
    free(contenido);
    return 0;
}

int atender_operaciones_memoria(int socket, const char *origen)
{
    while (!debe_salir) {
        uint32_t operacion = 0;
        if (recibir_todo(socket, &operacion, sizeof(operacion)) != 0) {
            break;
        }
        int resultado = 0;
        switch (operacion) {
            case OP_ESCRITURA:
                resultado = atender_escritura(socket);
                break;
            case OP_LECTURA:
                resultado = atender_lectura(socket);
                break;
            default:
                log_error(logger, "[STICK] Operacion desconocida recibida desde %s: %u", origen, operacion);
                resultado = enviar_estado(socket, RESPUESTA_ERROR);
                break;
        }
        if (resultado != 0) {
            break;
        }
    }

    return 0;
}

void *atender_kernel_memory(void *arg)
{
    atender_operaciones_memoria(socket_kernel_memory, "Kernel Memory");
    
    pthread_mutex_lock(&mutex_kernel_memory);
    kernel_memory_conectado = 0;
    pthread_cond_broadcast(&cond_kernel_memory);
    pthread_mutex_unlock(&mutex_kernel_memory);
    
    close(socket_kernel_memory);
    socket_kernel_memory = -1;
    if (debe_salir) {
        log_info(
            logger,
            "[STICK] Conexión con Kernel Memory cerrada durante el shutdown"
        );
    } else {
        log_error(
            logger,
            "[STICK] Desconexión inesperada de Kernel Memory detectada"
        );
    }
    return NULL;
}
static void registrar_hilo_cpu(void)
{
    pthread_mutex_lock(&mutex_hilos_cpu);
    hilos_cpu_activos++;
    pthread_mutex_unlock(&mutex_hilos_cpu);
}

static void finalizar_hilo_cpu(void)
{
    pthread_mutex_lock(&mutex_hilos_cpu);

    if (hilos_cpu_activos > 0) {
        hilos_cpu_activos--;
    }

    if (hilos_cpu_activos == 0) {
        pthread_cond_broadcast(&cond_hilos_cpu);
    }

    pthread_mutex_unlock(&mutex_hilos_cpu);
}

static void esperar_hilos_cpu(void)
{
    pthread_mutex_lock(&mutex_hilos_cpu);

    while (hilos_cpu_activos > 0) {
        pthread_cond_wait(&cond_hilos_cpu, &mutex_hilos_cpu);
    }

    pthread_mutex_unlock(&mutex_hilos_cpu);
}
void *atender_cpu(void *arg)
{
    int cliente_fd = -1;
    int32_t cpu_id = -1;

    if (arg == NULL) {
        finalizar_hilo_cpu();
        return NULL;
    }

    cliente_fd = *((int *)arg);
    free(arg);

    ssize_t recibido = recv(
        cliente_fd,
        &cpu_id,
        sizeof(cpu_id),
        MSG_WAITALL
    );

    if (recibido < 0) {
        if (!debe_salir) {
            log_error(
                logger,
                "[STICK] Error en recv() durante handshake CPU: %s",
                strerror(errno)
            );
        }

        goto fin;
    }

    if (recibido == 0) {
        if (!debe_salir) {
            log_error(
                logger,
                "[STICK] Cliente CPU cerró conexión antes de enviar handshake"
            );
        }

        goto fin;
    }

    if (recibido != sizeof(cpu_id)) {
        log_error(
            logger,
            "[STICK] Handshake CPU incompleto: recibió %ld bytes, esperaba %zu",
            recibido,
            sizeof(cpu_id)
        );

        goto fin;
    }

    if (cpu_id < 0) {
        log_error(
            logger,
            "[STICK] CPU ID inválido (negativo): %d",
            cpu_id
        );

        goto fin;
    }

    
    struct timeval timeout;
    timeout.tv_sec = 1;
    timeout.tv_usec = 0;

    if (setsockopt(
            cliente_fd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout,
            sizeof(timeout)
        ) != 0) {
        log_warning(
            logger,
            "[STICK] No se pudo configurar timeout para CPU %d: %s",
            cpu_id,
            strerror(errno)
        );
    }

    log_info(logger, "## CPU %d Conectada", cpu_id);

    atender_operaciones_memoria(cliente_fd, "CPU");

    log_info(logger, "[STICK] CPU %d desconectada", cpu_id);

fin:
    if (cliente_fd >= 0) {
        close(cliente_fd);
    }

    finalizar_hilo_cpu();
    return NULL;
}

void iniciar_servidor_cpu(void)
{
    servidor_fd = tcp_iniciar_servidor(puerto_escucha);
    if (servidor_fd < 0) {
        report_error("[STICK] No se pudo iniciar el servidor de CPU");
    }

    log_info(logger, "[STICK] Memory Stick escuchando conexiones de CPU en el puerto %s", puerto_escucha);

    while (!debe_salir) {
        struct timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(servidor_fd, &readfds);

        int select_result = select(servidor_fd + 1, &readfds, NULL, NULL, &timeout);

        if (select_result < 0) {
            if (errno == EINTR) {
                continue;
            }
            log_error(logger, "[STICK] Error en select: %s", strerror(errno));
            break;
        }

        if (select_result == 0) {
            continue;
        }

        if (!FD_ISSET(servidor_fd, &readfds)) {
            continue;
        }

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

        registrar_hilo_cpu();

        if (pthread_create(&thread, NULL, atender_cpu, ptr_fd) != 0) {
            log_error(logger, "[STICK] Error creando hilo para CPU");

            finalizar_hilo_cpu();

            close(cliente_fd);
            free(ptr_fd);
            continue;
        }

        pthread_detach(thread);
    }

    log_info(logger, "[STICK] Cerrando servidor de CPU...");
}

void liberar_recursos(void)
{
    if (servidor_fd >= 0) {
        close(servidor_fd);
        servidor_fd = -1;
    }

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
    
    log_info(logger, "[STICK] ========== INICIALIZACIÓN MEMORY STICK ==========");
    log_info(logger, "[STICK] Archivo config: %s", argv[1]);
    log_info(logger, "[STICK] Parámetros de conexión - IP KM: %s, Puerto KM: %s, Puerto Escucha: %s",
             ip_kernel_memory, puerto_kernel_memory, puerto_escucha);
    log_info(logger, "[STICK] Parámetro MEMORY_DELAY: %u ms", memory_delay);
    
    configurar_manejadores_seniales();
    log_info(logger, "[STICK] Manejadores de señales configurados");
    
    reservar_memoria(argv[2]);
    conectar_a_kernel_memory();
    iniciar_atencion_kernel_memory();
    log_info(logger, "[STICK] Thread de Kernel Memory iniciado");
    
    iniciar_servidor_cpu();

    if (senial_recibida != 0) {
        log_info(
            logger,
            "[STICK] Señal %d recibida. Esperando finalización de hilos...",
            senial_recibida
        );
    }

    
    if (socket_kernel_memory >= 0) {
        shutdown(socket_kernel_memory, SHUT_RDWR);
    }

   
    esperar_hilos_cpu();

   
    if (thread_kernel_memory_global != 0) {
        pthread_join(thread_kernel_memory_global, NULL);
    }

    log_info(
        logger,
        "[STICK] ========== FINALIZACIÓN ORDENADA =========="
    );

    liberar_recursos();

    return EXIT_SUCCESS;
}
