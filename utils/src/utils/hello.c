#include "hello.h"

#include <stdio.h>

void saludar(const char *nombre_modulo)
{
	if (nombre_modulo != NULL) {
		printf("Hola desde utils (%s)\n", nombre_modulo);
	}
}
