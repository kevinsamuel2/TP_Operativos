#ifndef SWAP_H_
#define SWAP_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/handshakes.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdbool.h>

#define SWAP_RESULT_OK 0
#define SWAP_RESULT_ERROR -1



// PROTOTIPOS 
bool bloque_valido(int numero_bloque);
bool recv_all(int socket, void* buffer, size_t size);
bool send_all(int socket, const void* buffer, size_t size);

// estructura con los datos leídos desde el archivo de configuración de SWAPs 
typedef struct 
{
    char* log_level;
    char* swap_file_path;
    char* ip_kernel_memory;
    char* puerto_kernel_memory;
    int swap_file_size;
    int block_size;
}t_config_swap;

extern t_log* logger;
extern t_config_swap* config_swap;
extern int socket_memoria;
extern int fd_swap;

int conectar_a_memoria();
void* serializar_info_inicial_swap(int block_size, int swap_file_size, uint32_t* size_payload);
int enviar_info_inicial_swap();
int inicializar_archivo_swap();
int escribir_bloque(int numero_bloque, void* datos);
void* leer_bloque(int numero_bloque);
void liberar_recursos(t_config* config);

#endif