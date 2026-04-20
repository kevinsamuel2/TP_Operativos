#include <commons/config.h>
#include <commons/log.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include "../../utils/src/utils/hello.h"
#include <utils/handshakes.h>

static t_config *config;
static t_log *logger;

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

	
	while(1)
	{
		int socket_cliente = tcp_esperar_cliente(socket_servidor);
		// Valida que la aceptacion de cliente haya sido exitosa
		if (socket_cliente < 0)
		{
			log_error(logger, "Error al aceptar la conexión de un cliente");
			continue;
		}

		int operacion;
		int bytes_recibidos = recv(socket_cliente, &operacion, sizeof(int), 0);
		if (bytes_recibidos <= 0)
		{
			log_error(logger, "No se pudo recibir el handshake del cliente");
			close(socket_cliente);
		continue;
		}
		switch (operacion) {
		case OP_HANDSHAKE_CPU:
			log_info(logger, "Se conectó CPU a Kernel Memory");
			break;
		case OP_HANDSHAKE_SWAP:
			log_info(logger, "Se conectó Swap a Kernel Memory");
			break;
		case OP_HANDSHAKE_SCHEDULER:
			log_info(logger, "Se conectó Kernel Scheduler a Kernel Memory");
			break;
		case OP_HANDSHAKE_STICK:
			log_info(logger, "Se conectó Memory Stick a Kernel Memory");
			break;
		default:
			log_error(logger, "Handshake desconocido (operación %d)", operacion);
			break;
		}

		close(socket_cliente);
	}
	


	(void)close(socket_servidor);
	log_destroy(logger);
	logger = NULL;
	config_destroy(config);
	config = NULL;
	return EXIT_SUCCESS;
}