#!/bin/bash

# Test oficial orientativo de Checkpoint 2 - Sistemas Operativos UTN FRBA
# Corre desde la RAIZ del repo: carpeta que contiene cpu, io, kernel_memory, kernel_scheduler, utils.

set -u

ROOT="$(pwd)"
OUT="/tmp/cp2_oficial_out"
SCRIPTS="$OUT/scripts"
KM_CONFIG="$OUT/kernel_memory.cp2.config"
KS_FIFO_CONFIG="$OUT/kernel_scheduler.fifo.cp2.config"
KS_RR_CONFIG="$OUT/kernel_scheduler.rr.cp2.config"
CPU_CONFIG="$OUT/cpu.cp2.config"
IO_CONFIG="$OUT/io.cp2.config"
REPORT="$OUT/reporte_cp2_oficial.txt"

PASS=0
FAIL=0
WARN=0
PIDS=()

verde="\033[0;32m"
rojo="\033[0;31m"
amarillo="\033[1;33m"
azul="\033[0;34m"
normal="\033[0m"

mkdir -p "$OUT" "$SCRIPTS"
: > "$REPORT"

linea() { echo "============================================================" | tee -a "$REPORT"; }
info() { echo -e "${azul}$1${normal}" | tee -a "$REPORT"; }
ok() { PASS=$((PASS+1)); echo -e "${verde}OK${normal} - $1" | tee -a "$REPORT"; }
fail() { FAIL=$((FAIL+1)); echo -e "${rojo}FALLA${normal} - $1" | tee -a "$REPORT"; }
warn() { WARN=$((WARN+1)); echo -e "${amarillo}AVISO${normal} - $1" | tee -a "$REPORT"; }

matar_todo() {
  for pid in "${PIDS[@]:-}"; do
    kill "$pid" 2>/dev/null || true
  done
  PIDS=()
  pkill -f "./bin/kernel_memory" 2>/dev/null || true
  pkill -f "./bin/kernel_scheduler" 2>/dev/null || true
  pkill -f "./bin/cpu" 2>/dev/null || true
  pkill -f "./bin/io" 2>/dev/null || true
  sleep 1
}

limpiar_logs() {
  find "$ROOT" -maxdepth 3 -type f -name "*.log" -delete 2>/dev/null || true
  rm -f "$OUT"/*.stdout "$OUT"/*.stderr "$OUT"/logs_*.txt 2>/dev/null || true
}

juntar_logs() {
  local destino="$1"
  {
    echo "######## STDOUTs ########"
    for f in "$OUT"/*.stdout; do [ -f "$f" ] && echo "===== $f =====" && cat "$f"; done
    echo "######## LOGS DEL REPO ########"
    find "$ROOT" -maxdepth 3 -type f -name "*.log" -print -exec sh -c 'echo "===== $1 ====="; cat "$1"' _ {} \;
  } > "$destino" 2>&1
}

logs_contienen() {
  local patron="$1"
  find "$ROOT" -maxdepth 3 -type f -name "*.log" -exec grep -E "$patron" {} + >/dev/null 2>&1
}

validar_log() {
  local desc="$1"
  local patron="$2"
  if logs_contienen "$patron"; then ok "$desc"; else fail "$desc"; fi
}

validar_static() {
  local desc="$1"
  local patron="$2"
  local ruta="$3"
  if grep -R -E "$patron" "$ruta" >/dev/null 2>&1; then ok "$desc"; else fail "$desc"; fi
}

compilar_modulo() {
  local mod="$1"
  if [ ! -d "$ROOT/$mod" ]; then fail "No existe carpeta $mod"; return; fi
  if [ ! -f "$ROOT/$mod/Makefile" ]; then fail "No existe Makefile en $mod"; return; fi
  info "Compilando $mod..."
  (cd "$ROOT/$mod" && make clean >/dev/null 2>&1 || true)
  if (cd "$ROOT/$mod" && make >"$OUT/make_${mod}.stdout" 2>"$OUT/make_${mod}.stderr"); then
    ok "$mod compila"
  else
    fail "$mod NO compila; ver $OUT/make_${mod}.stdout y $OUT/make_${mod}.stderr"
  fi
}

crear_configs() {
  cat > "$KM_CONFIG" <<EOF
LOG_LEVEL=INFO
SEGMENT_MAX_SIZE=256
ALLOCATION_STRATEGY=BEST
INSTRUCTION_DELAY=0
COMPACTION_DELAY=0
SCRIPTS_BASEPATH=$SCRIPTS
PUERTO_ESCUCHA=5001
EOF

  cat > "$KS_FIFO_CONFIG" <<EOF
LOG_LEVEL=INFO
PLANIFICATION_ALGORITHM=FIFO
ALGORITMO_CORTO_PLAZO=FIFO
QUEUES_ALGORITHMS=[FIFO,RR]
RR_QUANTUM=100
RR_QUANTUM_MS=100
GRADO_MULTIPROGRAMACION=4
QUEUE_PREEMPTION=TRUE
SUSPENSION_TIMEOUT=3000
IP_MEMORIA=127.0.0.1
PUERTO_MEMORIA=5001
PUERTO_ESCUCHA=8001
EOF

  cat > "$KS_RR_CONFIG" <<EOF
LOG_LEVEL=INFO
PLANIFICATION_ALGORITHM=RR
ALGORITMO_CORTO_PLAZO=RR
QUEUES_ALGORITHMS=[RR]
RR_QUANTUM=1
RR_QUANTUM_MS=1
GRADO_MULTIPROGRAMACION=4
QUEUE_PREEMPTION=TRUE
SUSPENSION_TIMEOUT=3000
IP_MEMORIA=127.0.0.1
PUERTO_MEMORIA=5001
PUERTO_ESCUCHA=8001
EOF

  cat > "$CPU_CONFIG" <<EOF
LOG_LEVEL=INFO
IP_KERNEL_SCHEDULER=127.0.0.1
PUERTO_KERNEL_SCHEDULER=8001
IP_KERNEL_MEMORY=127.0.0.1
PUERTO_KERNEL_MEMORY=5001
EOF

  cat > "$IO_CONFIG" <<EOF
LOG_LEVEL=INFO
IP_KERNEL=127.0.0.1
PUERTO_KERNEL=8001
EOF
}

crear_scripts() {
  mkdir -p "$SCRIPTS"

  cat > "$SCRIPTS/km_unit" <<'EOF'
NOOP
EXIT
EOF

  cat > "$SCRIPTS/proceso_fifo" <<'EOF'
SET AX 5
SET BX 2
SUM AX BX
SUB AX BX
JNZ AX 5
NOOP
EXIT
EOF

  cat > "$SCRIPTS/proceso_sleep" <<'EOF'
SET AX 1
SLEEP 300
SET BX 2
EXIT
EOF

  cat > "$SCRIPTS/proceso_stdout" <<'EOF'
SET AX 1
SET BX 2
STDOUT AX BX
EXIT
EOF

  cat > "$SCRIPTS/proceso_stdin" <<'EOF'
STDIN AX 5
EXIT
EOF

  cat > "$SCRIPTS/proceso1" <<'EOF'
MUTEX_CREATE MUTEX_1
MUTEX_LOCK MUTEX_1
SLEEP 1000
MUTEX_UNLOCK MUTEX_1
EXIT
EOF

  cat > "$SCRIPTS/proceso2" <<'EOF'
SLEEP 200
MUTEX_LOCK MUTEX_1
MUTEX_UNLOCK MUTEX_1
EXIT
EOF

  {
    for i in $(seq 1 10000); do echo "NOOP"; done
    echo "EXIT"
  } > "$SCRIPTS/proceso_rr_largo"

  cp "$SCRIPTS/proceso_rr_largo" "$SCRIPTS/proceso1_rr"
  cp "$SCRIPTS/proceso_rr_largo" "$SCRIPTS/proceso2_rr"
}

arrancar_km() {
  (cd "$ROOT/kernel_memory" && ./bin/kernel_memory "$KM_CONFIG" >"$OUT/km.stdout" 2>"$OUT/km.stderr") &
  PIDS+=("$!")
  sleep 1
}

arrancar_scheduler() {
  local config="$1"
  local proceso="$2"
  (cd "$ROOT/kernel_scheduler" && ./bin/kernel_scheduler "$config" "$proceso" >"$OUT/ks.stdout" 2>"$OUT/ks.stderr") &
  PIDS+=("$!")
  sleep 1
}

arrancar_cpu() {
  local id="$1"
  (cd "$ROOT/cpu" && ./bin/cpu "$CPU_CONFIG" "$id" >"$OUT/cpu_${id}.stdout" 2>"$OUT/cpu_${id}.stderr") &
  PIDS+=("$!")
  sleep 1
}

arrancar_io() {
  local tipo="$1"
  local input="${2:-}"
  if [ "$tipo" = "STDIN" ]; then
    (cd "$ROOT/io" && printf "%s\n" "$input" | ./bin/io "$IO_CONFIG" STDIN >"$OUT/io_stdin.stdout" 2>"$OUT/io_stdin.stderr") &
  else
    (cd "$ROOT/io" && ./bin/io "$IO_CONFIG" "$tipo" >"$OUT/io_${tipo}.stdout" 2>"$OUT/io_${tipo}.stderr") &
  fi
  PIDS+=("$!")
  sleep 1
}

prueba_estatica_cp2() {
  linea
  info "1) Revisión estática: ¿el código tiene lo que pide CP2?"
  linea

  validar_static "Scheduler tiene soporte FIFO" "FIFO" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler tiene soporte RR" "RR" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler lee la clave oficial PLANIFICATION_ALGORITHM" "PLANIFICATION_ALGORITHM" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler maneja BLOCK / cola_block" "cola_block|BLOCK" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler maneja IO SLEEP" "SLEEP" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler maneja IO STDOUT" "STDOUT" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler maneja IO STDIN" "STDIN" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler maneja MUTEX_CREATE" "MUTEX_CREATE" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler maneja MUTEX_LOCK" "MUTEX_LOCK" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler maneja MUTEX_UNLOCK" "MUTEX_UNLOCK" "$ROOT/kernel_scheduler/src"
  validar_static "Scheduler tiene cola de bloqueados por mutex" "cola_bloqueados|bloqueado por mutex" "$ROOT/kernel_scheduler/src"

  validar_static "CPU interpreta NOOP" "NOOP" "$ROOT/cpu/src"
  validar_static "CPU interpreta SET" "SET" "$ROOT/cpu/src"
  validar_static "CPU interpreta SUM" "SUM" "$ROOT/cpu/src"
  validar_static "CPU interpreta SUB" "SUB" "$ROOT/cpu/src"
  validar_static "CPU interpreta JNZ" "JNZ" "$ROOT/cpu/src"
  validar_static "CPU interpreta EXIT" "EXIT" "$ROOT/cpu/src"
  validar_static "CPU reconoce syscalls de IO" "SLEEP|STDOUT|STDIN" "$ROOT/cpu/src"
  validar_static "CPU reconoce syscalls de mutex" "MUTEX_CREATE|MUTEX_LOCK|MUTEX_UNLOCK" "$ROOT/cpu/src"

  validar_static "Kernel Memory maneja OP_CREATE_PROCESS" "OP_CREATE_PROCESS" "$ROOT/kernel_memory/src"
  validar_static "Kernel Memory maneja OP_GET_INSTRUCTION" "OP_GET_INSTRUCTION" "$ROOT/kernel_memory/src"
  validar_static "Kernel Memory maneja OP_GET_FREE_SPACE" "OP_GET_FREE_SPACE" "$ROOT/kernel_memory/src"
  validar_static "Kernel Memory tiene lectura/escritura mock de memoria de usuario" "OP_MEMORY|MEM_READ|MEM_WRITE|OP_READ_MEMORY|OP_WRITE_MEMORY|lectura mock|escritura mock|Lectura.*mock|Escritura.*mock" "$ROOT/kernel_memory/src" 

  validar_static "IO implementa SLEEP" "procesar_sleep|SLEEP" "$ROOT/io/src"
  validar_static "IO implementa STDOUT" "procesar_stdout|STDOUT" "$ROOT/io/src"
  validar_static "IO implementa STDIN" "procesar_stdin|STDIN" "$ROOT/io/src"
}

prueba_km_unit() {
  linea
  info "2) Kernel Memory unitario: crear proceso, pedir instrucciones, pedir espacio libre mock"
  linea

  limpiar_logs
  matar_todo
  arrancar_km

  cat > "$OUT/km_unit_client.py" <<'PY'
import socket, struct, sys, os
OP_HANDSHAKE_SCHEDULER=3
OP_CREATE_PROCESS=10
OP_GET_INSTRUCTION=11
OP_GET_FREE_SPACE=12
s=socket.socket()
s.settimeout(3)
s.connect(("127.0.0.1",5001))
def si(n): s.sendall(struct.pack("<i", n))
def su(n): s.sendall(struct.pack("<I", n))
def ri(): return struct.unpack("<i", s.recv(4))[0]
def recvall(n):
    data=b""
    while len(data)<n:
        chunk=s.recv(n-len(data))
        if not chunk: raise RuntimeError("socket cerrado")
        data+=chunk
    return data
si(OP_HANDSHAKE_SCHEDULER)
si(OP_CREATE_PROCESS); si(42)
path=b"km_unit"
si(len(path)); s.sendall(path)
resp=ri()
print("CREATE_RESP", resp)
for pc in [0,1]:
    si(OP_GET_INSTRUCTION); si(42); si(pc)
    ln=ri()
    txt=recvall(ln).decode() if ln>=0 else "ERR"
    print("INSTR", pc, txt)
si(OP_GET_FREE_SPACE)
print("FREE", ri())
s.close()
PY

  if python3 "$OUT/km_unit_client.py" >"$OUT/km_unit.stdout" 2>"$OUT/km_unit.stderr"; then
    grep -q "CREATE_RESP 1" "$OUT/km_unit.stdout" && ok "Kernel Memory confirma creación de proceso" || fail "Kernel Memory no confirmó creación de proceso"
    grep -q "INSTR 0 NOOP" "$OUT/km_unit.stdout" && ok "Kernel Memory devuelve instrucción PC 0" || fail "Kernel Memory no devuelve instrucción PC 0"
    grep -q "INSTR 1 EXIT" "$OUT/km_unit.stdout" && ok "Kernel Memory devuelve instrucción PC 1" || fail "Kernel Memory no devuelve instrucción PC 1"
    grep -q "FREE" "$OUT/km_unit.stdout" && ok "Kernel Memory devuelve espacio libre mock" || fail "Kernel Memory no devuelve espacio libre mock"
  else
    fail "Falló cliente unitario de Kernel Memory; ver $OUT/km_unit.stderr"
  fi

  juntar_logs "$OUT/logs_km_unit.txt"
  matar_todo
  warn "Logs de KM unitario: $OUT/logs_km_unit.txt"
}

prueba_fifo_cpu_exit() {
  linea
  info "3) Integración FIFO: largo plazo NEW->READY, corto READY->EXEC, CPU y EXIT"
  linea

  limpiar_logs
  matar_todo
  arrancar_km
  arrancar_scheduler "$KS_FIFO_CONFIG" "proceso_fifo"
  arrancar_cpu 1
  sleep 5

  validar_log "Kernel Memory creó proceso" "PID: 1 - Proceso Creado"
  validar_log "Planificación largo plazo NEW -> READY" "Pasa del estado NEW al estado READY"
  validar_log "Planificación corto plazo READY -> EXEC" "Pasa del estado READY al estado EXEC"
  validar_log "CPU hizo FETCH" "FETCH"
  validar_log "CPU ejecutó SET" "Ejecutando: SET"
  validar_log "CPU ejecutó SUM" "Ejecutando: SUM"
  validar_log "CPU ejecutó SUB" "Ejecutando: SUB"
  validar_log "CPU ejecutó EXIT" "Ejecutando: EXIT"
  validar_log "Scheduler pasó proceso a EXIT" "Pasa del estado EXEC al estado EXIT|finalizó su ejecución"

  juntar_logs "$OUT/logs_fifo_cpu_exit.txt"
  matar_todo
  warn "Logs integración FIFO: $OUT/logs_fifo_cpu_exit.txt"
}

prueba_sleep_block() {
  linea
  info "4) IO SLEEP: syscall, EXEC->BLOCK, IO, vuelta a READY y EXIT"
  linea

  limpiar_logs
  matar_todo
  arrancar_km
  arrancar_scheduler "$KS_FIFO_CONFIG" "proceso_sleep"
  arrancar_io SLEEP
  arrancar_cpu 1
  sleep 6

  validar_log "Scheduler recibió syscall SLEEP" "Solicitó syscall: SLEEP"
  validar_log "Proceso pasó EXEC -> BLOCK" "Pasa del estado EXEC al estado BLOCK"
  validar_log "IO registró Inicio de IO" "Inicio de IO"
  validar_log "IO registró Fin de IO" "Fin de IO"
  validar_log "Scheduler desbloqueó proceso y volvió a READY" "finalizó IO y pasa a READY"
  validar_log "Proceso terminó después de IO" "Pasa del estado EXEC al estado EXIT|finalizó su ejecución"

  juntar_logs "$OUT/logs_sleep_block.txt"
  matar_todo
  warn "Logs SLEEP/BLOCK: $OUT/logs_sleep_block.txt"
}

prueba_stdout() {
  linea
  info "5) IO STDOUT"
  linea

  limpiar_logs
  matar_todo
  arrancar_km
  arrancar_scheduler "$KS_FIFO_CONFIG" "proceso_stdout"
  arrancar_io STDOUT
  arrancar_cpu 1
  sleep 5

  validar_log "Scheduler recibió syscall STDOUT" "Solicitó syscall: STDOUT"
  validar_log "IO STDOUT imprimió contenido" "STDOUT AX BX|PID: .* - STDOUT"
  validar_log "IO STDOUT finalizó" "Fin de IO"
  validar_log "Scheduler desbloqueó después de STDOUT" "finalizó IO y pasa a READY"

  juntar_logs "$OUT/logs_stdout.txt"
  matar_todo
  warn "Logs STDOUT: $OUT/logs_stdout.txt"
}

prueba_stdin() {
  linea
  info "6) IO STDIN"
  linea

  limpiar_logs
  matar_todo
  arrancar_km
  arrancar_scheduler "$KS_FIFO_CONFIG" "proceso_stdin"
  arrancar_io STDIN "abcde"
  arrancar_cpu 1
  sleep 6

  validar_log "Scheduler recibió syscall STDIN" "Solicitó syscall: STDIN"
  validar_log "IO STDIN pidió caracteres" "Ingrese .* caracteres"
  validar_log "IO STDIN finalizó" "Fin de IO"
  validar_log "Scheduler recibió resultado STDIN" "STDIN recibido"
  validar_log "Scheduler desbloqueó después de STDIN" "finalizó IO y pasa a READY"

  juntar_logs "$OUT/logs_stdin.txt"
  matar_todo
  warn "Logs STDIN: $OUT/logs_stdin.txt"
}

prueba_mutex() {
  linea
  info "7) Mutex sin herencia: create, lock, bloqueo en cola, unlock"
  linea

  limpiar_logs
  matar_todo
  arrancar_km
  arrancar_scheduler "$KS_FIFO_CONFIG" "2"
  arrancar_io SLEEP
  arrancar_cpu 1
  sleep 9

  validar_log "Scheduler recibió MUTEX_CREATE" "Solicitó syscall: MUTEX_CREATE"
  validar_log "Scheduler creó mutex" "Mutex creado"
  validar_log "Algún proceso tomó mutex" "tomó mutex|Toma el Mutex"
  validar_log "Algún proceso quedó bloqueado por mutex" "bloqueado por mutex"
  validar_log "Algún proceso liberó mutex" "liberó mutex|Libera el Mutex"
  validar_log "Proceso bloqueado por mutex volvió a READY" "finalizó IO y pasa a READY|se asignó a PID"

  juntar_logs "$OUT/logs_mutex.txt"
  matar_todo
  warn "Logs Mutex: $OUT/logs_mutex.txt"
}

prueba_rr() {
  linea
  info "8) RR: desalojo por quantum"
  linea

  limpiar_logs
  matar_todo

  # Para esta prueba uso proceso1/proceso2 largos en RR.
  cp "$SCRIPTS/proceso1_rr" "$SCRIPTS/proceso1"
  cp "$SCRIPTS/proceso2_rr" "$SCRIPTS/proceso2"

  arrancar_km
  arrancar_scheduler "$KS_RR_CONFIG" "2"
  arrancar_cpu 1
  sleep 4

  validar_log "Scheduler corrió configurado en RR" "RR|quantum|READY"
  validar_log "Scheduler desalojó por fin de quantum" "Desalojado por fin de quantum|fin de quantum"

  juntar_logs "$OUT/logs_rr.txt"
  matar_todo
  warn "Logs RR: $OUT/logs_rr.txt"

  crear_scripts # restauro proceso1/proceso2 de mutex por si se reusa el script
}

trap matar_todo EXIT

linea
info "TEST OFICIAL ORIENTATIVO - CHECKPOINT 2"
linea

echo "Repo: $ROOT" | tee -a "$REPORT"
echo "Salida: $OUT" | tee -a "$REPORT"

if [ ! -d "$ROOT/kernel_scheduler" ] || [ ! -d "$ROOT/kernel_memory" ] || [ ! -d "$ROOT/cpu" ] || [ ! -d "$ROOT/io" ]; then
  fail "No estás parado en la raíz del repo. Entrá a la carpeta que contiene kernel_scheduler, kernel_memory, cpu, io, utils."
  exit 1
fi

matar_todo
limpiar_logs
crear_configs
crear_scripts

linea
info "0) Compilación"
linea
compilar_modulo utils
compilar_modulo kernel_memory
compilar_modulo kernel_scheduler
compilar_modulo cpu
compilar_modulo io

prueba_estatica_cp2
prueba_km_unit
prueba_fifo_cpu_exit
prueba_sleep_block
prueba_stdout
prueba_stdin
prueba_mutex
prueba_rr

linea
info "RESUMEN FINAL"
linea
echo -e "${verde}OK:${normal} $PASS" | tee -a "$REPORT"
echo -e "${rojo}FALLAS:${normal} $FAIL" | tee -a "$REPORT"
echo -e "${amarillo}AVISOS:${normal} $WARN" | tee -a "$REPORT"
echo "Reporte: $REPORT" | tee -a "$REPORT"
echo "Logs por prueba: $OUT/logs_*.txt" | tee -a "$REPORT"

if [ "$FAIL" -eq 0 ]; then
  ok "Checkpoint 2 pasa esta batería orientativa"
else
  fail "Checkpoint 2 NO pasa todavía esta batería orientativa"
fi

exit 0
