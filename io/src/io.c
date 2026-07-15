#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include "io.h"
#include "../../utils/src/utils/hello.h"
#include "../../utils/src/utils/handshakes.h"
#include <sys/socket.h>
#include <errno.h>
#include <signal.h>

extern int usleep(useconds_t usec);

#define OP_IO_SLEEP 10
#define OP_IO_STDOUT 11
#define OP_IO_STDIN 12
#define OP_IO_ACK 20
#define OP_IO_STDIN_RESULT 21

#define MAX_TEXTO_IO 4096

static t_log* logger;
static t_config_io* config_io;
static int socket_kernel = -1;

static void mostrar_uso(const char* programa);
static int validar_argumentos(int argc, char* argv[]);
static bool es_tipo_valido(const char* tipo);
static int cargar_configuracion(const char* config_path);
static int inicializar_logger(void);
static int conectar_a_kernel_scheduler(const char* tipo);
static int enviar_handshake(int socket, const char* tipo);
static bool enviar_datos(const void* datos, size_t tamanio);
static bool recibir_datos(void* destino, size_t tamanio);
static bool recibir_int32(int32_t* valor);
static bool enviar_int32(int32_t valor);
static void abortar_sistema(const char* mensaje);
static void procesar_comunicacion(void);
static void procesar_sleep(void);
static void procesar_stdout(void);
static void procesar_stdin(void);
static void responder_ack(int32_t pid);
static void responder_stdin(int32_t pid, const char* texto, int32_t tamanio);

static void inicializar_programa(int argc, char* argv[]);
static void configurar_programa(const char* config_path);
static void iniciar_logger(void);
static void conectar_kernel(const char* tipo);
static void ejecutar_programa(void);
static void finalizar_programa(void);

static void mostrar_uso(const char* programa) {
    fprintf(stderr, "Uso: %s [Archivo Config] [Tipo]\n", programa);
}

static bool es_tipo_valido(const char* tipo) {
    return tipo != NULL && (
        strcmp(tipo, "STDIN") == 0 ||
        strcmp(tipo, "STDOUT") == 0 ||
        strcmp(tipo, "SLEEP") == 0
    );
}

static int validar_argumentos(int argc, char* argv[]) {
    if (argc != 3) {
        return -1;
    }
    return es_tipo_valido(argv[2]) ? 0 : -1;
}

static int cargar_configuracion(const char* config_path) {
    t_config* config = config_create((char*)config_path);
    if (config == NULL) {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        return -1;
    }

    config_io = malloc(sizeof(t_config_io));
    if (config_io == NULL) {
        config_destroy(config);
        fprintf(stderr, "Error de memoria al inicializar la configuración\n");
        return -1;
    }

    const char* log_level = config_get_string_value(config, "LOG_LEVEL");
    const char* ip_kernel = config_get_string_value(config, "IP_KERNEL");
    const char* puerto_kernel = config_get_string_value(config, "PUERTO_KERNEL");

    if (log_level == NULL || ip_kernel == NULL || puerto_kernel == NULL) {
        config_destroy(config);
        fprintf(stderr, "Falta una clave obligatoria en la configuración\n");
        free(config_io);
        config_io = NULL;
        return -1;
    }

    config_io->log_level = strdup(log_level);
    config_io->ip_kernel = strdup(ip_kernel);
    config_io->puerto_kernel = strdup(puerto_kernel);

    if (config_io->log_level == NULL || config_io->ip_kernel == NULL || config_io->puerto_kernel == NULL) {
        free(config_io->log_level);
        free(config_io->ip_kernel);
        free(config_io->puerto_kernel);
        free(config_io);
        config_io = NULL;
        config_destroy(config);
        fprintf(stderr, "Error de memoria al inicializar la configuración\n");
        return -1;
    }

    config_destroy(config);
    return 0;
}

static int inicializar_logger(void) {
    logger = log_create("io.log", "IO", true, log_level_from_string(config_io->log_level));
    if (logger == NULL) {
        fprintf(stderr, "Error al inicializar el logger\n");
        return -1;
    }
    return 0;
}

static int conectar_a_kernel_scheduler(const char* tipo) {
    socket_kernel = crear_conexion(config_io->ip_kernel, config_io->puerto_kernel);
    if (socket_kernel == -1) {
        return -1;
    }

    log_info(logger, "## Conectado a Kernel Scheduler");

    if (enviar_handshake(socket_kernel, tipo) != 0) {
        log_error(logger, "Error enviando handshake a Kernel Scheduler");
        close(socket_kernel);
        socket_kernel = -1;
        return -1;
    }

    return 0;
}

static int enviar_handshake(int socket, const char* tipo) {
    int32_t operacion = OP_HANDSHAKE_IO;
    int32_t longitud_tipo = tipo ? (int32_t)strlen(tipo) : 0;

    if (!enviar_datos(&operacion, sizeof(operacion))) {
        return -1;
    }
    if (!enviar_datos(&longitud_tipo, sizeof(longitud_tipo))) {
        return -1;
    }
    if (longitud_tipo > 0) {
        if (!enviar_datos(tipo, longitud_tipo)) {
            return -1;
        }
    }
    return 0;
}

static bool enviar_datos(const void* datos, size_t tamanio) {
    const char* cursor = datos;
    size_t restante = tamanio;

    while (restante > 0) {
        ssize_t enviados = send(socket_kernel, cursor, restante, MSG_NOSIGNAL);
        if (enviados <= 0) {
            return false;
        }
        cursor += enviados;
        restante -= (size_t)enviados;
    }
    return true;
}

static bool recibir_datos(void* destino, size_t tamanio) {
    char* cursor = destino;
    size_t restante = tamanio;

    while (restante > 0) {
        ssize_t recibidos = recv(socket_kernel, cursor, restante, MSG_WAITALL);
        if (recibidos <= 0) {
            abortar_sistema("Se perdió la conexión con el módulo. Abortando sistema...");
            return false;
        }
        cursor += recibidos;
        restante -= (size_t)recibidos;
    }
    return true;
}

static void abortar_sistema(const char* mensaje)
{
    if (logger != NULL) {
        log_error(logger, "%s", mensaje);
    } else {
        fprintf(stderr, "[IO] %s\n", mensaje);
    }
    liberar_recursos();
    exit(EXIT_FAILURE);
}

static bool recibir_int32(int32_t* valor) {
    if (valor == NULL) {
        abortar_sistema("Recibir int32 falló: puntero nulo");
        return false;
    }
    return recibir_datos(valor, sizeof(*valor));
}

static bool enviar_int32(int32_t valor) {
    return enviar_datos(&valor, sizeof(valor));
}

static void procesar_sleep(void) {
    int32_t pid;
    int32_t tiempo_milisegundos;

    if (!recibir_int32(&pid) || !recibir_int32(&tiempo_milisegundos)) {
        return;
    }

    log_info(logger, "## PID: %d - Inicio de IO", pid);
    log_info(logger, "## PID: %d - Haciendo sleep por %d milisegundos.", pid, tiempo_milisegundos);
    usleep((useconds_t)tiempo_milisegundos * 1000);
    log_info(logger, "## PID: %d - Fin de IO", pid);
    responder_ack(pid);
}

static void procesar_stdout(void) {
    int32_t pid;
    int32_t longitud_texto;

    if (!recibir_int32(&pid) || !recibir_int32(&longitud_texto)) {
        return;
    }

    if (longitud_texto < 0 || longitud_texto > MAX_TEXTO_IO) {
        log_error(logger, "Longitud de texto invalida: %d", longitud_texto);
        return;
    }

    char* texto = malloc((size_t)longitud_texto + 1);
    if (texto == NULL) {
        log_error(logger, "Error de memoria al procesar STDOUT");
        return;
    }

    if (!recibir_datos(texto, (size_t)longitud_texto)) {
        free(texto);
        return;
    }
    texto[longitud_texto] = '\0';

    log_info(logger, "## PID: %d - Inicio de IO", pid);
    log_info(logger, "## PID: %d - %s", pid, texto);
    printf("%s", texto);
    fflush(stdout);
    log_info(logger, "## PID: %d - Fin de IO", pid);

    free(texto);
    responder_ack(pid);
}

static void procesar_stdin(void) {
    int32_t pid;
    int32_t tamanio;

    if (!recibir_int32(&pid) || !recibir_int32(&tamanio)) {
        return;
    }

    if (tamanio < 0) {
        log_error(logger, "Tamaño de lectura invalido: %d", tamanio);
        return;
    }

    char* buffer = calloc((size_t)tamanio + 1, 1);
    if (buffer == NULL) {
        log_error(logger, "Error de memoria al procesar STDIN");
        return;
    }

    log_info(logger, "## PID: %d - Inicio de IO", pid);
    log_info(logger, "## PID: %d - Ingrese %d caracteres:", pid, tamanio);
    printf("## PID: %d - Ingrese %d caracteres: ", pid, tamanio);
    fflush(stdout);

    if (tamanio > 0) {
        char* linea = malloc((size_t)tamanio + 2);
        if (linea == NULL) {
            free(buffer);
            return;
        }

        if (fgets(linea, tamanio + 2, stdin) != NULL) {
            size_t leidos = strcspn(linea, "\n");
            if ((int32_t)leidos > tamanio) {
                leidos = (size_t)tamanio;
            }
            memcpy(buffer, linea, leidos);
            memset(buffer + leidos, '\0', (size_t)tamanio - leidos);

            if (linea[leidos] != '\n' && !feof(stdin)) {
                int c;
                do {
                    c = getchar();
                } while (c != '\n' && c != EOF);
            }
        } else {
            memset(buffer, '\0', (size_t)tamanio);
        }

        free(linea);
    }

    log_info(logger, "## PID: %d - Fin de IO", pid);
    responder_stdin(pid, buffer, tamanio);
    free(buffer);
}

static void responder_ack(int32_t pid) {
    enviar_int32(OP_IO_ACK);
    enviar_int32(pid);
}

static void responder_stdin(int32_t pid, const char* texto, int32_t tamanio) {
    enviar_int32(OP_IO_STDIN_RESULT);
    enviar_int32(pid);
    enviar_int32(tamanio);
    if (tamanio > 0) {
        enviar_datos(texto, (size_t)tamanio);
    }
}

static void procesar_comunicacion(void) {
    while (true) {
        int32_t operacion;
        if (!recibir_int32(&operacion)) {
            abortar_sistema("Se perdió la conexión con el módulo. Abortando sistema...");
            return;
        }

        switch (operacion) {
            case OP_IO_SLEEP:
                procesar_sleep();
                break;
            case OP_IO_STDOUT:
                procesar_stdout();
                break;
            case OP_IO_STDIN:
                procesar_stdin();
                break;
            default:
                log_error(logger, "Operacion IO desconocida: %d", operacion);
                return;
        }
    }
}

static void inicializar_programa(int argc, char* argv[]) {
    if (validar_argumentos(argc, argv) != 0) {
        mostrar_uso(argv[0]);
        exit(EXIT_FAILURE);
    }
}

static void configurar_programa(const char* config_path) {
    if (cargar_configuracion(config_path) != 0) {
        exit(EXIT_FAILURE);
    }
}

static void iniciar_logger(void) {
    if (inicializar_logger() != 0) {
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
    saludar("IO");
}

static void conectar_kernel(const char* tipo) {
    signal(SIGPIPE, SIG_IGN);
    if (conectar_a_kernel_scheduler(tipo) != 0) {
        log_error(logger, "Error al conectar con Kernel Scheduler");
        liberar_recursos();
        exit(EXIT_FAILURE);
    }
}

static void ejecutar_programa(void) {
    procesar_comunicacion();
}

static void finalizar_programa(void) {
    liberar_recursos();
}

int main(int argc, char* argv[]) {
    inicializar_programa(argc, argv);
    configurar_programa(argv[1]);
    iniciar_logger();
    conectar_kernel(argv[2]);
    ejecutar_programa();
    finalizar_programa();
    return EXIT_SUCCESS;
}

void liberar_recursos(void) {
    if (socket_kernel > 0) {
        close(socket_kernel);
        socket_kernel = -1;
    }

    if (logger != NULL) {
        log_destroy(logger);
        logger = NULL;
    }

    if (config_io != NULL) {
        free(config_io->log_level);
        free(config_io->ip_kernel);
        free(config_io->puerto_kernel);
        free(config_io);
        config_io = NULL;
    }
}

