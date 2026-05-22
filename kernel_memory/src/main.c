#include <commons/config.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <stdint.h>
#include <pthread.h>
#include "../../utils/src/utils/hello.h"
#include <utils/handshakes.h>

static t_config *config;
static t_log *logger;
// Espacio libre mock fijo para el checkpoint 2
static int espacio_libre_mock = 4096;
static int swap_block_size = 0;
static int swap_file_size = 0;


// es una estructura que almacena las instrucciones de un proceso
typedef struct {
	int pid;
	t_list *instrucciones; // Lista con las instrucciones
} t_proceso;

static t_list *procesos_lista;

t_list* cargar_instrucciones_desde_archivo(const char *ruta_archivo) {
	t_list *instrucciones = list_create();
	FILE *archivo = fopen(ruta_archivo, "r");
	
	if (archivo == NULL) {
		log_error(logger, "No se pudo abrir el archivo de instrucciones: %s", ruta_archivo);
		return instrucciones;
	}
	
	char linea[256];
	while (fgets(linea, sizeof(linea), archivo) != NULL) {
		// esto es para eliminar el salto de linea y lineas vacías para evitar errores
		char *newline = strchr(linea, '\n');
		if (newline != NULL) {
			*newline = '\0';
		}

		if (strlen(linea) > 0) {
			char *instruccion = malloc(strlen(linea) + 1);
			strcpy(instruccion, linea);
			list_add(instrucciones, instruccion);
		}
	}
	fclose(archivo);
	return instrucciones;
}

t_proceso* buscar_proceso_por_pid(int pid) {
	for (int i = 0; i < list_size(procesos_lista); i++) {
		t_proceso *proc = (t_proceso*)list_get(procesos_lista, i);
		if (proc->pid == pid) {
			return proc;
		}
	}
	return NULL;
}

void crear_proceso(int pid, const char *path_instrucciones) {
	t_proceso *nuevo_proceso = malloc(sizeof(t_proceso));
	nuevo_proceso->pid = pid;
	
	// construye la ruta completa del archivo
	char *scripts_basepath = config_get_string_value(config, "SCRIPTS_BASEPATH");
	char ruta_completa[512];
	snprintf(ruta_completa, sizeof(ruta_completa), "%s/%s", scripts_basepath, path_instrucciones);
	
	nuevo_proceso->instrucciones = cargar_instrucciones_desde_archivo(ruta_completa);
	
	list_add(procesos_lista, nuevo_proceso);
	log_info(logger, "## PID: %d - Proceso Creado", pid);
}

char* obtener_instruccion(int pid, int pc) {
	t_proceso *proceso = buscar_proceso_por_pid(pid);
	if (proceso == NULL) {
		return NULL;
	}
	
	if (pc < 0 || pc >= list_size(proceso->instrucciones)) {
		return NULL;
	}
	
	char *instruccion = (char*)list_get(proceso->instrucciones, pc);
	log_info(logger, "## PID: %d - Obtener instrucción: %d - Instrucción: %s", pid, pc, instruccion);
	return instruccion;
}

// Checkpoint 2: devuelve espacio libre mock con un valor fijo hardcodeado
int obtener_espacio_libre_mock(void) 
{
    return espacio_libre_mock;
}

void* atender_cliente(void *arg)
{
	int socket_cliente = *((int*)arg);
	free(arg);

	int operacion;
	int bytes_recibidos = recv(socket_cliente, &operacion, sizeof(int), 0);
	if (bytes_recibidos <= 0) {
		log_error(logger, "No se pudo recibir el handshake del cliente");
		close(socket_cliente);
		return NULL;
	}

	log_info(logger, "[DEBUG] Handshake recibido: %d (CPU=%d, SWAP=%d, SCHEDULER=%d, STICK=%d)", 
		operacion, OP_HANDSHAKE_CPU, OP_HANDSHAKE_SWAP, OP_HANDSHAKE_SCHEDULER, OP_HANDSHAKE_STICK);

	switch (operacion) {
	case OP_HANDSHAKE_CPU:
		log_info(logger, "## CPU Conectada");
		break;
	case OP_HANDSHAKE_SWAP:
		log_info(logger, "## SWAP Conectado");
		break;
	case OP_HANDSHAKE_SCHEDULER:
		log_info(logger, "## Kernel Scheduler Conectado - FD del socket: %d", socket_cliente);
		break;
	case OP_HANDSHAKE_STICK:
		log_info(logger, "## Memory Stick Conectado");
		break;
	default:
		log_error(logger, "Handshake desconocido (operación %d)", operacion);
		break;
	}

	int operacion_real;
	while (recv(socket_cliente, &operacion_real, sizeof(int), 0) > 0) {
		switch (operacion_real) {
		case OP_CREATE_PROCESS: {
			// se reciben todos los datos del proceso
			int pid;
			if (recv(socket_cliente, &pid, sizeof(int), 0) <= 0) break;
			
			int path_len;
			if (recv(socket_cliente, &path_len, sizeof(int), 0) <= 0) break;
			
			char *path = malloc(path_len + 1);
			if (recv(socket_cliente, path, path_len, 0) <= 0) {
				free(path);
				break;
			}
			path[path_len] = '\0';

			crear_proceso(pid, path);
			free(path);
			
			// manda confirmacion de proceso creado
			int respuesta = 1;
			send(socket_cliente, &respuesta, sizeof(int), 0);
			break;
		}
		case OP_GET_INSTRUCTION: {
			// se reciben los datos del proceso para obtener la instruccion
			int pid;
			if (recv(socket_cliente, &pid, sizeof(int), 0) <= 0) break;
			
			int pc;
			if (recv(socket_cliente, &pc, sizeof(int), 0) <= 0) break;
			
			char *instruccion = obtener_instruccion(pid, pc);
			
			if (instruccion == NULL) {
				// notifica que hubo un  error
				int len = -1;
				send(socket_cliente, &len, sizeof(int), 0);
			} else {
				int len = strlen(instruccion);
				send(socket_cliente, &len, sizeof(int), 0);
				// se manda la instruccion
				send(socket_cliente, instruccion, len, 0);
			}
			break;
		}
		case OP_GET_FREE_SPACE: {
			int espacio = obtener_espacio_libre_mock();
			send(socket_cliente, &espacio, sizeof(int), 0);
			log_info(logger, "## Espacio libre mock enviado: %d", espacio);
			break;
		}
		case OP_INFO_SWAP: {

			// guarda el tamaño del payload
			uint32_t size_payload;

			// recibe el tamaño del payload desde SWAP
			if (recv(socket_cliente, &size_payload, sizeof(uint32_t), MSG_WAITALL) <= 0) {
				log_error(logger, "Error recibiendo size_payload de SWAP");
				break;
			}

			// reserva memoria para guardar el payload recibido
			void* buffer = malloc(size_payload);
			if (buffer == NULL) {
				log_error(logger, "No se pudo reservar memoria para recibir info de SWAP");
				break;
			}

    		// recibe el payload completo
			if (recv(socket_cliente, buffer, size_payload, MSG_WAITALL) <= 0) {
				log_error(logger, "Error recibiendo payload de SWAP");
				free(buffer);
				break;
			}

			uint32_t block_size_recibido;
			uint32_t swap_file_size_recibido;
			int offset = 0;

			// copia el primer dato del buffer (block_size=
			memcpy(&block_size_recibido, (char*)buffer + offset, sizeof(uint32_t));
			offset += sizeof(uint32_t);

			// copia el segundo dato del buffer (swap_file_size)
			memcpy(&swap_file_size_recibido, (char*)buffer + offset, sizeof(uint32_t));

			swap_block_size = (int) block_size_recibido;
			swap_file_size = (int) swap_file_size_recibido;

			log_info(logger, "SWAP informó BLOCK_SIZE=%d y SWAP_FILE_SIZE=%d",swap_block_size, swap_file_size);

			free(buffer);
			break;
		}
		case OP_READ_MEMORY_MOCK: {
		int pid;
		int direccion_logica;
		int tamanio;

		if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;
		if (recv(socket_cliente, &direccion_logica, sizeof(int), MSG_WAITALL) <= 0) break;
		if (recv(socket_cliente, &tamanio, sizeof(int), MSG_WAITALL) <= 0) break;

		int respuesta = 1; // OK
		send(socket_cliente, &respuesta, sizeof(int), 0);

		log_info(logger,
			"## PID: %d - Lectura mock - Dir. Lógica: %d - Tamaño: %d - OK",
			pid,
			direccion_logica,
			tamanio
		);

		break;
	}

	case OP_WRITE_MEMORY_MOCK: {
		int pid;
		int direccion_logica;
		int tamanio;

		if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;
		if (recv(socket_cliente, &direccion_logica, sizeof(int), MSG_WAITALL) <= 0) break;
		if (recv(socket_cliente, &tamanio, sizeof(int), MSG_WAITALL) <= 0) break;

		char* buffer = malloc(tamanio);
		if (buffer == NULL) {
			int respuesta = 0;
			send(socket_cliente, &respuesta, sizeof(int), 0);
			break;
		}

		if (recv(socket_cliente, buffer, tamanio, MSG_WAITALL) <= 0) {
			free(buffer);
			break;
		}

		free(buffer);

		int respuesta = 1; // OK
		send(socket_cliente, &respuesta, sizeof(int), 0);

		log_info(logger,
			"## PID: %d - Escritura mock - Dir. Lógica: %d - Tamaño: %d - OK",
			pid,
			direccion_logica,
			tamanio
		);

		break;
	}
		default:
			log_error(logger, "Operación desconocida: %d", operacion_real);
			break;
		}
	}
	close(socket_cliente);
	return NULL;
}


int main(int argc, char *argv[])
{
	if (argc != 2) {
		fprintf(stderr, "Uso: %s [Archivo Config]\n", argc > 0 ? argv[0] : "kernel_memory");
		return EXIT_FAILURE;
	}

	config = config_create(argv[1]);
	if (config == NULL) {
		fprintf(stderr, "No se pudo abrir el archivo de configuración: %s\n", argv[1]);
		return EXIT_FAILURE;
	}

	char *log_level_str = config_get_string_value(config, "LOG_LEVEL");
	t_log_level log_level = LOG_LEVEL_INFO;
	if (log_level_str != NULL) {
		log_level = log_level_from_string(log_level_str);
	}

	logger = log_create("kernel_memory.log", "KERNEL_MEMORY", true, log_level);
	if (logger == NULL) {
		fprintf(stderr, "No se pudo crear el logger\n");
		config_destroy(config);
		config = NULL;
		return EXIT_FAILURE;
	}

	// inicializa la lista de procesos
	procesos_lista = list_create();

	char *puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
	if (puerto_escucha == NULL) {
		log_error(logger, "Falta la clave PUERTO_ESCUCHA en el archivo de configuración");
		log_destroy(logger);
		logger = NULL;
		config_destroy(config);
		config = NULL;
		return EXIT_FAILURE;
	}

	int socket_servidor = tcp_iniciar_servidor(puerto_escucha);
	if (socket_servidor < 0) {
		log_error(logger, "No se pudo iniciar el servidor TCP en el puerto %s: %s",
				puerto_escucha, strerror(errno));
		log_destroy(logger);
		logger = NULL;
		config_destroy(config);
		config = NULL;
		return EXIT_FAILURE;
	}

	log_info(logger, "Kernel Memory escuchando conexiones en el puerto %s", puerto_escucha);

	// Bucle principal de aceptación de conexiones
	while(1) {
		int socket_cliente = tcp_esperar_cliente(socket_servidor);
		if (socket_cliente < 0) {
			log_error(logger, "Error al aceptar la conexión de un cliente");
			continue;
		}

		// Crea un thread para manejar al cliente
		pthread_t thread;
		int *ptr_fd = malloc(sizeof(int));
		if (ptr_fd == NULL) {
			log_error(logger, "Error al reservar memoria para el hilo del cliente");
			close(socket_cliente);
			continue;
		}

		switch (operacion) {
		case OP_HANDSHAKE_CPU:
			log_info(logger, "## CPU Conectada");
			break;
		case OP_HANDSHAKE_SWAP:
			log_info(logger, "## SWAP Conectado");
			break;
		case OP_HANDSHAKE_SCHEDULER:
			log_info(logger, "## Kernel Scheduler Conectado - FD del socket: %d", socket_cliente);
			break;
		case OP_HANDSHAKE_STICK:
			log_info(logger, "## Memory Stick Conectado");
			break;
		default:
			log_error(logger, "Handshake desconocido (operación %d)", operacion);
			break;
		}

		int operacion_real;
		while (recv(socket_cliente, &operacion_real, sizeof(int), 0) > 0) {
			switch (operacion_real) {
			case OP_CREATE_PROCESS: {
				// se reciben todos los datos del proceso
				int pid;
				if (recv(socket_cliente, &pid, sizeof(int), 0) <= 0) break;
				
				int path_len;
				if (recv(socket_cliente, &path_len, sizeof(int), 0) <= 0) break;
				
				char *path = malloc(path_len + 1);
				if (recv(socket_cliente, path, path_len, 0) <= 0) {
					free(path);
					break;
				}
				path[path_len] = '\0';

				crear_proceso(pid, path);
				free(path);
				
				// manda confirmacion de proceso creado
				int respuesta = 1;
				send(socket_cliente, &respuesta, sizeof(int), 0);
				break;
			}
			case OP_GET_INSTRUCTION: {
				// se reciben los datos del proceso para obtener la instruccion
				int pid;
				if (recv(socket_cliente, &pid, sizeof(int), 0) <= 0) break;
				
				int pc;
				if (recv(socket_cliente, &pc, sizeof(int), 0) <= 0) break;
				
				char *instruccion = obtener_instruccion(pid, pc);
				
				if (instruccion == NULL) {
					// notifica que hubo un  error
					int len = -1;
					send(socket_cliente, &len, sizeof(int), 0);
				} else {
					int len = strlen(instruccion);
					send(socket_cliente, &len, sizeof(int), 0);
					// se manda la instruccion
					send(socket_cliente, instruccion, len, 0);
				}
				break;
			}
			case OP_GET_FREE_SPACE: {
				int espacio = obtener_espacio_libre_mock();
				send(socket_cliente, &espacio, sizeof(int), 0);
				log_info(logger, "## Espacio libre mock enviado: %d", espacio);
				break;
			}
			case OP_INFO_SWAP: {

				// guarda el tamaño del payload
				uint32_t size_payload;

				// recibe el tamaño del payload desde SWAP
				if (recv(socket_cliente, &size_payload, sizeof(uint32_t), MSG_WAITALL) <= 0) {
					log_error(logger, "Error recibiendo size_payload de SWAP");
					break;
				}

				// reserva memoria para guardar el payload recibido
				void* buffer = malloc(size_payload);
				if (buffer == NULL) {
					log_error(logger, "No se pudo reservar memoria para recibir info de SWAP");
					break;
				}

    			// recibe el payload completo
				if (recv(socket_cliente, buffer, size_payload, MSG_WAITALL) <= 0) {
					log_error(logger, "Error recibiendo payload de SWAP");
					free(buffer);
					break;
				}

				uint32_t block_size_recibido;
				uint32_t swap_file_size_recibido;
				int offset = 0;

				// copia el primer dato del buffer (block_size=
				memcpy(&block_size_recibido, (char*)buffer + offset, sizeof(uint32_t));
				offset += sizeof(uint32_t);

				// copia el segundo dato del buffer (swap_file_size)
				memcpy(&swap_file_size_recibido, (char*)buffer + offset, sizeof(uint32_t));

				swap_block_size = (int) block_size_recibido;
				swap_file_size = (int) swap_file_size_recibido;

				log_info(logger, "SWAP informó BLOCK_SIZE=%d y SWAP_FILE_SIZE=%d",swap_block_size, swap_file_size);

				free(buffer);
				break;
			}
			default:
				log_error(logger, "Operación desconocida: %d", operacion_real);
				break;
			}
		}

		close(socket_cliente);
		*ptr_fd = socket_cliente;
		if (pthread_create(&thread, NULL, atender_cliente, ptr_fd) != 0) {
			log_error(logger, "Error creando hilo para cliente");
			close(socket_cliente);
			free(ptr_fd);
			continue;
		}

		// Detach del thread para que libere recursos automáticamente
		pthread_detach(thread);
	}

	(void)close(socket_servidor);
	
	// hace la limpieza de memoria
	for (int i = 0; i < list_size(procesos_lista); i++) {
		t_proceso *proc = (t_proceso*)list_get(procesos_lista, i);
		for (int j = 0; j < list_size(proc->instrucciones); j++) {
			free(list_get(proc->instrucciones, j));
		}
		list_clean(proc->instrucciones);
		free(proc);
	}
	list_destroy(procesos_lista);
	
	log_destroy(logger);
	logger = NULL;
	config_destroy(config);
	config = NULL;
	return EXIT_SUCCESS;
}