#ifndef CPU_H_
#define CPU_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
#include <stdint.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include <commons/log.h>
#include <commons/config.h>

#include <utils/handshakes.h>

typedef struct
{
    char* log_level;
    char* ip_kernel_scheduler;
    char* puerto_kernel_scheduler;
    char* ip_kernel_memory;
    char* puerto_kernel_memory;
    char* id_cpu;
} t_config_cpu;

typedef struct
{
    uint32_t pc;
    uint8_t ax;
    uint8_t bx;
    uint8_t cx;
    uint8_t dx;
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
    uint32_t si;
    uint32_t di;
} t_registros_cpu;

extern t_log* logger;
extern t_config_cpu* config_cpu;
extern int socket_kernel_scheduler;
extern int socket_kernel_memory;

int conectar_a_kernel_scheduler(void);
int conectar_a_kernel_memory(void);

void esperar_procesos_del_scheduler(t_registros_cpu* registros);
void liberar_recursos_cpu(void);

#endif