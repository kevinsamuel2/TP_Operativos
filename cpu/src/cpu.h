#ifndef CPU_H_
#define CPU_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <commons/log.h>
#include <commons/config.h>

// Variable global para futuro logger
extern t_log* logger;

// Stubs de conexiones para seguir implementando después
int conectar_a_kernel_scheduler(void);
int conectar_a_kernel_memory(void);

#endif