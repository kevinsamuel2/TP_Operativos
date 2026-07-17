#ifndef MEMORY_STICK_H_
#define MEMORY_STICK_H_

#include <commons/config.h>
#include <commons/log.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>

#define OP_ESCRITURA 1
#define OP_LECTURA 2
#define RESPUESTA_OK 0
#define RESPUESTA_ERROR 1
//#define OP_HANDSHAKE_MEMORY_STICK 4

extern t_config *config;
extern t_log *logger;
extern void *memoria_principal;
extern uint32_t tamanio_memoria;
extern int socket_kernel_memory;
extern uint32_t memory_delay;
extern char *ip_kernel_memory;
extern char *puerto_kernel_memory;
extern char *puerto_escucha;
extern char *ip_memory_stick;
extern volatile sig_atomic_t debe_salir;
extern int servidor_fd;
extern pthread_mutex_t mutex_kernel_memory;
extern pthread_cond_t cond_kernel_memory;
extern volatile int kernel_memory_conectado;
extern pthread_t thread_kernel_memory_global;

void validar_argumentos(int argc, char *argv[]);
void cargar_config(const char *config_path);
void inicializar_logger(void);
void reservar_memoria(const char *tamanio_str);
void conectar_a_kernel_memory(void);
void enviar_handshake_kernel_memory(void);
void iniciar_atencion_kernel_memory(void);
void iniciar_servidor_cpu(void);
void *atender_kernel_memory(void *arg);
void *atender_cpu(void *arg);
int recibir_todo(int socket, void *buffer, size_t tamanio);
int enviar_todo(int socket, const void *buffer, size_t tamanio);
int atender_operaciones_memoria(int socket, const char *origen);
int atender_escritura(int socket);
int atender_lectura(int socket);
void liberar_recursos(void);
void report_error(const char *mensaje);
void manejador_senial(int sig);
void configurar_manejadores_seniales(void);

#endif /* MEMORY_STICK_H_ */
