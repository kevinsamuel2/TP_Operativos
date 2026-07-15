Paso a paso para usar las nuevas configuraciones

1. Descargar los cambios

En cada máquina donde vayan a ejecutar módulos:

cd ~/Desktop/tp-2026-1c-Grupo-26

git switch pruebas-final

git pull origin pruebas-final

Deberían aparecer estas carpetas:

configuraciones/

scripts_entrega/

---

2. Dar permisos al script

Solo es necesario la primera vez:

chmod +x scripts_entrega/[configurar.sh](http://configurar.sh)

---

3. Ejecutar el script

Desde la raíz del proyecto:

./scripts_entrega/[configurar.sh](http://configurar.sh)

El script va a pedir:

IP de la máquina donde correrá Kernel Memory:

IP de la máquina donde correrá Kernel Scheduler:

Para probar todo en una sola computadora:

Kernel Memory: 127.0.0.1

Kernel Scheduler: 127.0.0.1

Para trabajar con varias máquinas, hay que ingresar las IP reales. Por ejemplo:

Kernel Memory: 192.168.0.20

Kernel Scheduler: 192.168.0.21

Conviene ejecutar el script en cada máquina donde se haya clonado el repositorio, utilizando las mismas IP.

---

4. Qué hace el script

El script toma las configuraciones originales de:

configuraciones/

y crea una copia adaptada en:

configuraciones_generadas/

En esas copias reemplaza automáticamente:

La IP de Kernel Memory.

La IP de Kernel Scheduler.

La ruta SCRIPTS_BASEPATH por la ubicación real de los pseudocódigos.

Las configuraciones originales no se modifican.

---

5. Elegir una prueba

Cada prueba tiene su propia subcarpeta. Por ejemplo:

configuraciones_generadas/base/

configuraciones_generadas/corto-plazo/

configuraciones_generadas/mediano-plazo/

configuraciones_generadas/memoria-best/

configuraciones_generadas/memoria-worst/

configuraciones_generadas/herencia-prioridades/

Para ejecutar la prueba base se usan los archivos de:

configuraciones_generadas/base/

---

6. Compilar los módulos

Desde la raíz:

for modulo in utils kernel_memory swap memory_stick kernel_scheduler io cpu; do

    make -C "$modulo" || exit 1

done

---

7. Levantar los módulos

Se recomienda usar una terminal distinta para cada módulo.

Terminal 1 — Kernel Memory

cd ~/Desktop/tp-2026-1c-Grupo-26/kernel_memory

./bin/kernel_memory \

../configuraciones_generadas/base/kernel_memory.config

Terminal 2 — SWAP

cd ~/Desktop/tp-2026-1c-Grupo-26/swap

./bin/swap \

../configuraciones_generadas/base/swap.config

Terminal 3 — Memory Stick

Para la prueba base:

cd ~/Desktop/tp-2026-1c-Grupo-26/memory_stick

./bin/memory_stick \

../configuraciones_generadas/base/memory_stick_1.config \

256

El último valor es el tamaño del Memory Stick y depende de la prueba.

Terminal 4 — Kernel Scheduler

cd ~/Desktop/tp-2026-1c-Grupo-26/kernel_scheduler

./bin/kernel_scheduler \

../configuraciones_generadas/base/kernel_scheduler.config \

PLANI_PRE_0.prc

Terminal 5 — IO SLEEP

cd ~/Desktop/tp-2026-1c-Grupo-26/io

./bin/io \

../configuraciones_generadas/base/io.config \

SLEEP

Terminal 6 — IO STDOUT

cd ~/Desktop/tp-2026-1c-Grupo-26/io

./bin/io \

../configuraciones_generadas/base/io.config \

STDOUT

Terminal 7 — IO STDIN

cd ~/Desktop/tp-2026-1c-Grupo-26/io

./bin/io \

../configuraciones_generadas/base/io.config \

STDIN

Terminal 8 — CPU

cd ~/Desktop/tp-2026-1c-Grupo-26/cpu

./bin/cpu \

../configuraciones_generadas/base/cpu.config \

1

---

8. Orden recomendado

1. Kernel Memory

2. SWAP

3. Memory Stick

4. Kernel Scheduler

5. IO SLEEP

6. IO STDOUT

7. IO STDIN

8. CPU

Antes de iniciar la CPU, conviene comprobar en el Scheduler que estén conectadas las tres IO:

IO conectada (tipo=SLEEP)

IO conectada (tipo=STDOUT)

IO conectada (tipo=STDIN)

---

9. Detener todos los módulos

Desde cualquier terminal:

pkill -f "./bin/kernel_memory" 2>/dev/null || true

pkill -f "./bin/swap" 2>/dev/null || true

pkill -f "./bin/memory_stick" 2>/dev/null || true

pkill -f "./bin/kernel_scheduler" 2>/dev/null || true

pkill -f "./bin/io" 2>/dev/null || true

pkill -f "./bin/cpu" 2>/dev/null || true

---

10. Importante sobre Git

La carpeta:

configuraciones_generadas/

se crea automáticamente cada vez que se ejecuta el script. No debe subirse a Git.

Antes de hacer un commit, se puede eliminar:

rm -rf configuraciones_generadas/

Después se vuelve a generar ejecutando:

./scripts_entrega/[configurar.sh](http://configurar.sh)