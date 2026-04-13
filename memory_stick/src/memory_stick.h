#ifndef MEMORY_STICK_H_
#define MEMORY_STICK_H_

#include <commons/config.h>
#include <commons/log.h>
#include <stdint.h>

extern t_config *config;
extern t_log *logger;
extern void *memoria_principal;
extern int socket_kernel_memory;
extern uint32_t memory_delay;
extern char *ip_kernel_memory;
extern char *puerto_kernel_memory;
extern char *puerto_escucha;

void validar_argumentos(int argc, char *argv[]);
void cargar_config(const char *config_path);
void inicializar_logger(void);
void reservar_memoria(const char *tamanio_str);
void conectar_a_kernel_memory(void);
void iniciar_servidor_cpu(void);
void *atender_cpu(void *arg);
void liberar_recursos(void);
void report_error(const char *mensaje);

#endif /* MEMORY_STICK_H_ */
