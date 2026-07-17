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
#include <stdbool.h>
#include "../../utils/src/utils/hello.h"
#include <utils/handshakes.h>


static t_config *config;
static t_log *logger;
static int swap_block_size = 0;
static int swap_file_size = 0;
static int socket_swap = -1;
static pthread_mutex_t mutex_swap = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t mutex_memoria = PTHREAD_MUTEX_INITIALIZER; // mutex para region critica de manejo de segmentos
static uint32_t memoria_total = 0;
static int socket_scheduler = -1;
static pthread_mutex_t mutex_scheduler = PTHREAD_MUTEX_INITIALIZER;


static t_list *bloques_swap_libres = NULL;
static pthread_mutex_t mutex_admin_swap = PTHREAD_MUTEX_INITIALIZER;


#define HUECO_NO_ENCONTRADO -1
#define HUECO_ERROR_CONFIG -2

#define STICK_OP_ESCRITURA 1
#define STICK_OP_LECTURA 2
#define STICK_RESPUESTA_OK 0

void registrar_scheduler(int socket_cliente);
void avisar_scheduler(int operacion);
void eliminar_memory_stick_por_socket(int socket_stick);
void monitorear_desconexion_memory_stick(int socket_stick);
void registrar_swap(int socket_cliente);
int escribir_bloque_en_swap(int numero_bloque, void* datos);
int leer_bloque_de_swap(int numero_bloque, void* buffer_destino);
int recibir_info_swap(int socket_cliente);
void inicializar_bloques_swap_libres(void);
int cantidad_bloques_swap_libres(void);
t_list* reservar_bloques_swap(int cantidad);
void liberar_bloques_swap(t_list *bloques);
int calcular_bloques_necesarios(uint32_t tamanio_segmento);
int leer_memoria(int pid, uint32_t dir_fisica, uint32_t tamanio, void *buffer_destino);
int escribir_memoria(int pid, uint32_t dir_fisica, uint32_t tamanio, void *buffer_origen);
int finalizar_proceso_memoria(int pid);



typedef struct {
     uint32_t pc;
     uint8_t ax;
     uint8_t bx;
     uint8_t cx;
     uint8_t dx;
     uint32_t eax;
     uint32_t ebx;
     uint32_t ecx;
     uint32_t edx;
     uint32_t si;
     uint32_t di;
} t_registros_proceso;

// es una estructura que almacena las instrucciones de un proceso
typedef struct {
     int pid;
     t_list *instrucciones;
     t_list *tabla_segmentos;
     t_list *segmentos_suspendidos;
     bool suspendido;
     t_registros_proceso registros;
} t_proceso;

static t_list *procesos_lista;

// es una estructura que guarda los segmentos de un proceso
typedef struct {
	int id_segmento;
	uint32_t base;
	uint32_t limite;
} t_segmento;

// estructura de segmento suspendido
typedef struct {
	int id_segmento;
	uint32_t base_original;
	uint32_t tamanio;
	t_list *bloques_swap;
} t_segmento_suspendido;

// estructura para guarda un espacio libre de memoria principal.
typedef struct {
	uint32_t base;
	uint32_t tamanio;
} t_hueco_libre;
static t_list *huecos_libres;

// un Memory Stick conectado al Kernel Memory.
typedef struct {
	int socket;
	uint32_t base_global;
	uint32_t tamanio;
	char *ip;
	char *puerto;
	pthread_mutex_t mutex_socket;
} t_memory_stick_conectado;
static t_list *memory_sticks;

typedef struct {
    t_memory_stick_conectado *stick;
    uint32_t offset_en_stick;
    uint32_t tamanio_a_transferir;
} t_rango_stick;


t_segmento_suspendido* preparar_segmento_para_swap(t_segmento *segmento);
void destruir_segmento_suspendido(void *segmento_suspendido_void);
int preparar_suspension_proceso(int pid);
int preparar_desuspension_proceso(int pid);
int copiar_segmento_a_swap(int pid, t_segmento_suspendido *segmento_suspendido);
int copiar_segmento_desde_swap(int pid, t_segmento_suspendido *segmento_suspendido, uint32_t base_destino);

t_list* mapear_direccion_a_sticks(uint32_t dir_fisica, uint32_t tamanio);
int leer_desde_sticks(t_list *rangos, void *buffer_destino, uint32_t tamanio_total);
int escribir_en_sticks(t_list *rangos, void *buffer_origen, uint32_t tamanio_total);
void liberar_rangos_sticks(t_list *rangos);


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
bool hueco_ordenado_por_base(void *a, void *b) // función para ordenar los huecos libres por dirección base.
{
	t_hueco_libre *h1 = (t_hueco_libre *)a;
	t_hueco_libre *h2 = (t_hueco_libre *)b;

	return h1->base < h2->base;
}
bool segmento_ordenado_por_base(void *a, void *b)
{
	t_segmento *s1 = (t_segmento *)a;
	t_segmento *s2 = (t_segmento *)b;

	return s1->base < s2->base;
}
void consolidar_huecos_libres(void) // función para unir huecos libres que estan separados.
{
	list_sort(huecos_libres, hueco_ordenado_por_base);

	int i = 0;

	while (i < list_size(huecos_libres) - 1) {
		t_hueco_libre *actual = list_get(huecos_libres, i);
		t_hueco_libre *siguiente = list_get(huecos_libres, i + 1);

		if (actual->base + actual->tamanio == siguiente->base) {
			actual->tamanio += siguiente->tamanio;
			list_remove(huecos_libres, i + 1);
			free(siguiente);
		} else {
			i++;
		}
	}
}

void agregar_hueco_libre(uint32_t base, uint32_t tamanio)
{
	t_hueco_libre *hueco = malloc(sizeof(t_hueco_libre));

	if (hueco == NULL) {
		log_error(logger, "No se pudo reservar memoria para hueco libre");
		return;
	}

	hueco->base = base;
	hueco->tamanio = tamanio;

	list_add(huecos_libres, hueco);
	consolidar_huecos_libres();
}
void limpiar_huecos_libres(void)
{
	while (list_size(huecos_libres) > 0) {
		t_hueco_libre *hueco = list_remove(huecos_libres, 0);
		free(hueco);
	}
}

uint32_t obtener_espacio_libre_real(void)
{
	uint32_t total = 0;

	pthread_mutex_lock(&mutex_memoria);

	for (int i = 0; i < list_size(huecos_libres); i++) {
		t_hueco_libre *hueco = list_get(huecos_libres, i);
		total += hueco->tamanio;
	}

	pthread_mutex_unlock(&mutex_memoria);

	return total;
}

// Guarda su socket, base global y tamaño en la lista memory_sticks
// Agrega la memoria que aporta como hueco libre disponible
// Actualiza memoria_total para que el próximo stick arranque despues
static int recibir_string_cliente(int socket_cliente, char **texto_out)
{
	int longitud = 0;

	if (recv(socket_cliente, &longitud, sizeof(int), MSG_WAITALL) <= 0 || longitud < 0) {
		return -1;
	}

	char *buffer = malloc((size_t)longitud + 1);
	if (buffer == NULL) {
		return -1;
	}

	if (longitud > 0 && recv(socket_cliente, buffer, (size_t)longitud, MSG_WAITALL) <= 0) {
		free(buffer);
		return -1;
	}

	buffer[longitud] = '\0';
	*texto_out = buffer;
	return 0;
}

static void enviar_string_cliente(int socket_cliente, const char *texto)
{
	int longitud = (int)strlen(texto);
	send(socket_cliente, &longitud, sizeof(int), 0);
	send(socket_cliente, texto, (size_t)longitud, 0);
}

static int enviar_info_memory_sticks(int socket_cliente)
{
	int resultado = MEM_RESULT_OK;
	uint32_t cantidad_sticks = 0;

	pthread_mutex_lock(&mutex_memoria);
	cantidad_sticks = (uint32_t)list_size(memory_sticks);
	pthread_mutex_unlock(&mutex_memoria);

	send(socket_cliente, &resultado, sizeof(int), 0);
	send(socket_cliente, &cantidad_sticks, sizeof(uint32_t), 0);

	pthread_mutex_lock(&mutex_memoria);

	for (int i = 0; i < list_size(memory_sticks); i++) {
		t_memory_stick_conectado *stick = list_get(memory_sticks, i);

		send(socket_cliente, &stick->base_global, sizeof(uint32_t), 0);
		send(socket_cliente, &stick->tamanio, sizeof(uint32_t), 0);
		
		// Validar que IP y puerto fueron configurados correctamente
		if (stick->ip == NULL || stick->puerto == NULL) {
			log_error(logger, "Memory Stick en índice %d tiene IP o puerto NULL. Posible error interno.", i);
			close(socket_cliente);
			return MEM_RESULT_ERROR;
		}
		
		enviar_string_cliente(socket_cliente, stick->ip);
		enviar_string_cliente(socket_cliente, stick->puerto);
	}

	pthread_mutex_unlock(&mutex_memoria);

	return MEM_RESULT_OK;
}

bool registrar_memory_stick(int socket_cliente, uint32_t tamanio_stick, const char *ip, const char *puerto)
{
	if (tamanio_stick == 0) {
		log_error(logger, "Memory Stick con tamaño inválido: 0");
		close(socket_cliente);
		return false;
	}

	if (ip == NULL || puerto == NULL) {
		log_error(logger, "Memory Stick sin IP o puerto de escucha");
		close(socket_cliente);
		return false;
	}

	t_memory_stick_conectado *stick = malloc(sizeof(t_memory_stick_conectado));

	if (stick == NULL) {
		log_error(logger, "No se pudo reservar memoria para Memory Stick");
		close(socket_cliente);
		return false;
	}

	stick->ip = strdup(ip);
	stick->puerto = strdup(puerto);

	if (stick->ip == NULL || stick->puerto == NULL) {
		free(stick->ip);
		free(stick->puerto);
		free(stick);
		close(socket_cliente);
		return false;
	}

	pthread_mutex_init(&stick->mutex_socket, NULL);

	pthread_mutex_lock(&mutex_memoria);

	if (UINT32_MAX - memoria_total < tamanio_stick) {
		pthread_mutex_unlock(&mutex_memoria);
		pthread_mutex_destroy(&stick->mutex_socket);
		free(stick);
		close(socket_cliente);
		log_error(logger, "Overflow al agregar Memory Stick. Memoria actual: %u - Tamaño stick: %u",
				memoria_total, tamanio_stick);
		return false;
	}

	stick->socket = socket_cliente;
	stick->base_global = memoria_total;
	stick->tamanio = tamanio_stick;

	list_add(memory_sticks, stick);

	agregar_hueco_libre(memoria_total, tamanio_stick);
	memoria_total += tamanio_stick;

	pthread_mutex_unlock(&mutex_memoria);

	log_info(logger, "## Memory Stick de %u bytes Conectada", tamanio_stick);
	avisar_scheduler(OP_MEMORY_ADDED);
	return true;
}

int buscar_hueco_best_fit(uint32_t tamanio)
{
	int indice_mejor = -1;
	uint32_t menor_sobrante = UINT32_MAX;

	for (int i = 0; i < list_size(huecos_libres); i++) {
		t_hueco_libre *hueco = list_get(huecos_libres, i);

		if (hueco->tamanio >= tamanio) {
			uint32_t sobrante = hueco->tamanio - tamanio;

			if (sobrante < menor_sobrante) {
				menor_sobrante = sobrante;
				indice_mejor = i;
			}
		}
	}

	return indice_mejor;
}

int buscar_hueco_worst_fit(uint32_t tamanio)
{
	int indice_peor = -1;
	uint32_t mayor_sobrante = 0;

	for (int i = 0; i < list_size(huecos_libres); i++) {
		t_hueco_libre *hueco = list_get(huecos_libres, i);

		if (hueco->tamanio >= tamanio) {
			uint32_t sobrante = hueco->tamanio - tamanio;

			if (indice_peor == -1 || sobrante > mayor_sobrante) {
				mayor_sobrante = sobrante;
				indice_peor = i;
			}
		}
	}

	return indice_peor;
}

int seleccionar_hueco(uint32_t tamanio)
{
	char *algoritmo = config_get_string_value(config, "ALLOCATION_STRATEGY");

	if (algoritmo == NULL) {
		log_error(logger, "No está configurado ALLOCATION_STRATEGY");
		return HUECO_ERROR_CONFIG;
	}

	if (strcmp(algoritmo, "BEST") == 0) {
		return buscar_hueco_best_fit(tamanio);
	}

	if (strcmp(algoritmo, "WORST") == 0) {
		return buscar_hueco_worst_fit(tamanio);
	}

	log_error(logger, "ALLOCATION_STRATEGY inválido: %s", algoritmo);
	return HUECO_ERROR_CONFIG;
}

uint32_t calcular_espacio_libre_sin_lock(void)
{
	uint32_t total = 0;

	for (int i = 0; i < list_size(huecos_libres); i++) {
		t_hueco_libre *hueco = list_get(huecos_libres, i);
		total += hueco->tamanio;
	}

	return total;
}

bool proceso_tiene_segmento(t_proceso *proceso, int id_segmento)
{
	for (int i = 0; i < list_size(proceso->tabla_segmentos); i++) {
		t_segmento *segmento = list_get(proceso->tabla_segmentos, i);

		if (segmento->id_segmento == id_segmento) {
			return true;
		}
	}

	return false;
}

int crear_segmento_memoria(int pid, int id_segmento, uint32_t tamanio, uint32_t *base_out, uint32_t *limite_out)
{
	pthread_mutex_lock(&mutex_memoria);

	if (!config_has_property(config, "SEGMENT_MAX_SIZE")) {
		log_error(logger, "No está configurado SEGMENT_MAX_SIZE");
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	int segment_max_size = config_get_int_value(config, "SEGMENT_MAX_SIZE");

	if (segment_max_size <= 0) {
		log_error(logger, "SEGMENT_MAX_SIZE inválido: %d", segment_max_size);
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	if (tamanio == 0 || tamanio > (uint32_t)segment_max_size) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	t_proceso *proceso = buscar_proceso_por_pid(pid);

	if (proceso == NULL) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	if (proceso_tiene_segmento(proceso, id_segmento)) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	int indice_hueco = seleccionar_hueco(tamanio);

	if (indice_hueco == HUECO_ERROR_CONFIG) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	if (indice_hueco == HUECO_NO_ENCONTRADO) {
		uint32_t espacio_libre_total = calcular_espacio_libre_sin_lock();

		pthread_mutex_unlock(&mutex_memoria);

		if (espacio_libre_total >= tamanio) {
			return MEM_RESULT_NECESITA_COMPACTACION;
		}

		return MEM_RESULT_SIN_ESPACIO;
	}

	t_hueco_libre *hueco = list_get(huecos_libres, indice_hueco);

	uint32_t base_asignada = hueco->base;

	t_segmento *segmento = malloc(sizeof(t_segmento));

	if (segmento == NULL) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	segmento->id_segmento = id_segmento;
	segmento->base = base_asignada;
	segmento->limite = tamanio;

	list_add(proceso->tabla_segmentos, segmento);

	hueco->base += tamanio;
	hueco->tamanio -= tamanio;

	if (hueco->tamanio == 0) {
		list_remove(huecos_libres, indice_hueco);
		free(hueco);
	}

	if (base_out != NULL) {
		*base_out = segmento->base;
	}

	if (limite_out != NULL) {
		*limite_out = segmento->limite;
	}

	pthread_mutex_unlock(&mutex_memoria);

	log_info(logger, "## PID: %d - Segmento Creado %d - Tamaño: %u",
	         pid, id_segmento, tamanio);

	return MEM_RESULT_OK;
}

int eliminar_segmento_memoria(int pid, int id_segmento)
{
	pthread_mutex_lock(&mutex_memoria);

	t_proceso *proceso = buscar_proceso_por_pid(pid);

	if (proceso == NULL) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	for (int i = 0; i < list_size(proceso->tabla_segmentos); i++) {
		t_segmento *segmento = list_get(proceso->tabla_segmentos, i);

		if (segmento->id_segmento == id_segmento) {
			uint32_t base_liberada = segmento->base;
			uint32_t tamanio_liberado = segmento->limite;

			list_remove(proceso->tabla_segmentos, i);
			free(segmento);

			agregar_hueco_libre(base_liberada, tamanio_liberado);

			pthread_mutex_unlock(&mutex_memoria);

			log_info(logger, "## PID: %d - Segmento Eliminado %d - Tamaño: %u",
			         pid, id_segmento, tamanio_liberado);

			return MEM_RESULT_OK;
		}
	}

	pthread_mutex_unlock(&mutex_memoria);
	return MEM_RESULT_ERROR;
}

/*
  No toma mutex_memoria porque compactar_memoria() ya lo tiene bloqueado
  antes de llamar a esta función. Si lo tomáramos nuevamente, podríamos
  generar un deadlock.
 */

static int mover_datos_segmento_sin_lock(uint32_t base_origen, uint32_t base_destino, uint32_t tamanio)
{
    if (tamanio == 0 || base_origen == base_destino) {
        return MEM_RESULT_OK;
    }

    void *buffer = malloc(tamanio);
    if (buffer == NULL) {
        log_error(logger, "No se pudo reservar buffer para compactación");
        return MEM_RESULT_ERROR;
    }

    t_list *rangos_origen = mapear_direccion_a_sticks(base_origen, tamanio);
    if (rangos_origen == NULL) {
        free(buffer);
        log_error(logger,
                  "Error mapeando origen de compactación. Base origen: %u - Tamaño: %u",
                  base_origen,
                  tamanio);
        return MEM_RESULT_ERROR;
    }

    int resultado = leer_desde_sticks(rangos_origen, buffer, tamanio);
    liberar_rangos_sticks(rangos_origen);

    if (resultado != MEM_RESULT_OK) {
        free(buffer);
        log_error(logger,
                  "Error leyendo datos para compactación. Base origen: %u - Tamaño: %u",
                  base_origen,
                  tamanio);
        return MEM_RESULT_ERROR;
    }

    t_list *rangos_destino = mapear_direccion_a_sticks(base_destino, tamanio);
    if (rangos_destino == NULL) {
        free(buffer);
        log_error(logger,
                  "Error mapeando destino de compactación. Base destino: %u - Tamaño: %u",
                  base_destino,
                  tamanio);
        return MEM_RESULT_ERROR;
    }

    resultado = escribir_en_sticks(rangos_destino, buffer, tamanio);
    liberar_rangos_sticks(rangos_destino);

    free(buffer);

    if (resultado != MEM_RESULT_OK) {
        log_error(logger,
                  "Error escribiendo datos compactados. Base destino: %u - Tamaño: %u",
                  base_destino,
                  tamanio);
        return MEM_RESULT_ERROR;
    }

    return MEM_RESULT_OK;
}

int compactar_memoria(void)
{
	pthread_mutex_lock(&mutex_memoria);

	t_list *segmentos_ocupados = list_create();

	if (segmentos_ocupados == NULL) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	for (int i = 0; i < list_size(procesos_lista); i++) {
		t_proceso *proceso = list_get(procesos_lista, i);

		for (int j = 0; j < list_size(proceso->tabla_segmentos); j++) {
			t_segmento *segmento = list_get(proceso->tabla_segmentos, j);
			list_add(segmentos_ocupados, segmento);
		}
	}

	list_sort(segmentos_ocupados, segmento_ordenado_por_base);

	uint32_t base_actual = 0;

	for (int i = 0; i < list_size(segmentos_ocupados); i++) {
		t_segmento *segmento = list_get(segmentos_ocupados, i);

		uint32_t base_vieja = segmento->base;
		uint32_t base_nueva = base_actual;
		uint32_t tamanio = segmento->limite;

		int resultado_movimiento = mover_datos_segmento_sin_lock(base_vieja, base_nueva, tamanio);

		if (resultado_movimiento != MEM_RESULT_OK) {
			list_destroy(segmentos_ocupados);
			pthread_mutex_unlock(&mutex_memoria);
			return MEM_RESULT_ERROR;
		}

		segmento->base = base_nueva;
		base_actual += tamanio;
	}

	limpiar_huecos_libres();

	if (base_actual < memoria_total) {
		t_hueco_libre *hueco_final = malloc(sizeof(t_hueco_libre));

		if (hueco_final == NULL) {
			list_destroy(segmentos_ocupados);
			pthread_mutex_unlock(&mutex_memoria);
			return MEM_RESULT_ERROR;
		}

		hueco_final->base = base_actual;
		hueco_final->tamanio = memoria_total - base_actual;

		list_add(huecos_libres, hueco_final);
	}

	list_destroy(segmentos_ocupados);

	int compaction_delay = config_get_int_value(config, "COMPACTION_DELAY");

	if (compaction_delay > 0) {
		usleep(compaction_delay * 1000);
	}

	pthread_mutex_unlock(&mutex_memoria);

	return MEM_RESULT_OK;
}

void crear_proceso(int pid, const char *path_instrucciones) {
	t_proceso *nuevo_proceso = malloc(sizeof(t_proceso));
	nuevo_proceso->pid = pid;
	nuevo_proceso->tabla_segmentos = list_create();
	nuevo_proceso->segmentos_suspendidos = list_create();
	nuevo_proceso->suspendido = false;
	memset(&nuevo_proceso->registros, 0, sizeof(t_registros_proceso));
	// construye la ruta completa del archivo
	char *scripts_basepath = config_get_string_value(config, "SCRIPTS_BASEPATH");
	char ruta_completa[512];
	snprintf(ruta_completa, sizeof(ruta_completa), "%s/%s", scripts_basepath, path_instrucciones);

	nuevo_proceso->instrucciones = cargar_instrucciones_desde_archivo(ruta_completa);

	list_add(procesos_lista, nuevo_proceso);
	log_info(logger, "## PID: %d - Proceso Creado", pid);
}

int finalizar_proceso_memoria(int pid)
{
	pthread_mutex_lock(&mutex_memoria);

	int indice_proceso = -1;
	t_proceso *proceso = NULL;

	for (int i = 0; i < list_size(procesos_lista); i++) {
		t_proceso *actual = list_get(procesos_lista, i);

		if (actual->pid == pid) {
			indice_proceso = i;
			proceso = actual;
			break;
		}
	}

	if (proceso == NULL) {
		pthread_mutex_unlock(&mutex_memoria);

		log_error(logger,
				  "No se pudo finalizar el PID %d: proceso inexistente",
				  pid);

		return MEM_RESULT_ERROR;
	}


	list_remove(procesos_lista, indice_proceso);


	while (list_size(proceso->tabla_segmentos) > 0) {
		t_segmento *segmento =
			list_remove(proceso->tabla_segmentos, 0);

		agregar_hueco_libre(segmento->base, segmento->limite);
		free(segmento);
	}


	while (list_size(proceso->segmentos_suspendidos) > 0) {
		t_segmento_suspendido *segmento_suspendido =
			list_remove(proceso->segmentos_suspendidos, 0);

		destruir_segmento_suspendido(segmento_suspendido);
	}


	while (list_size(proceso->instrucciones) > 0) {
		char *instruccion =
			list_remove(proceso->instrucciones, 0);

		free(instruccion);
	}

	list_destroy(proceso->tabla_segmentos);
	list_destroy(proceso->segmentos_suspendidos);
	list_destroy(proceso->instrucciones);

	free(proceso);

	pthread_mutex_unlock(&mutex_memoria);

	log_info(logger, "## PID: %d - Proceso Finalizado", pid);

	return MEM_RESULT_OK;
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

static int enviar_contexto_cpu(int socket_cliente, int pid)
{
    int resultado = MEM_RESULT_ERROR;

    pthread_mutex_lock(&mutex_memoria);

    t_proceso *proceso = buscar_proceso_por_pid(pid);

    if (proceso == NULL || config == NULL || !config_has_property(config, "SEGMENT_MAX_SIZE")) {
        pthread_mutex_unlock(&mutex_memoria);
        send(socket_cliente, &resultado, sizeof(int), 0);
        return MEM_RESULT_ERROR;
    }

    int segment_max_size_config = config_get_int_value(config, "SEGMENT_MAX_SIZE");

    if (segment_max_size_config <= 0) {
        pthread_mutex_unlock(&mutex_memoria);
        send(socket_cliente, &resultado, sizeof(int), 0);
        return MEM_RESULT_ERROR;
    }

    resultado = MEM_RESULT_OK;

    uint32_t segment_max_size = (uint32_t)segment_max_size_config;
    uint32_t cantidad_segmentos = (uint32_t)list_size(proceso->tabla_segmentos);

    send(socket_cliente, &resultado, sizeof(int), 0);

    send(socket_cliente, &proceso->registros.pc, sizeof(uint32_t), 0);
    send(socket_cliente, &proceso->registros.ax, sizeof(uint8_t), 0);
    send(socket_cliente, &proceso->registros.bx, sizeof(uint8_t), 0);
    send(socket_cliente, &proceso->registros.cx, sizeof(uint8_t), 0);
    send(socket_cliente, &proceso->registros.dx, sizeof(uint8_t), 0);
    send(socket_cliente, &proceso->registros.eax, sizeof(uint32_t), 0);
    send(socket_cliente, &proceso->registros.ebx, sizeof(uint32_t), 0);
    send(socket_cliente, &proceso->registros.ecx, sizeof(uint32_t), 0);
    send(socket_cliente, &proceso->registros.edx, sizeof(uint32_t), 0);
    send(socket_cliente, &proceso->registros.si, sizeof(uint32_t), 0);
    send(socket_cliente, &proceso->registros.di, sizeof(uint32_t), 0);

    send(socket_cliente, &segment_max_size, sizeof(uint32_t), 0);
    send(socket_cliente, &cantidad_segmentos, sizeof(uint32_t), 0);

    for (int i = 0; i < list_size(proceso->tabla_segmentos); i++) {
        t_segmento *segmento = list_get(proceso->tabla_segmentos, i);
        uint32_t id_segmento = (uint32_t)segmento->id_segmento;

        send(socket_cliente, &id_segmento, sizeof(uint32_t), 0);
        send(socket_cliente, &segmento->base, sizeof(uint32_t), 0);
        send(socket_cliente, &segmento->limite, sizeof(uint32_t), 0);
    }

    pthread_mutex_unlock(&mutex_memoria);

    return MEM_RESULT_OK;
}

static int actualizar_contexto_cpu(int socket_cliente, int pid)
{
    t_registros_proceso registros;

    if (recv(socket_cliente, &registros.pc, sizeof(uint32_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.ax, sizeof(uint8_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.bx, sizeof(uint8_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.cx, sizeof(uint8_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.dx, sizeof(uint8_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.eax, sizeof(uint32_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.ebx, sizeof(uint32_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.ecx, sizeof(uint32_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.edx, sizeof(uint32_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.si, sizeof(uint32_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;
    if (recv(socket_cliente, &registros.di, sizeof(uint32_t), MSG_WAITALL) <= 0) return MEM_RESULT_ERROR;

    int resultado = MEM_RESULT_ERROR;

    pthread_mutex_lock(&mutex_memoria);

    t_proceso *proceso = buscar_proceso_por_pid(pid);

    if (proceso != NULL) {
        proceso->registros = registros;
        resultado = MEM_RESULT_OK;
    }

    pthread_mutex_unlock(&mutex_memoria);

    send(socket_cliente, &resultado, sizeof(int), 0);

    return resultado;
}

void registrar_scheduler(int socket_cliente)
{
	pthread_mutex_lock(&mutex_scheduler);
	socket_scheduler = socket_cliente;
	pthread_mutex_unlock(&mutex_scheduler);
}
void registrar_swap(int socket_cliente)
{
    pthread_mutex_lock(&mutex_swap);
    socket_swap = socket_cliente;
    pthread_mutex_unlock(&mutex_swap);
}
void avisar_scheduler(int operacion)
{
	pthread_mutex_lock(&mutex_scheduler);

	if (socket_scheduler >= 0) {
		if (send(socket_scheduler, &operacion, sizeof(int), 0) <= 0) {
			log_error(logger, "No se pudo avisar al Kernel Scheduler");
		}
	}

	pthread_mutex_unlock(&mutex_scheduler);
}

void eliminar_memory_stick_por_socket(int socket_stick)
{
	pthread_mutex_lock(&mutex_memoria);

	for (int i = 0; i < list_size(memory_sticks); i++) {
		t_memory_stick_conectado *stick = list_get(memory_sticks, i);

		if (stick->socket == socket_stick) {
			list_remove(memory_sticks, i);
			pthread_mutex_destroy(&stick->mutex_socket);
			free(stick->ip);
			free(stick->puerto);
			free(stick);
			break;
		}
	}

	pthread_mutex_unlock(&mutex_memoria);
}

static void* vigilar_memory_stick(void* socket_ptr)
{
	if (socket_ptr == NULL) {
		return NULL;
	}

	int socket_stick = *(int*)socket_ptr;
	free(socket_ptr);

	char buffer;
	while (1) {
		ssize_t bytes = recv(socket_stick, &buffer, sizeof(buffer), MSG_PEEK);

		if (bytes <= 0) {
			log_error(logger, "Memoria Corrupta / BSOD");
			eliminar_memory_stick_por_socket(socket_stick);
			close(socket_stick);
			exit(EXIT_FAILURE);
		}
	}

	return NULL;
}

int escribir_bloque_en_swap(int numero_bloque, void* datos)
{
    pthread_mutex_lock(&mutex_swap);

    if (socket_swap < 0 || swap_block_size <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "SWAP no está conectado o no informó BLOCK_SIZE");
        return SWAP_RESULT_ERROR;
    }

    int operacion = OP_WRITE_BLOCK;

    if (send(socket_swap, &operacion, sizeof(int), 0) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error enviando OP_WRITE_BLOCK a SWAP");
        return SWAP_RESULT_ERROR;
    }

    if (send(socket_swap, &numero_bloque, sizeof(int), 0) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error enviando número de bloque a SWAP");
        return SWAP_RESULT_ERROR;
    }

    if (send(socket_swap, datos, swap_block_size, 0) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error enviando contenido del bloque a SWAP");
        return SWAP_RESULT_ERROR;
    }

    int resultado = SWAP_RESULT_ERROR;

    if (recv(socket_swap, &resultado, sizeof(int), MSG_WAITALL) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error recibiendo resultado de escritura desde SWAP");
        return SWAP_RESULT_ERROR;
    }

    pthread_mutex_unlock(&mutex_swap);
    return resultado;
}
int leer_bloque_de_swap(int numero_bloque, void* buffer_destino)
{
    pthread_mutex_lock(&mutex_swap);

    if (socket_swap < 0 || swap_block_size <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "SWAP no está conectado o no informó BLOCK_SIZE");
        return SWAP_RESULT_ERROR;
    }

    int operacion = OP_READ_BLOCK;

    if (send(socket_swap, &operacion, sizeof(int), 0) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error enviando OP_READ_BLOCK a SWAP");
        return SWAP_RESULT_ERROR;
    }

    if (send(socket_swap, &numero_bloque, sizeof(int), 0) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error enviando número de bloque a SWAP");
        return SWAP_RESULT_ERROR;
    }

    int resultado = SWAP_RESULT_ERROR;

    if (recv(socket_swap, &resultado, sizeof(int), MSG_WAITALL) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error recibiendo resultado de lectura desde SWAP");
        return SWAP_RESULT_ERROR;
    }

    if (resultado != SWAP_RESULT_OK)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "SWAP respondió error al leer bloque %d", numero_bloque);
        return SWAP_RESULT_ERROR;
    }

    if (recv(socket_swap, buffer_destino, swap_block_size, MSG_WAITALL) <= 0)
    {
        pthread_mutex_unlock(&mutex_swap);
        log_error(logger, "Error recibiendo bloque desde SWAP");
        return SWAP_RESULT_ERROR;
    }

    pthread_mutex_unlock(&mutex_swap);
    return SWAP_RESULT_OK;
}
int recibir_info_swap(int socket_cliente)
{
	uint32_t operacion_info;

	if (recv(socket_cliente, &operacion_info, sizeof(uint32_t), MSG_WAITALL) <= 0) {
		log_error(logger, "Error recibiendo operación de info de SWAP");
		return -1;
	}

	if (operacion_info != OP_INFO_SWAP) {
		log_error(logger, "Se esperaba OP_INFO_SWAP y llegó: %u", operacion_info);
		return -1;
	}

	uint32_t size_payload;

	if (recv(socket_cliente, &size_payload, sizeof(uint32_t), MSG_WAITALL) <= 0) {
		log_error(logger, "Error recibiendo size_payload de SWAP");
		return -1;
	}

	void* buffer = malloc(size_payload);
	if (buffer == NULL) {
		log_error(logger, "No se pudo reservar memoria para recibir info de SWAP");
		return -1;
	}

	if (recv(socket_cliente, buffer, size_payload, MSG_WAITALL) <= 0) {
		log_error(logger, "Error recibiendo payload de SWAP");
		free(buffer);
		return -1;
	}

	uint32_t block_size_recibido;
	uint32_t swap_file_size_recibido;
	int offset = 0;

	memcpy(&block_size_recibido, (char*)buffer + offset, sizeof(uint32_t));
	offset += sizeof(uint32_t);

	memcpy(&swap_file_size_recibido, (char*)buffer + offset, sizeof(uint32_t));

	swap_block_size = (int) block_size_recibido;
	swap_file_size = (int) swap_file_size_recibido;

	free(buffer);

	if (swap_block_size <= 0 || swap_file_size <= 0 || swap_file_size % swap_block_size != 0)
	{
		log_error(logger,
			"Info de SWAP inválida. BLOCK_SIZE=%d SWAP_FILE_SIZE=%d",
			swap_block_size,
			swap_file_size
		);

		swap_block_size = 0;
		swap_file_size = 0;
		return -1;
	}

	log_info(logger, "SWAP informó BLOCK_SIZE=%d y SWAP_FILE_SIZE=%d", swap_block_size, swap_file_size);

	inicializar_bloques_swap_libres();

	return 0;
}

void inicializar_bloques_swap_libres(void)
{
	pthread_mutex_lock(&mutex_admin_swap);

	if (bloques_swap_libres != NULL) {
		while (list_size(bloques_swap_libres) > 0) {
			int *bloque = list_remove(bloques_swap_libres, 0);
			free(bloque);
		}
	} else {
		bloques_swap_libres = list_create();
	}

	int cantidad_bloques = swap_file_size / swap_block_size;

	for (int i = 0; i < cantidad_bloques; i++) {
		int *numero_bloque = malloc(sizeof(int));

		if (numero_bloque == NULL) {
			log_error(logger, "No se pudo reservar memoria para bloque SWAP libre");
			continue;
		}

		*numero_bloque = i;
		list_add(bloques_swap_libres, numero_bloque);
	}

	pthread_mutex_unlock(&mutex_admin_swap);

	log_info(logger, "SWAP inicializado con %d bloques libres", cantidad_bloques);
}

int cantidad_bloques_swap_libres(void)
{
	pthread_mutex_lock(&mutex_admin_swap);

	int cantidad = 0;

	if (bloques_swap_libres != NULL) {
		cantidad = list_size(bloques_swap_libres);
	}

	pthread_mutex_unlock(&mutex_admin_swap);

	return cantidad;
}

int calcular_bloques_necesarios(uint32_t tamanio_segmento)
{
	if (swap_block_size <= 0) {
		return -1;
	}

	return (tamanio_segmento + swap_block_size - 1) / swap_block_size;
}

t_list* reservar_bloques_swap(int cantidad)
{
	pthread_mutex_lock(&mutex_admin_swap);

	if (bloques_swap_libres == NULL || list_size(bloques_swap_libres) < cantidad) {
		pthread_mutex_unlock(&mutex_admin_swap);
		return NULL;
	}

	t_list *bloques_reservados = list_create();

	if (bloques_reservados == NULL) {
		pthread_mutex_unlock(&mutex_admin_swap);
		return NULL;
	}

	for (int i = 0; i < cantidad; i++) {
		int *bloque = list_remove(bloques_swap_libres, 0);
		list_add(bloques_reservados, bloque);
	}

	pthread_mutex_unlock(&mutex_admin_swap);

	return bloques_reservados;
}

void liberar_bloques_swap(t_list *bloques)
{
	if (bloques == NULL) {
		return;
	}

	pthread_mutex_lock(&mutex_admin_swap);

	while (list_size(bloques) > 0) {
		int *bloque = list_remove(bloques, 0);
		list_add(bloques_swap_libres, bloque);
	}

	pthread_mutex_unlock(&mutex_admin_swap);

	list_destroy(bloques);
}
t_segmento_suspendido* preparar_segmento_para_swap(t_segmento *segmento){
	if (segmento == NULL) {
		return NULL;
	}

	int bloques_necesarios = calcular_bloques_necesarios(segmento->limite);

	if (bloques_necesarios <= 0) {
		return NULL;
	}

	t_list *bloques = reservar_bloques_swap(bloques_necesarios);

	if (bloques == NULL) {
		log_error(logger,
			"No hay bloques suficientes en SWAP para suspender segmento %d de tamaño %u",
			segmento->id_segmento,
			segmento->limite
		);

		return NULL;
	}

	t_segmento_suspendido *suspendido = malloc(sizeof(t_segmento_suspendido));

	if (suspendido == NULL) {
		liberar_bloques_swap(bloques);
		return NULL;
	}

	suspendido->id_segmento = segmento->id_segmento;
	suspendido->base_original = segmento->base;
	suspendido->tamanio = segmento->limite;
	suspendido->bloques_swap = bloques;

	return suspendido;
}

void destruir_segmento_suspendido(void *segmento_suspendido_void)
{
	t_segmento_suspendido *segmento_suspendido = segmento_suspendido_void;

	if (segmento_suspendido == NULL) {
		return;
	}

	liberar_bloques_swap(segmento_suspendido->bloques_swap);
	free(segmento_suspendido);
}

int copiar_segmento_a_swap(int pid, t_segmento_suspendido *segmento_suspendido)
{
	if (segmento_suspendido == NULL || segmento_suspendido->tamanio == 0) {
		return MEM_RESULT_ERROR;
	}

	void *buffer_segmento = malloc(segmento_suspendido->tamanio);

	if (buffer_segmento == NULL) {
		log_error(logger, "No se pudo reservar buffer para suspender segmento %d",
			segmento_suspendido->id_segmento);
		return MEM_RESULT_ERROR;
	}

	int resultado_lectura = leer_memoria(
		pid,
		segmento_suspendido->base_original,
		segmento_suspendido->tamanio,
		buffer_segmento
	);

	if (resultado_lectura != MEM_RESULT_OK) {
		free(buffer_segmento);
		log_error(logger, "No se pudo leer memoria para suspender segmento %d",
			segmento_suspendido->id_segmento);
		return MEM_RESULT_ERROR;
	}

	uint32_t bytes_copiados = 0;

	for (int i = 0; i < list_size(segmento_suspendido->bloques_swap); i++) {
		int *numero_bloque = list_get(segmento_suspendido->bloques_swap, i);

		void *buffer_bloque = calloc(1, swap_block_size);

		if (buffer_bloque == NULL) {
			free(buffer_segmento);
			return MEM_RESULT_ERROR;
		}

		uint32_t bytes_restantes = segmento_suspendido->tamanio - bytes_copiados;
		uint32_t bytes_a_copiar = bytes_restantes < (uint32_t)swap_block_size
			? bytes_restantes
			: (uint32_t)swap_block_size;

		memcpy(
			buffer_bloque,
			(char*)buffer_segmento + bytes_copiados,
			bytes_a_copiar
		);

		int resultado_escritura = escribir_bloque_en_swap(*numero_bloque, buffer_bloque);

		free(buffer_bloque);

		if (resultado_escritura != SWAP_RESULT_OK) {
			free(buffer_segmento);
			log_error(logger, "No se pudo escribir bloque %d en SWAP", *numero_bloque);
			return MEM_RESULT_ERROR;
		}

		bytes_copiados += bytes_a_copiar;
	}

	free(buffer_segmento);

	log_info(logger,
		"## PID: %d - Segmento %d copiado a SWAP - Tamaño: %u",
		pid,
		segmento_suspendido->id_segmento,
		segmento_suspendido->tamanio
	);

	return MEM_RESULT_OK;
}

int copiar_segmento_desde_swap(int pid, t_segmento_suspendido *segmento_suspendido, uint32_t base_destino)
{
	if (segmento_suspendido == NULL || segmento_suspendido->tamanio == 0) {
		return MEM_RESULT_ERROR;
	}

	void *buffer_segmento = malloc(segmento_suspendido->tamanio);

	if (buffer_segmento == NULL) {
		log_error(logger, "No se pudo reservar buffer para des-suspender segmento %d",
			segmento_suspendido->id_segmento);
		return MEM_RESULT_ERROR;
	}

	uint32_t bytes_copiados = 0;

	for (int i = 0; i < list_size(segmento_suspendido->bloques_swap); i++) {
		int *numero_bloque = list_get(segmento_suspendido->bloques_swap, i);

		void *buffer_bloque = malloc(swap_block_size);

		if (buffer_bloque == NULL) {
			free(buffer_segmento);
			return MEM_RESULT_ERROR;
		}

		int resultado_lectura = leer_bloque_de_swap(*numero_bloque, buffer_bloque);

		if (resultado_lectura != SWAP_RESULT_OK) {
			free(buffer_bloque);
			free(buffer_segmento);
			log_error(logger, "No se pudo leer bloque %d desde SWAP", *numero_bloque);
			return MEM_RESULT_ERROR;
		}

		uint32_t bytes_restantes = segmento_suspendido->tamanio - bytes_copiados;
		uint32_t bytes_a_copiar = bytes_restantes < (uint32_t)swap_block_size
			? bytes_restantes
			: (uint32_t)swap_block_size;

		memcpy(
			(char*)buffer_segmento + bytes_copiados,
			buffer_bloque,
			bytes_a_copiar
		);

		free(buffer_bloque);

		bytes_copiados += bytes_a_copiar;
	}

	int resultado_escritura = escribir_memoria(
		pid,
		base_destino,
		segmento_suspendido->tamanio,
		buffer_segmento
	);

	free(buffer_segmento);

	if (resultado_escritura != MEM_RESULT_OK) {
		log_error(logger, "No se pudo escribir segmento %d en memoria principal",
			segmento_suspendido->id_segmento);
		return MEM_RESULT_ERROR;
	}

	log_info(logger,
		"## PID: %d - Segmento %d restaurado desde SWAP - Tamaño: %u",
		pid,
		segmento_suspendido->id_segmento,
		segmento_suspendido->tamanio
	);

	return MEM_RESULT_OK;
}

int preparar_suspension_proceso(int pid)
{
	pthread_mutex_lock(&mutex_memoria);

	t_proceso *proceso = buscar_proceso_por_pid(pid);

	if (proceso == NULL) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	if (proceso->suspendido) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	t_list *segmentos_preparados = list_create();

	if (segmentos_preparados == NULL) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	for (int i = 0; i < list_size(proceso->tabla_segmentos); i++) {
		t_segmento *segmento = list_get(proceso->tabla_segmentos, i);

		t_segmento_suspendido *segmento_suspendido =
			preparar_segmento_para_swap(segmento);

		if (segmento_suspendido == NULL) {
			list_destroy_and_destroy_elements(segmentos_preparados, destruir_segmento_suspendido);
			pthread_mutex_unlock(&mutex_memoria);
			return MEM_RESULT_SIN_ESPACIO;
		}

		list_add(segmentos_preparados, segmento_suspendido);
	}

	pthread_mutex_unlock(&mutex_memoria);

	for (int i = 0; i < list_size(segmentos_preparados); i++) {
		t_segmento_suspendido *segmento_suspendido =
			list_get(segmentos_preparados, i);

		int resultado_copia = copiar_segmento_a_swap(pid, segmento_suspendido);

		if (resultado_copia != MEM_RESULT_OK) {
			list_destroy_and_destroy_elements(segmentos_preparados, destruir_segmento_suspendido);
			return MEM_RESULT_ERROR;
		}
	}

	pthread_mutex_lock(&mutex_memoria);

	proceso = buscar_proceso_por_pid(pid);

	if (proceso == NULL || proceso->suspendido) {
		pthread_mutex_unlock(&mutex_memoria);
		list_destroy_and_destroy_elements(segmentos_preparados, destruir_segmento_suspendido);
		return MEM_RESULT_ERROR;
	}

	while (list_size(proceso->tabla_segmentos) > 0) {
		t_segmento *segmento = list_remove(proceso->tabla_segmentos, 0);

		agregar_hueco_libre(segmento->base, segmento->limite);

		free(segmento);
	}

	while (list_size(segmentos_preparados) > 0) {
		t_segmento_suspendido *segmento_suspendido =
			list_remove(segmentos_preparados, 0);

		list_add(proceso->segmentos_suspendidos, segmento_suspendido);
	}

	list_destroy(segmentos_preparados);

	proceso->suspendido = true;

	pthread_mutex_unlock(&mutex_memoria);

	log_info(logger, "## PID: %d - Proceso suspendido en SWAP", pid);

	return MEM_RESULT_OK;
}


int preparar_desuspension_proceso(int pid)
{
	pthread_mutex_lock(&mutex_memoria);

	t_proceso *proceso = buscar_proceso_por_pid(pid);

	if (proceso == NULL) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	if (!proceso->suspendido) {
		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	t_list *segmentos_recreados = list_create();
	t_list *segmentos_suspendidos_a_copiar = list_create();

	if (segmentos_recreados == NULL || segmentos_suspendidos_a_copiar == NULL) {
		if (segmentos_recreados != NULL) {
			list_destroy(segmentos_recreados);
		}

		if (segmentos_suspendidos_a_copiar != NULL) {
			list_destroy(segmentos_suspendidos_a_copiar);
		}

		pthread_mutex_unlock(&mutex_memoria);
		return MEM_RESULT_ERROR;
	}

	for (int i = 0; i < list_size(proceso->segmentos_suspendidos); i++) {
		t_segmento_suspendido *segmento_suspendido =
			list_get(proceso->segmentos_suspendidos, i);

		int indice_hueco = seleccionar_hueco(segmento_suspendido->tamanio);

		if (indice_hueco == HUECO_ERROR_CONFIG || indice_hueco == HUECO_NO_ENCONTRADO) {
			for (int j = 0; j < list_size(segmentos_recreados); j++) {
				t_segmento *segmento = list_get(segmentos_recreados, j);
				agregar_hueco_libre(segmento->base, segmento->limite);
				free(segmento);
			}

			list_clean(proceso->tabla_segmentos);
			list_destroy(segmentos_recreados);
			list_destroy(segmentos_suspendidos_a_copiar);

			pthread_mutex_unlock(&mutex_memoria);
			return indice_hueco == HUECO_ERROR_CONFIG ? MEM_RESULT_ERROR : MEM_RESULT_SIN_ESPACIO;
		}

		t_hueco_libre *hueco = list_get(huecos_libres, indice_hueco);

		t_segmento *segmento = malloc(sizeof(t_segmento));

		if (segmento == NULL) {
			for (int j = 0; j < list_size(segmentos_recreados); j++) {
				t_segmento *segmento_recreado = list_get(segmentos_recreados, j);
				agregar_hueco_libre(segmento_recreado->base, segmento_recreado->limite);
				free(segmento_recreado);
			}

			list_clean(proceso->tabla_segmentos);
			list_destroy(segmentos_recreados);
			list_destroy(segmentos_suspendidos_a_copiar);

			pthread_mutex_unlock(&mutex_memoria);
			return MEM_RESULT_ERROR;
		}

		segmento->id_segmento = segmento_suspendido->id_segmento;
		segmento->base = hueco->base;
		segmento->limite = segmento_suspendido->tamanio;

		list_add(proceso->tabla_segmentos, segmento);
		list_add(segmentos_recreados, segmento);
		list_add(segmentos_suspendidos_a_copiar, segmento_suspendido);

		hueco->base += segmento_suspendido->tamanio;
		hueco->tamanio -= segmento_suspendido->tamanio;

		if (hueco->tamanio == 0) {
			list_remove(huecos_libres, indice_hueco);
			free(hueco);
		}
	}

	pthread_mutex_unlock(&mutex_memoria);

	for (int i = 0; i < list_size(segmentos_recreados); i++) {
		t_segmento *segmento_recreado = list_get(segmentos_recreados, i);
		t_segmento_suspendido *segmento_suspendido =
			list_get(segmentos_suspendidos_a_copiar, i);

		int resultado_copia = copiar_segmento_desde_swap(
			pid,
			segmento_suspendido,
			segmento_recreado->base
		);

		if (resultado_copia != MEM_RESULT_OK) {
			pthread_mutex_lock(&mutex_memoria);

			proceso = buscar_proceso_por_pid(pid);

			if (proceso != NULL) {
				for (int j = 0; j < list_size(segmentos_recreados); j++) {
					t_segmento *segmento = list_get(segmentos_recreados, j);

					for (int k = 0; k < list_size(proceso->tabla_segmentos); k++) {
						if (list_get(proceso->tabla_segmentos, k) == segmento) {
							list_remove(proceso->tabla_segmentos, k);
							break;
						}
					}

					agregar_hueco_libre(segmento->base, segmento->limite);
					free(segmento);
				}
			}

			pthread_mutex_unlock(&mutex_memoria);

			list_destroy(segmentos_recreados);
			list_destroy(segmentos_suspendidos_a_copiar);

			return MEM_RESULT_ERROR;
		}
	}

	pthread_mutex_lock(&mutex_memoria);

	proceso = buscar_proceso_por_pid(pid);

	if (proceso == NULL || !proceso->suspendido) {
		pthread_mutex_unlock(&mutex_memoria);
		list_destroy(segmentos_recreados);
		list_destroy(segmentos_suspendidos_a_copiar);
		return MEM_RESULT_ERROR;
	}

	while (list_size(proceso->segmentos_suspendidos) > 0) {
		t_segmento_suspendido *segmento_suspendido =
			list_remove(proceso->segmentos_suspendidos, 0);

		destruir_segmento_suspendido(segmento_suspendido);
	}

	proceso->suspendido = false;

	pthread_mutex_unlock(&mutex_memoria);

	list_destroy(segmentos_recreados);
	list_destroy(segmentos_suspendidos_a_copiar);

	log_info(logger, "## PID: %d - Proceso des-suspendido desde SWAP", pid);

	return MEM_RESULT_OK;
}


/* Encuentra los Memory Sticks que contienen la dirección física solicitada
 * Retorna una lista de t_rango_stick con los detalles de cada transferencia
 */
t_list* mapear_direccion_a_sticks(uint32_t dir_fisica, uint32_t tamanio)
{
    t_list *rangos = list_create();
    if (rangos == NULL) {
        log_error(logger, "Error creando lista de rangos para mapeo");
        return NULL;
    }

    uint32_t pos_actual = 0;
    uint32_t dir_actual = dir_fisica;
    uint32_t tamanio_restante = tamanio;

    while (tamanio_restante > 0) {
        t_memory_stick_conectado *stick_encontrado = NULL;
        uint32_t offset_en_stick = 0;
        uint32_t tamanio_disponible = 0;

        // Buscar el stick que contiene la dirección actual
        for (int i = 0; i < list_size(memory_sticks); i++) {
            t_memory_stick_conectado *stick = list_get(memory_sticks, i);

            uint32_t base = stick->base_global;
            uint32_t limite = stick->base_global + stick->tamanio;

            if (dir_actual >= base && dir_actual < limite) {
                stick_encontrado = stick;
                offset_en_stick = dir_actual - base;
                tamanio_disponible = limite - dir_actual;
                break;
            }
        }

        if (stick_encontrado == NULL) {
            log_error(logger, "Dirección física %u no pertenece a ningún Memory Stick", dir_actual);
            while (list_size(rangos) > 0) {
                t_rango_stick *rango = list_remove(rangos, 0);
                free(rango);
            }
            list_destroy(rangos);
            return NULL;
        }

        // Calcular cuánto podemos transferir en este stick
        uint32_t tamanio_a_transferir = (tamanio_restante < tamanio_disponible)
            ? tamanio_restante
            : tamanio_disponible;

        t_rango_stick *rango = malloc(sizeof(t_rango_stick));
        if (rango == NULL) {
            log_error(logger, "Error asignando memoria para rango de stick");
            while (list_size(rangos) > 0) {
                t_rango_stick *r = list_remove(rangos, 0);
                free(r);
            }
            list_destroy(rangos);
            return NULL;
        }

        rango->stick = stick_encontrado;
        rango->offset_en_stick = offset_en_stick;
        rango->tamanio_a_transferir = tamanio_a_transferir;

        list_add(rangos, rango);

        pos_actual += tamanio_a_transferir;
        dir_actual += tamanio_a_transferir;
        tamanio_restante -= tamanio_a_transferir;
    }

    return rangos;
}

/**
 * Lee datos de los Memory Sticks según los rangos mapeados
 * Retorna un buffer consolidado con todos los datos leídos
 */
int leer_desde_sticks(t_list *rangos, void *buffer_destino, uint32_t tamanio_total)
{
    if (rangos == NULL || buffer_destino == NULL || list_size(rangos) == 0) {
        return MEM_RESULT_ERROR;
    }

    uint32_t pos_buffer = 0;

    for (int i = 0; i < list_size(rangos); i++) {
        t_rango_stick *rango = list_get(rangos, i);

        if (rango->stick->socket < 0) {
            log_error(logger, "Socket del Memory Stick no válido");
            return MEM_RESULT_ERROR;
        }

        pthread_mutex_lock(&rango->stick->mutex_socket);

        uint32_t  operacion = STICK_OP_LECTURA;

        if (send(rango->stick->socket, &operacion, sizeof(uint32_t), 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error enviando STICK_OP_LECTURA al Memory Stick");
            return MEM_RESULT_ERROR;
        }

        if (send(rango->stick->socket, &rango->offset_en_stick, sizeof(uint32_t), 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error enviando offset al Memory Stick");
            return MEM_RESULT_ERROR;
        }

        if (send(rango->stick->socket, &rango->tamanio_a_transferir, sizeof(uint32_t), 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error enviando tamaño de lectura al Memory Stick");
            return MEM_RESULT_ERROR;
        }

        // Recibir resultado de la operación
        uint32_t resultado_lectura = 0;

		if (recv(rango->stick->socket, &resultado_lectura, sizeof(uint32_t), MSG_WAITALL) <= 0) {
			pthread_mutex_unlock(&rango->stick->mutex_socket);
			log_error(logger, "Error recibiendo resultado de lectura del Memory Stick");
			return MEM_RESULT_ERROR;
		}

		if (resultado_lectura != STICK_RESPUESTA_OK) {
			pthread_mutex_unlock(&rango->stick->mutex_socket);
			log_error(logger, "Memory Stick reportó error en lectura: %u", resultado_lectura);
			return MEM_RESULT_ERROR;
		}
		uint32_t tamanio_recibido = 0;

		if (recv(rango->stick->socket, &tamanio_recibido, sizeof(uint32_t), MSG_WAITALL) <= 0) {
			pthread_mutex_unlock(&rango->stick->mutex_socket);
			log_error(logger, "Error recibiendo tamaño leído del Memory Stick");
			return MEM_RESULT_ERROR;
		}

		if (tamanio_recibido != rango->tamanio_a_transferir) {
			pthread_mutex_unlock(&rango->stick->mutex_socket);
			log_error(logger,
				"Tamaño leído inesperado desde Memory Stick. Esperado: %u - Recibido: %u",
				rango->tamanio_a_transferir,
				tamanio_recibido
			);
			return MEM_RESULT_ERROR;
		}

        // Recibir los datos leídos
        void *buffer_parcial = (char*)buffer_destino + pos_buffer;

        if (recv(rango->stick->socket, buffer_parcial, rango->tamanio_a_transferir, MSG_WAITALL) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error recibiendo datos del Memory Stick");
            return MEM_RESULT_ERROR;
        }

        pthread_mutex_unlock(&rango->stick->mutex_socket);

        pos_buffer += rango->tamanio_a_transferir;
    }

    return MEM_RESULT_OK;
}

/**
 * Escribe datos en los Memory Sticks según los rangos mapeados
 */
int escribir_en_sticks(t_list *rangos, void *buffer_origen, uint32_t tamanio_total)
{
    if (rangos == NULL || buffer_origen == NULL || list_size(rangos) == 0) {
        return MEM_RESULT_ERROR;
    }

    uint32_t pos_buffer = 0;

    for (int i = 0; i < list_size(rangos); i++) {
        t_rango_stick *rango = list_get(rangos, i);

        if (rango->stick->socket < 0) {
            log_error(logger, "Socket del Memory Stick no válido");
            return MEM_RESULT_ERROR;
        }

        pthread_mutex_lock(&rango->stick->mutex_socket);

        uint32_t operacion = STICK_OP_ESCRITURA;

        if (send(rango->stick->socket, &operacion, sizeof(uint32_t), 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error enviando STICK_OP_ESCRITURA al Memory Stick");
            return MEM_RESULT_ERROR;
        }

        if (send(rango->stick->socket, &rango->offset_en_stick, sizeof(uint32_t), 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error enviando offset al Memory Stick");
            return MEM_RESULT_ERROR;
        }

        if (send(rango->stick->socket, &rango->tamanio_a_transferir, sizeof(uint32_t), 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error enviando tamaño de escritura al Memory Stick");
            return MEM_RESULT_ERROR;
        }

        void *buffer_parcial = (char*)buffer_origen + pos_buffer;

        if (send(rango->stick->socket, buffer_parcial, rango->tamanio_a_transferir, 0) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error enviando datos al Memory Stick");
            return MEM_RESULT_ERROR;
        }

        uint32_t resultado_escritura = 0;

        if (recv(rango->stick->socket, &resultado_escritura, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            pthread_mutex_unlock(&rango->stick->mutex_socket);
            log_error(logger, "Error recibiendo confirmación de escritura del Memory Stick");
            return MEM_RESULT_ERROR;
        }

        pthread_mutex_unlock(&rango->stick->mutex_socket);

        if (resultado_escritura != STICK_RESPUESTA_OK) {
            log_error(logger, "Memory Stick reportó error en escritura: %u", resultado_escritura);
            return MEM_RESULT_ERROR;
        }

        pos_buffer += rango->tamanio_a_transferir;
    }

    return MEM_RESULT_OK;
}

/**
 * Función para liberar la lista de rangos de stick
 */
void liberar_rangos_sticks(t_list *rangos)
{
    if (rangos == NULL) {
        return;
    }

    while (list_size(rangos) > 0) {
        t_rango_stick *rango = list_remove(rangos, 0);
        free(rango);
    }

    list_destroy(rangos);
}

/**
 * Lee memoria de los Memory Sticks
 */
int leer_memoria(int pid, uint32_t dir_fisica, uint32_t tamanio, void *buffer_destino)
{
    if (buffer_destino == NULL || tamanio == 0) {
        log_error(logger, "Parámetros inválidos para lectura de memoria");
        return MEM_RESULT_ERROR;
    }

    pthread_mutex_lock(&mutex_memoria);

    // Mapear la dirección física a los Memory Sticks correspondientes
    t_list *rangos = mapear_direccion_a_sticks(dir_fisica, tamanio);

    pthread_mutex_unlock(&mutex_memoria);

    if (rangos == NULL) {
        log_error(logger, "## PID: %d - Error mapeando dirección física %u", pid, dir_fisica);
        return MEM_RESULT_ERROR;
    }

    // Realizar las lecturas consolidadas
    int resultado = leer_desde_sticks(rangos, buffer_destino, tamanio);

    liberar_rangos_sticks(rangos);

    if (resultado == MEM_RESULT_OK) {
        log_info(logger, "## PID: %d - Lectura - Dir. Física: %u - Tamaño: %u",
            pid, dir_fisica, tamanio);
    } else {
        log_error(logger, "## PID: %d - Error en lectura - Dir. Física: %u", pid, dir_fisica);
    }

    return resultado;
}

/**
 * Escribe memoria en los Memory Sticks
 */
int escribir_memoria(int pid, uint32_t dir_fisica, uint32_t tamanio, void *buffer_origen)
{
    if (buffer_origen == NULL || tamanio == 0) {
        log_error(logger, "Parámetros inválidos para escritura de memoria");
        return MEM_RESULT_ERROR;
    }

    pthread_mutex_lock(&mutex_memoria);

    // Mapear la dirección física a los Memory Sticks correspondientes
    t_list *rangos = mapear_direccion_a_sticks(dir_fisica, tamanio);

    pthread_mutex_unlock(&mutex_memoria);

    if (rangos == NULL) {
        log_error(logger, "## PID: %d - Error mapeando dirección física %u", pid, dir_fisica);
        return MEM_RESULT_ERROR;
    }

    // Realizar las escrituras consolidadas
    int resultado = escribir_en_sticks(rangos, buffer_origen, tamanio);

    liberar_rangos_sticks(rangos);

    if (resultado == MEM_RESULT_OK) {
        log_info(logger, "## PID: %d - Escritura - Dir. Física: %u - Tamaño: %u",
            pid, dir_fisica, tamanio);
    } else {
        log_error(logger, "## PID: %d - Error en escritura - Dir. Física: %u", pid, dir_fisica);
    }

    return resultado;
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
	case OP_HANDSHAKE_CPU: {
		int id_cpu = 0;
		if (recv(socket_cliente, &id_cpu, sizeof(id_cpu), MSG_WAITALL) != sizeof(id_cpu)) {
			log_error(logger, "Error recibiendo ID de CPU");
			close(socket_cliente);
			return NULL;
		}
		log_info(logger, "## CPU %d Conectada", id_cpu);
		break;
	}
	case OP_HANDSHAKE_SWAP:
		registrar_swap(socket_cliente);
		log_info(logger, "## SWAP Conectado");
		if (recibir_info_swap(socket_cliente) != 0)
		{
			close(socket_cliente);
			pthread_mutex_lock(&mutex_swap);
			socket_swap = -1;
			pthread_mutex_unlock(&mutex_swap);
		}
		return NULL;
	case OP_HANDSHAKE_SCHEDULER:
    log_info(logger, "## Kernel Scheduler Conectado - FD del socket: %d", socket_cliente);
    break;

	case OP_HANDSHAKE_SCHEDULER_NOTIF:
    registrar_scheduler(socket_cliente);
    return NULL;
	case OP_HANDSHAKE_STICK: {
		uint32_t tamanio_stick = 0;
		char *ip = NULL;
		char *puerto = NULL;

		if (recv(socket_cliente, &tamanio_stick, sizeof(uint32_t), MSG_WAITALL) <= 0) {
			log_error(logger, "Error recibiendo tamaño de Memory Stick");
			close(socket_cliente);
			return NULL;
		}

		if (recibir_string_cliente(socket_cliente, &ip) != 0 ||
		    recibir_string_cliente(socket_cliente, &puerto) != 0) {
			log_error(logger, "Error recibiendo IP/puerto de Memory Stick");
			free(ip);
			free(puerto);
			close(socket_cliente);
			return NULL;
		}

		if (!registrar_memory_stick(socket_cliente, tamanio_stick, ip, puerto))
		{
			free(ip);
			free(puerto);
			return NULL;
		}

		free(ip);
		free(puerto);

		int* watcher_fd = malloc(sizeof(int));
		if (watcher_fd == NULL) {
			log_error(logger, "No se pudo reservar memoria para el hilo vigía de Memory Stick");
			close(socket_cliente);
			eliminar_memory_stick_por_socket(socket_cliente);
			return NULL;
		}

		*watcher_fd = socket_cliente;
		pthread_t vigia;
		if (pthread_create(&vigia, NULL, vigilar_memory_stick, watcher_fd) != 0) {
			log_error(logger, "No se pudo crear el hilo vigía de Memory Stick");
			free(watcher_fd);
			close(socket_cliente);
			eliminar_memory_stick_por_socket(socket_cliente);
			return NULL;
		}
		pthread_detach(vigia);

		return NULL;
	}
	default:
		log_error(logger, "Handshake desconocido (operación %d)", operacion);
		close(socket_cliente);
		return NULL;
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
		case OP_FINALIZE_PROCESS: {
			int pid;

			if (recv(socket_cliente,
					 &pid,
					 sizeof(int),
					 MSG_WAITALL) <= 0) {
				break;
			}

			int resultado = finalizar_proceso_memoria(pid);

			send(socket_cliente,
				 &resultado,
				 sizeof(int),
				 0);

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

		case OP_GET_MEMORY_STICKS: {
			enviar_info_memory_sticks(socket_cliente);
			break;
		}

		case OP_GET_CONTEXT: {
        int pid;

        if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;

        enviar_contexto_cpu(socket_cliente, pid);

        break;
		}
		case OP_UPDATE_CONTEXT: {
        int pid;

        if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;

        actualizar_contexto_cpu(socket_cliente, pid);

        break;
		}

		case OP_GET_FREE_SPACE: {
			uint32_t espacio = obtener_espacio_libre_real();
			send(socket_cliente, &espacio, sizeof(uint32_t), 0);
			log_info(logger, "## Espacio libre real enviado: %u", espacio);
			break;
		}case OP_CREATE_SEGMENT: {
			int pid;
			int id_segmento;
			uint32_t tamanio;

			if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;
			if (recv(socket_cliente, &id_segmento, sizeof(int), MSG_WAITALL) <= 0) break;
			if (recv(socket_cliente, &tamanio, sizeof(uint32_t), MSG_WAITALL) <= 0) break;

			uint32_t base = 0;
			uint32_t limite = 0;

			int resultado = crear_segmento_memoria(pid, id_segmento, tamanio, &base, &limite);

			send(socket_cliente, &resultado, sizeof(int), 0);

			if (resultado == MEM_RESULT_OK) {
				send(socket_cliente, &base, sizeof(uint32_t), 0);
				send(socket_cliente, &limite, sizeof(uint32_t), 0);
			}

			break;
		} case OP_DELETE_SEGMENT: {
			int pid;
			int id_segmento;

			if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;
			if (recv(socket_cliente, &id_segmento, sizeof(int), MSG_WAITALL) <= 0) break;

			int resultado = eliminar_segmento_memoria(pid, id_segmento);

			send(socket_cliente, &resultado, sizeof(int), 0);

			break;
		}case OP_COMPACT_MEMORY: {
			int resultado = compactar_memoria();

			send(socket_cliente, &resultado, sizeof(int), 0);

			if (resultado == MEM_RESULT_OK) {
				log_info(logger, "## Compactación finalizada correctamente");
			} else {
				log_error(logger, "Error al compactar memoria");
			}

			break;
		}case OP_SUSPEND_PROCESS: {
			int pid;

			if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;

			int resultado = preparar_suspension_proceso(pid);

			send(socket_cliente, &resultado, sizeof(int), 0);

			if (resultado == MEM_RESULT_OK) {
				log_info(logger, "## PID: %d - Suspensión preparada correctamente", pid);
			} else {
				log_error(logger, "## PID: %d - Error preparando suspensión. Resultado: %d", pid, resultado);
			}

			break;
		}case OP_DESUSPEND_PROCESS: {
		int pid;

		if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) {
			break;
		}

		int resultado = preparar_desuspension_proceso(pid);

		send(socket_cliente, &resultado, sizeof(int), 0);

		if (resultado == MEM_RESULT_OK) {
			log_info(logger, "## PID: %d - Des-suspensión preparada correctamente", pid);
		} else if (resultado == MEM_RESULT_SIN_ESPACIO) {
			log_info(logger, "## PID: %d - No hay espacio para des-suspender", pid);
		} else {
			log_error(logger, "## PID: %d - Error preparando des-suspensión. Resultado: %d", pid, resultado);
		}

		break;
		}case OP_READ_MEMORY_MOCK: {
            int pid;
            int direccion_fisica;
            int tamanio;

            if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;
            if (recv(socket_cliente, &direccion_fisica, sizeof(int), MSG_WAITALL) <= 0) break;
            if (recv(socket_cliente, &tamanio, sizeof(int), MSG_WAITALL) <= 0) break;

            if (direccion_fisica < 0 || tamanio <= 0) {
                int respuesta = 0;
                send(socket_cliente, &respuesta, sizeof(int), 0);
                break;
            }

            void *buffer = malloc(tamanio);
            if (buffer == NULL) {
                int respuesta = 0;
                send(socket_cliente, &respuesta, sizeof(int), 0);
                break;
            }

            int resultado = leer_memoria(pid, (uint32_t)direccion_fisica, (uint32_t)tamanio, buffer);

            if (resultado == MEM_RESULT_OK) {
                int respuesta = 1;
                send(socket_cliente, &respuesta, sizeof(int), 0);
                send(socket_cliente, buffer, tamanio, 0);
            } else {
                int respuesta = 0;
                send(socket_cliente, &respuesta, sizeof(int), 0);
            }

            free(buffer);
            break;
        }
        case OP_WRITE_MEMORY_MOCK: {
            int pid;
            int direccion_fisica;
            int tamanio;

            if (recv(socket_cliente, &pid, sizeof(int), MSG_WAITALL) <= 0) break;
            if (recv(socket_cliente, &direccion_fisica, sizeof(int), MSG_WAITALL) <= 0) break;
            if (recv(socket_cliente, &tamanio, sizeof(int), MSG_WAITALL) <= 0) break;

            if (direccion_fisica < 0 || tamanio <= 0) {
                int respuesta = 0;
                send(socket_cliente, &respuesta, sizeof(int), 0);
                break;
            }

            char *buffer = malloc(tamanio);
            if (buffer == NULL) {
                int respuesta = 0;
                send(socket_cliente, &respuesta, sizeof(int), 0);
                break;
            }

            if (recv(socket_cliente, buffer, tamanio, MSG_WAITALL) <= 0) {
                free(buffer);
                break;
            }

            int resultado = escribir_memoria(pid, (uint32_t)direccion_fisica, (uint32_t)tamanio, buffer);

            int respuesta = resultado == MEM_RESULT_OK ? 1 : 0;
            send(socket_cliente, &respuesta, sizeof(int), 0);

            free(buffer);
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
	huecos_libres = list_create();
	memory_sticks = list_create();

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