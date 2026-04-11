#include <commons/config.h>
#include <commons/log.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "tcp_server.h"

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

	logger = log_create("kernel_memory.log", "KERNEL_MEMORY", false, log_level);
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

	(void)close(socket_servidor);
	log_destroy(logger);
	logger = NULL;
	config_destroy(config);
	config = NULL;
	return EXIT_SUCCESS;
}
