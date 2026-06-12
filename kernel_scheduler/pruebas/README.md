# Pruebas de planificación — Kernel Scheduler

Basado en el [enunciado Plug & Pray v1.1](https://docs.google.com/document/d/1T0CglFoVRDHWXKHvNNXl62RryVkhWG9rmGyb7NDilCc/edit) — **Check de Control 2: Planificación** (FIFO, RR, largo y corto plazo).

## Ejecución automática (recomendado)

Desde la raíz del repo, en **Linux / VM de la cátedra**:

```bash
chmod +x kernel_scheduler/pruebas/ejecutar_pruebas.sh
./kernel_scheduler/pruebas/ejecutar_pruebas.sh
```

El script:
1. Compila `utils`, `memory_stick`, `swap`, `kernel_memory`, `kernel_scheduler` y `cpu`
2. Genera config temporal de memoria con `SCRIPTS_BASEPATH` apuntando a `pruebas/scripts`
3. Levanta swap → memory_stick → kernel_memory
4. Corre las 3 pruebas (FIFO, RR, largo plazo) con scheduler + CPU
5. Valida logs con `validar_planificacion.sh`

Opciones:
- `--no-build` — no recompilar
- `--keep` — dejar procesos vivos al terminar (debug)

Logs temporales: `kernel_scheduler/pruebas/run/`

---

## Antes de correr (manual)

1. **Kernel Memory** debe tener en su config:
   ```ini
   SCRIPTS_BASEPATH=/ruta/absoluta/al/repo/kernel_scheduler/pruebas/scripts
   ```
   (Ajustar la ruta a tu máquina.)

2. Levantar módulos mínimos (en Linux / VM de la cátedra):
   ```bash
   # Terminal 1 - memory_stick (si kernel_memory lo requiere)
   ./bin/memory_stick memory_stick/memory_stick.config 4096

   # Terminal 2
   ./bin/kernel_memory kernel_memory/kernel_memory.config

   # Terminal 3 - scheduler (desde raíz del repo)
   ./bin/kernel_scheduler kernel_scheduler/pruebas/configs/fifo_3_procesos.config 3

   # Terminal 4
   ./bin/cpu cpu/cpu.config 0
   ```

3. Borrar log viejo antes de cada prueba:
   ```bash
   rm -f kernel_scheduler.log
   ```

---

## Prueba 1 — FIFO + corto/largo plazo (3 procesos)

**Objetivo:** verificar cola NEW→READY (largo plazo) y orden FIFO en READY→EXEC (corto plazo).

```bash
./bin/kernel_scheduler kernel_scheduler/pruebas/configs/fifo_3_procesos.config 3
```

| Qué mirar | Log esperado |
|-----------|--------------|
| Largo plazo | `(1)(2)(3) Se crea el proceso - Estado: NEW` → `(1)(2)(3) NEW → READY` |
| Corto plazo FIFO | `(1) READY → EXEC` antes que `(2)` antes que `(3)` |
| Fin | Cada PID `finalizó su ejecución con motivo de FIN_DE_EJECUCION` |

**Validar:**
```bash
chmod +x kernel_scheduler/pruebas/validar_planificacion.sh
./kernel_scheduler/pruebas/validar_planificacion.sh kernel_scheduler.log fifo
```

---

## Prueba 2 — RR + quantum

**Objetivo:** desalojo por fin de quantum (corto plazo RR).

```bash
./bin/kernel_scheduler kernel_scheduler/pruebas/configs/rr_quantum.config rr_loop
```

- Config usa `RR_QUANTUM=3` → la CPU corta cada **3 instrucciones** (protocolo scheduler↔CPU).
- Script `rr_loop.txt`: loop de 20 iteraciones → varios desalojos.

**Log esperado:**
- `## (1) - Desalojado por fin de quantum` (una o más veces)
- `## (1) Pasa del estado EXEC al estado READY` (re-ingresos a cola)

**Validar:**
```bash
./kernel_scheduler/pruebas/validar_planificacion.sh kernel_scheduler.log rr
```

---

## Prueba 3 — Largo plazo (grado multiprogramación = 1)

**Objetivo:** con `GRADO_MULTIPROGRAMACION=1`, solo un proceso sale de NEW a la vez.

```bash
./bin/kernel_scheduler kernel_scheduler/pruebas/configs/largo_plazo.config 3
```

**Log esperado (orden temporal):**
1. Los 3 procesos se crean en NEW
2. Solo `(1) NEW → READY → EXEC`
3. `(1) finalizó...` **antes** de `(2) NEW → READY`
4. `(2) finalizó...` **antes** de `(3) NEW → READY`

**Validar:**
```bash
./kernel_scheduler/pruebas/validar_planificacion.sh kernel_scheduler.log largo_plazo
```

---

## Scripts incluidos

| Archivo | Uso |
|---------|-----|
| `scripts/proceso1.txt` | PID 1 — termina rápido |
| `scripts/proceso2.txt` | PID 2 — termina rápido |
| `scripts/proceso3.txt` | PID 3 — termina rápido |
| `scripts/rr_loop.txt` | Loop para probar RR |
| `scripts/largo_plazo_lento.txt` | Loop largo (opcional, prueba manual con path) |

---

## Problemas conocidos

- **CPU no ejecuta / sin FETCH:** el scheduler debe enviar `quantum` como 4º campo en el dispatch (`OP_DISPATCH_PROCESS`, PID, PC, **QUANTUM**). Sin eso la CPU queda bloqueada en `recv`.
- **Sin instrucciones:** revisar `SCRIPTS_BASEPATH` en kernel_memory apunte a `kernel_scheduler/pruebas/scripts`.

---

## Qué NO cubren estas pruebas (otros módulos)

- IO (SLEEP/STDOUT/STDIN) → ver `pruebas/prueba_io.txt` en la raíz del repo
- Mediano plazo (SUSP. BLOCK) → requiere `SUSPENSION_TIMEOUT` + IO larga + swap
- CMN / herencia de prioridades → configs CMN aparte (checkpoint 3)
