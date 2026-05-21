#include <utils/hello.h>
#include "swap.h"

// variables globales inicializadas para no cerrar nada antes de tiempo 
t_log* logger = NULL;
t_config_swap* config_swap = NULL;
int socket_memoria = -1;
int fd_swap = -1;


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

   
    // Validar que el tamaño total del swap sea múltiplo del tamaño de bloque
    if (config_swap->swap_file_size % config_swap->block_size != 0) 
    {
        fprintf(stderr, "Error: SWAP_FILE_SIZE debe ser múltiplo de BLOCK_SIZE\n");
        liberar_recursos(config);
        return EXIT_FAILURE;
    }

    // inicializa el archivo swap
    if (inicializar_archivo_swap() != 0) 
    {
        liberar_recursos(config);
        return EXIT_FAILURE;
    }

    // Conectar a Kernel Memory
    if (conectar_a_memoria() != 0) 
    {
        log_error(logger, "Error al conectar con Kernel Memory");
        liberar_recursos(config);
        return EXIT_FAILURE;
    }

    // enviar info inicial a Kernel Memory
    if (enviar_info_inicial_swap() != 0) 
    {
        log_error(logger, "No se pudo enviar la info inicial de SWAP");
        liberar_recursos(config);
        return EXIT_FAILURE;
    }
    
    int operacion_real;
    while (recv(socket_memoria, &operacion_real, sizeof(int), 0) > 0) 
    {
        switch (operacion_real) 
        {

            case OP_WRITE_BLOCK: {
                // recibir numero de bloque
                int numero_bloque;

                if (recv(socket_memoria, &numero_bloque, sizeof(int), MSG_WAITALL) <= 0) 
                {
                    log_error(logger, "Error recibiendo numero de bloque para escritura");
                    break;
                }

                int cantidad_bloques = config_swap->swap_file_size / config_swap->block_size;
                // valida que el número de bloque exista dentro del archivo swap
                if (numero_bloque < 0 || numero_bloque >= cantidad_bloques) 
                {
                    log_error(logger, "Numero de bloque invalido: %d", numero_bloque);
                    break;
                }

                void* buffer = malloc(config_swap->block_size);
                if (buffer == NULL) {
                    log_error(logger, "No se pudo reservar memoria para escribir el bloque %d", numero_bloque);
                    break;
                }

                if (recv(socket_memoria, buffer, config_swap->block_size, MSG_WAITALL) <= 0) 
                {
                    log_error(logger, "Error recibiendo contenido del bloque %d", numero_bloque);
                    free(buffer);
                    break;
                }

                int resultado = escribir_bloque(numero_bloque, buffer);

                // enviar resultado de la operación a Kernel Memory
                if (send(socket_memoria, &resultado, sizeof(int), 0) <= 0) 
                {
                    log_error(logger, "Error enviando resultado de escritura a Kernel Memory");
                    free(buffer);
                    break;
                }

                free(buffer);
                break;
            }

            case OP_READ_BLOCK: {
                int numero_bloque;

                // recibe el número de bloque a leer
                if (recv(socket_memoria, &numero_bloque, sizeof(int), MSG_WAITALL) <= 0) {
                    log_error(logger, "Error recibiendo numero de bloque para lectura");
                    break;
                }

                int cantidad_bloques = config_swap->swap_file_size / config_swap->block_size;
                // valida que el número de bloque exista dentro del archivo swap
                if (numero_bloque < 0 || numero_bloque >= cantidad_bloques) 
                {
                    log_error(logger, "Numero de bloque invalido: %d", numero_bloque);
                    break;
                }

                // lee el bloque desde el archivo swap
                void* buffer = leer_bloque(numero_bloque);
                if (buffer == NULL) {
                    log_error(logger, "Error leyendo el bloque %d", numero_bloque);
                    break;
                }

                
                // envía los bytes leídos a Kernel Memory
                if (send(socket_memoria, buffer, config_swap->block_size, 0) <= 0) {
                    log_error(logger, "Error enviando el bloque %d a Kernel Memory", numero_bloque);
                    free(buffer);
                    break;
                }

                free(buffer);
                break;
            }
            default:{
                log_error(logger, "Operación desconocida: %d", operacion_real);
                break;
            }
        }
    }

    liberar_recursos(config);
    return EXIT_SUCCESS;
}




//conexion de swap (cliente) a kernel memory (servior)
int conectar_a_memoria(){
    //new socket
    socket_memoria = socket(AF_INET, SOCK_STREAM, 0);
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

    if (resultado <= 0) 
    {
        log_error(logger, "Error enviando handshake a Kernel Memory");
        close(socket_memoria);
        return -1;
    }

    log_info(logger, "Handshake enviado a Kernel Memory: %d", operacion);

    return 0;
};


void* serializar_info_inicial_swap(int block_size, int swap_file_size, uint32_t* size_payload)
{
    // casteo las variables para asegurarme de que sean de 4 bytes
    uint32_t block_size_u = (uint32_t) block_size;
    uint32_t swap_file_size_u = (uint32_t) swap_file_size;
    
    // calculo el tamaño del payload (8 bytes)
    *size_payload = sizeof(uint32_t) * 2;
    // creo el buffer con el tamaño de payload
    void* buffer = malloc(*size_payload);
    int offset = 0;

    // copio el primer dato al buffer
    memcpy((char*)buffer + offset, &block_size_u, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    // copio el segundo dato al buffer
    memcpy((char*)buffer + offset, &swap_file_size_u, sizeof(uint32_t));

    return buffer;
}

int enviar_info_inicial_swap()
{
    uint32_t opcode = OP_INFO_SWAP;
    uint32_t size_payload;
    
    void* payload  = serializar_info_inicial_swap(config_swap->block_size, config_swap->swap_file_size, &size_payload);

    // Envían el mensaje y validan que se haya enviado

    if (send(socket_memoria, &opcode, sizeof(uint32_t), 0) <= 0) {
        free(payload);
        return -1;
    }

    if (send(socket_memoria, &size_payload, sizeof(uint32_t), 0) <= 0) {
        free(payload);
        return -1;
    }

    if (send(socket_memoria, payload, size_payload, 0) <= 0) {
        free(payload);
        return -1;
    }

    // libero memoria
    free(payload);
    log_info(logger, "Info inicial de SWAP enviada correctamente");
    return 0;
}

int inicializar_archivo_swap()
{
    // abre el archivo swap para lectura y escritura y si no existe lo crea
    fd_swap = open(config_swap->swap_file_path, O_RDWR | O_CREAT, 0644);

    if(fd_swap == -1)
    {
        log_error(logger, "No se pudo abrir o crear el archivo swap");
        return -1;
    }

    // ajusta el tamaño del archivo al valor configurado en SWAP_FILE_SIZE
    if (ftruncate(fd_swap, config_swap->swap_file_size) == -1)
    {
        log_error(logger, "No se pudo ajustar el tamaño del archivo swap");
        close(fd_swap);
        return -1;
    }

    log_info(logger, "Archivo swap inicializado correctamente. Path: %s - Tamaño: %d", config_swap->swap_file_path, config_swap->swap_file_size);

    return 0;
}

int escribir_bloque(int numero_bloque, void* datos)
{
    // calcula desde qué byte del archivo empieza ese bloque
    off_t offset = numero_bloque * config_swap->block_size;

    // mueve el puntero del archivo a la posición del bloque
    if (lseek(fd_swap, offset, SEEK_SET) == -1)
    {
        log_error(logger, "No se pudo posicionar el puntero en el bloque %d", numero_bloque);
        return -1;
    }

    // escribo en el archivo
    ssize_t bytes_escritos = write(fd_swap, datos, config_swap->block_size);

    // valida si se escribió correctamente todo el bloque
    if (bytes_escritos != config_swap->block_size)
    {
        log_error(logger, "Error escribiendo el bloque %d", numero_bloque);
        return -1;
    }

    // log obligatorio de escritura
    log_info(logger, "## Escritura del bloque: %d", numero_bloque);

    return 0;
}

void* leer_bloque(int numero_bloque)
{
    off_t offset = numero_bloque * config_swap->block_size;
    
    void* buffer = malloc(config_swap->block_size);
    if (buffer == NULL)
    {
        log_error(logger, "No se pudo reservar memoria para leer el bloque %d", numero_bloque);
        return NULL;
    }

    // mueve el puntero del archivo a la posición del bloque
    if (lseek(fd_swap, offset, SEEK_SET) == -1)
    {
        log_error(logger, "No se pudo posicionar el puntero en el bloque %d", numero_bloque);
        free(buffer);
        return NULL;
    }

    ssize_t bytes_leidos = read(fd_swap, buffer, config_swap->block_size);

    // valida si se leyo correctamente todo el bloque
    if (bytes_leidos != config_swap->block_size)
    {
        log_error(logger, "Error leyendo el bloque %d", numero_bloque);
        free(buffer);
        return NULL;
    }

    log_info(logger, "## Lectura del bloque: %d", numero_bloque);

    return buffer;
}


void liberar_recursos(t_config* config) {
    
    if (socket_memoria != -1) 
    {
        close(socket_memoria);
    }

    if (fd_swap != -1) 
    {
        close(fd_swap);
    }

    if (logger != NULL) 
    {
        log_destroy(logger);
    }

    if (config != NULL) 
    {
        config_destroy(config);
    }

    if (config_swap != NULL) 
    {
        free(config_swap->log_level);
        free(config_swap->swap_file_path);
        free(config_swap->ip_kernel_memory);
        free(config_swap->puerto_kernel_memory);
        free(config_swap);
    }
}