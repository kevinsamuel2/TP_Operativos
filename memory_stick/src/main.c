#define _POSIX_C_SOURCE 200112L //Para que funcione todo lo de adrrinfo
#include <utils/hello.h>
#include <commons/config.h>
#include <errno.h>
#include <stdint.h>
#include <commons/log.h>
#include <commons/string.h>
#include <commons/config.h>
#include <commons/collections/list.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/poll.h>
#include <netdb.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>


t_config* config;
t_log* logger = NULL;

//PROTOTIPO DE FUNCIONES
int conectar_con_kernel_memory(const char* ip, const char* puerto);
void handshake_con_kernel_memory(int socket);

void report_error(const char* mensaje) {
   fprintf(stderr, "[STICK] Error en %s: %s\n", mensaje, strerror(errno));
   exit(EXIT_FAILURE);
}


int main(int argc, char* argv[]) {
    saludar("memory_stick");
    if (argc < 3) {
        fprintf(stderr, "Uso: %s <archivo_config> <tamanio_memoria>\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "[STICK] Error al leer el archivo de configuración %s\n", argv[1]);
        exit(EXIT_FAILURE);
    }

    logger = log_create("memory_stick.log", "MEMORY_STICK", false, LOG_LEVEL_INFO);

    // PASO 1: Leer el tamaño de memoria desde los argumentos
    char* endptr = NULL;
    errno = 0;
    unsigned long tamaño_memoria = strtoul(argv[2], &endptr, 10);
    /*IMPORTANTE: El strtoul es para convertir el string a un numero,
    el endptr es para verificar que se haya convertido todo el string y no haya quedado nada,
    el 10 es para indicar que el numero esta en base 10 */
    if (errno != 0 || endptr == argv[2] || *endptr != '\0' || tamaño_memoria == 0) {
        fprintf(stderr, "Uso: %s <archivo_config> <tamanio_memoria> (tamanio positivo)\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    void* memoria = malloc((size_t)tamaño_memoria);
    if (memoria == NULL) {
        report_error("Error al reservar memoria");
    }

    // Obtengo desde la configuración los valores para conectarme con Kernel Memory
    char* ip_kernel_memory = config_get_string_value(config, "IP_KERNEL_MEMORY");
    char* puerto_kernel_memory = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");
    if (ip_kernel_memory == NULL || puerto_kernel_memory == NULL) {
        fprintf(stderr, "[STICK] Falta IP_KERNEL_MEMORY o PUERTO_KERNEL_MEMORY en el archivo de configuración\n");
        exit(EXIT_FAILURE);
    }

    //Me conecto al kernel memory y hago handshake
    int fd_kernel = conectar_con_kernel_memory(ip_kernel_memory, puerto_kernel_memory);
    handshake_con_kernel_memory(fd_kernel);

    return 0;
}

void handshake_con_kernel_memory(int socket) {
   int32_t handshake = 1, respuesta;
   if (send(socket, &handshake, sizeof(handshake), 0) != sizeof(handshake))
       report_error("Error enviando handshake");

   if (recv(socket, &respuesta, sizeof(respuesta), MSG_WAITALL) != sizeof(respuesta))
       report_error("Error recibiendo handshake");

   if (respuesta == 0)
       log_info(logger, "[STICK] Handshake con Kernel Memory exitoso");
   else {
       log_error(logger, "[STICK] Kernel Memory rechazó el handshake");
       close(socket);
       exit(EXIT_FAILURE);
   }
}

int conectar_con_kernel_memory(const char* ip, const char* puerto) {
   struct addrinfo hints, *info_servidor;
   memset(&hints, 0, sizeof(hints));
   hints.ai_family = AF_INET;
   hints.ai_socktype = SOCK_STREAM;

   int err = getaddrinfo(ip, puerto, &hints, &info_servidor);
   if (err != 0) {
       log_error(logger, "getaddrinfo: %s", gai_strerror(err));
       exit(EXIT_FAILURE);
   }

   int socket_fd = socket(info_servidor->ai_family, info_servidor->ai_socktype, info_servidor->ai_protocol);
   if (socket_fd == -1) report_error("Error en socket");
   
   if (connect(socket_fd, info_servidor->ai_addr, info_servidor->ai_addrlen) == -1)
       report_error("Error en connect");


   freeaddrinfo(info_servidor);
   log_info(logger, "## Conectado a Kernel Memory");
   return socket_fd;
}