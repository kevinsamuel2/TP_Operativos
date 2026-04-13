#ifndef CPU_H_
#define CPU_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

extern t_log* logger;
extern t_config_cpu* config_cpu;

int conectar_a_kernel_scheduler(void);
int conectar_a_kernel_memory(void);

#endif