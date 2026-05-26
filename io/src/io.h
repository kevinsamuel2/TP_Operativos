#ifndef IO_H
#define IO_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <stdbool.h>

#include <commons/log.h>
#include <commons/config.h>

typedef struct {
    char* log_level;
    char* ip_kernel;
    char* puerto_kernel;
} t_config_io;

void liberar_recursos(void);

#endif // IO_H
