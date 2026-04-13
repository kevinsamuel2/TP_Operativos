#include <utils/hello.h>
#include "swap.h"

// variables 
t_log* logger;
t_config_swap* config_swap;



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

    //reservo memoria del tamaño del struct
    config_swap = malloc(sizeof(t_config_swap));

    //Obtiene los datos del config 
    config_swap->log_level = strdup(config_get_string_value(config, "LOG_LEVEL"));
    config_swap->swap_file_path = strdup(config_get_string_value(config, "SWAP_FILE_PATH"));
    config_swap->ip_kernel_memory = strdup(config_get_string_value(config, "IP_KERNEL_MEMORY"));
    config_swap->puerto_kernel_memory = strdup(config_get_string_value(config, "PUERTO_KERNEL_MEMORY"));
    config_swap->swap_file_size = config_get_int_value(config, "SWAP_FILE_SIZE");
    config_swap->block_size = config_get_int_value(config, "BLOCK_SIZE");
    
    

    // CReacion del logger para futuros mensajes
    logger = log_create("swap.log", "SWAP", true, log_level_from_string(config_swap->log_level));

   
    //validacion de que la divicion de bloques de resto 0 si no da 0 esta mal armado el config 
    //divide el tamaño del swap por la cant de bloques
    if (config_swap->swap_file_size % config_swap->block_size != 0) 
    {
        fprintf(stderr, "Error: SWAP_FILE_SIZE debe ser múltiplo de BLOCK_SIZE\n");
        config_destroy(config);
        return EXIT_FAILURE;
    }

      // Conectar a Kernel Memory
    if (conectar_a_memoria() != 0) {
        log_error(logger, "Error al conectar con Kernel Memory");
        return EXIT_FAILURE;
    }

}



//conexion de swap (cliente) a kernel memory (servior)
int conectar_a_memoria(){
    //new socket
    int socket_memoria = socket(AF_INET, SOCK_STREAM, 0);
    //Validar socket_memoria si es -1 tirar error
    if(socket_memoria == -1)
    {
        return -1;
    }

    //Configurar direccion
    struct sockaddr_in direccion_memoria;
    // pone 0 en los campos para que no haya basura en estos (evita confusiones)
    memset(&direccion_memoria, 0, sizeof(direccion_memoria));
    direccion_memoria.sin_family = AF_INET;  // sin_family es donde se guarda el tipo de red
    direccion_memoria.sin_port = htons(atoi(config_swap->puerto_kernel_memory));

    //valida que la ip este bien escrita y la guarda en la estructura de dirección
    if (inet_pton(AF_INET, config_swap->ip_kernel_memory, &direccion_memoria.sin_addr) <= 0) 
    {
        close(socket_memoria);
        return -1;
    }
   

    // conectar con kernel memory
    if (connect(socket_memoria, (struct sockaddr*)&direccion_memoria, sizeof(direccion_memoria)) == -1)  // paramentros 1: es el socket creado , 2: direccion del servidor con tipo de dato casteado, 3: tamaño que tiene que leer
    { 
        close(socket_memoria);
        return -1;
    }

     // Log de conexión exitosa
    log_info(logger, "## Conectado a Kernel Memory");

    int operacion = OP_HANDSHAKE_SWAP;
    int resultado = send(socket_memoria, &operacion, sizeof(int), 0);

    if (resultado <= 0) {
        log_error(logger, "Error enviando handshake a Kernel Memory");
        close(socket_memoria);
        return -1;
    }

    log_info(logger, "Handshake enviado a Kernel Memory: %d", operacion);


    // Cerrar socket (no se usa más en este checkpoint)
    close(socket_memoria);

    return 0;
};
