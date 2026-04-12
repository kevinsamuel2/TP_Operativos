#include "cpu.h"

// Variable global
t_log* logger;

int main(int argc, char* argv[]) {

    // Validar cantidad de argumentos que espera CPU
    // argv[0] = nombre del programa
    // argv[1] = archivo de configuración
    // argv[2] = identificador de CPU
    if (argc != 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Identificador]\n", argv[0]);
        return EXIT_FAILURE;
    }

    // Guardamos los argumentos recibidos
    char* config_path = argv[1];
    char* id_cpu = argv[2];

    // Cargar archivo de configuración
    t_config* config = config_create(config_path);

    if (config == NULL) {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        return EXIT_FAILURE;
    }

    // Obtener datos del config
    char* log_level = config_get_string_value(config, "LOG_LEVEL");

    // Mostrar valores para verificar que se leyó bien
    printf("=== INICIANDO MODULO CPU ===\n");
    printf("Archivo de configuración: %s\n", config_path);
    printf("Identificador CPU: %s\n", id_cpu);
    printf("LOG_LEVEL: %s\n", log_level);

    // Por ahora dejamos preparadas las futuras conexiones
    printf("CPU lista para iniciar conexiones con Kernel Scheduler y Kernel Memory\n");

    // Liberamos config
    config_destroy(config);

    return EXIT_SUCCESS;
}

// Conexion de CPU (cliente) a Kernel Scheduler (servidor)
int conectar_a_kernel_scheduler(void) {
    // TODO: crear socket y conectar
    return 0;
}

// Conexion de CPU (cliente) a Kernel Memory (servidor)
int conectar_a_kernel_memory(void) {
    // TODO: crear socket y conectar
    return 0;
}