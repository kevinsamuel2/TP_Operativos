#include <utils/hello.h>
#include "swap.h"

// variables 
t_log* logger;



int main(int argc, char* argv[]) {

    //validar cantidad de argumentos que espera
    if(argc !=2 )
    {
        fprintf(stderr, "Uso: %s [Archivo Config]\n", argv[0]);
        return EXIT_FAILURE;
    }
    
    // dentro de config_path esta la ruta swap.config ya que es la que entra como seunda pos del argv
    
    char* config_path = argv[1];    

    // obtiene y carga la configuracion detallada en swap.config
    t_config* config = config_create(config_path);    
    
    if(config == NULL)
    {
        fprintf(stderr, "Error al cargar el archivo de configuración: %s\n", config_path);
        return EXIT_FAILURE;
    }
    
    //Obtiene los datos del config 
    // strings devuleven palabras/ruta
    char* log_level = config_get_string_value(config, "LOG_LEVEL");
    char* swap_file_path = config_get_string_value(config, "SWAP_FILE_PATH");

    // int devuelven numeros 
    int swap_file_size = config_get_int_value(config, "SWAP_FILE_SIZE");
    int block_size = config_get_int_value(config, "BLOCK_SIZE");
    
    printf("LOG_LEVEL: %s\n", log_level);
    printf("SWAP_FILE_PATH: %s\n", swap_file_path);
    printf("SWAP_FILE_SIZE: %d\n", swap_file_size);
    printf("BLOCK_SIZE: %d\n", block_size);

    //validacion de que la divicion de bloques de resto 0 si no da 0 esta mal armado el config 
    //divide el tamaño del swap por la cant d bloques
    if (swap_file_size % block_size != 0) {
    fprintf(stderr, "Error: SWAP_FILE_SIZE debe ser múltiplo de BLOCK_SIZE\n");
    config_destroy(config);
    return EXIT_FAILURE;
}

    
    config_destroy(config);
    return 0;
}


//conexion de swap (cliente) a kernel memory (servior)
int conectar_a_memoria(){
    //new socket
    return 0;
};
