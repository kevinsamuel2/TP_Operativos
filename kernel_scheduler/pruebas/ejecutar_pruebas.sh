#!/usr/bin/env bash
# Compila, levanta la infraestructura del TP y ejecuta las pruebas de planificación
# del Kernel Scheduler (FIFO, RR, largo plazo).
#
# Uso:
#   ./ejecutar_pruebas.sh              # compila y prueba
#   ./ejecutar_pruebas.sh --no-build   # solo prueba (binarios ya compilados)
#   ./ejecutar_pruebas.sh --keep       # no mata procesos al salir (debug)

set -uo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PRUEBAS_DIR="$REPO_ROOT/kernel_scheduler/pruebas"
RUN_DIR="$PRUEBAS_DIR/run"
SCRIPTS_DIR="$PRUEBAS_DIR/scripts"
VALIDATOR="$PRUEBAS_DIR/validar_planificacion.sh"

DO_BUILD=1
KEEP_PROCESSES=0
INFRA_PIDS=()
SCHED_PID=""
CPU_PID=""

FAILURES=0
PASSES=0

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

log()  { echo -e "${GREEN}[INFO]${NC} $*"; }
warn() { echo -e "${YELLOW}[WARN]${NC} $*"; }
err()  { echo -e "${RED}[ERROR]${NC} $*" >&2; }

usage() {
  cat <<EOF
Uso: $(basename "$0") [opciones]

Opciones:
  --no-build   No compilar (usar binarios existentes)
  --keep       No detener procesos al finalizar (debug)
  -h, --help   Mostrar ayuda

Requisitos: Linux con so-commons-library instalada.
Los logs y configs temporales van a: kernel_scheduler/pruebas/run/
EOF
}

for arg in "$@"; do
  case "$arg" in
    --no-build) DO_BUILD=0 ;;
    --keep)     KEEP_PROCESSES=1 ;;
    -h|--help)  usage; exit 0 ;;
    *) err "Opción desconocida: $arg"; usage; exit 1 ;;
  esac
done

kill_pid() {
  local pid="$1"
  [[ -z "$pid" ]] && return 0
  kill "$pid" 2>/dev/null || true
  for _ in $(seq 1 20); do
    kill -0 "$pid" 2>/dev/null || return 0
    sleep 0.2
  done
  kill -9 "$pid" 2>/dev/null || true
}

stop_scheduler() {
  kill_pid "$SCHED_PID"
  SCHED_PID=""
}

stop_cpu() {
  kill_pid "$CPU_PID"
  CPU_PID=""
}

stop_infra() {
  stop_scheduler
  stop_cpu
  for (( i=${#INFRA_PIDS[@]}-1; i>=0; i-- )); do
    kill_pid "${INFRA_PIDS[$i]}"
  done
  INFRA_PIDS=()
}

cleanup() {
  if [[ "$KEEP_PROCESSES" -eq 1 ]]; then
    warn "Modo --keep: procesos no detenidos"
    return
  fi
  stop_infra
}

trap cleanup EXIT INT TERM

bin_path() {
  local module="$1"
  echo "$REPO_ROOT/$module/bin/$module"
}

require_binary() {
  local module="$1"
  local bin
  bin="$(bin_path "$module")"
  if [[ ! -x "$bin" ]]; then
    err "No existe ejecutable: $bin"
    err "Correr sin --no-build o compilar manualmente: cd $module && make"
    exit 1
  fi
}

build_all() {
  log "Compilando módulos..."
  local modules=(utils memory_stick swap kernel_memory kernel_scheduler cpu)
  for mod in "${modules[@]}"; do
    log "  make → $mod"
    if ! (cd "$REPO_ROOT/$mod" && make clean && make 2>&1); then
      err "Falló compilación de $mod"
      exit 1
    fi
  done
  log "Compilación OK"
}

prepare_run_dir() {
  mkdir -p "$RUN_DIR"
  rm -f "$RUN_DIR"/*.log "$RUN_DIR"/swap.bin 2>/dev/null || true
}

write_memory_config() {
  cat > "$RUN_DIR/kernel_memory.config" <<EOF
LOG_LEVEL=INFO
SEGMENT_MAX_SIZE=256
ALLOCATION_STRATEGY=BEST
INSTRUCTION_DELAY=100
COMPACTION_DELAY=30000
SCRIPTS_BASEPATH=$SCRIPTS_DIR
PUERTO_ESCUCHA=5001
EOF
  log "Config temporal kernel_memory → SCRIPTS_BASEPATH=$SCRIPTS_DIR"
}

wait_for_log() {
  local file="$1"
  local pattern="$2"
  local min_count="$3"
  local timeout="$4"
  local elapsed=0

  while (( elapsed < timeout )); do
    if [[ -f "$file" ]]; then
      local count
      count=$(grep -cE "$pattern" "$file" 2>/dev/null || echo 0)
      if (( count >= min_count )); then
        return 0
      fi
    fi
    sleep 1
    elapsed=$((elapsed + 1))
  done
  return 1
}

start_infra() {
  log "Levantando infraestructura en $RUN_DIR ..."

  cd "$RUN_DIR"

  "$REPO_ROOT/swap/bin/swap" "$REPO_ROOT/swap/swap.config" \
    > "$RUN_DIR/swap.out" 2>&1 &
  INFRA_PIDS+=($!)
  sleep 1

  "$REPO_ROOT/memory_stick/bin/memory_stick" \
    "$REPO_ROOT/memory_stick/memory_stick.config" 4096 \
    > "$RUN_DIR/memory_stick.out" 2>&1 &
  INFRA_PIDS+=($!)
  sleep 1

  "$REPO_ROOT/kernel_memory/bin/kernel_memory" "$RUN_DIR/kernel_memory.config" \
    > "$RUN_DIR/kernel_memory.out" 2>&1 &
  INFRA_PIDS+=($!)

  if ! wait_for_log "$RUN_DIR/kernel_memory.log" "Kernel Memory" 1 15; then
    warn "kernel_memory.log aún no visible; esperando 3s extra..."
    sleep 3
  fi

  log "Infraestructura base levantada (swap, memory_stick, kernel_memory)"
}

start_scheduler() {
  local config="$1"
  local arg="${2:-}"

  stop_scheduler
  rm -f "$RUN_DIR/kernel_scheduler.log"

  cd "$RUN_DIR"
  if [[ -n "$arg" ]]; then
    "$REPO_ROOT/kernel_scheduler/bin/kernel_scheduler" "$config" "$arg" \
      > "$RUN_DIR/kernel_scheduler.out" 2>&1 &
  else
    "$REPO_ROOT/kernel_scheduler/bin/kernel_scheduler" "$config" \
      > "$RUN_DIR/kernel_scheduler.out" 2>&1 &
  fi
  SCHED_PID=$!

  if ! wait_for_log "$RUN_DIR/kernel_scheduler.log" "Conectado a Kernel Memory" 1 10; then
    err "Scheduler no conectó a memoria. Ver $RUN_DIR/kernel_scheduler.out"
    return 1
  fi
  sleep 1
}

start_cpu() {
  stop_cpu
  cd "$RUN_DIR"
  "$REPO_ROOT/cpu/bin/cpu" "$REPO_ROOT/cpu/cpu.config" "0" \
    > "$RUN_DIR/cpu.out" 2>&1 &
  CPU_PID=$!
  sleep 1
}

run_test() {
  local name="$1"
  local config="$2"
  local sched_arg="$3"
  local validator_type="$4"
  local wait_pattern="$5"
  local wait_min="$6"
  local wait_timeout="$7"

  echo
  log "======== Prueba: $name ========"

  if ! start_scheduler "$config" "$sched_arg"; then
    err "Prueba $name: falló al iniciar scheduler"
    FAILURES=$((FAILURES + 1))
    return 1
  fi

  start_cpu

  if wait_for_log "$RUN_DIR/kernel_scheduler.log" "$wait_pattern" "$wait_min" "$wait_timeout"; then
    log "Prueba $name: criterio de finalización alcanzado"
  else
    warn "Prueba $name: timeout (${wait_timeout}s) — validando log parcial"
  fi

  sleep 2
  stop_scheduler
  stop_cpu

  local test_log="$RUN_DIR/log_${name}.txt"
  cp "$RUN_DIR/kernel_scheduler.log" "$test_log" 2>/dev/null || true

  if [[ ! -f "$test_log" ]]; then
    err "Prueba $name: no se generó kernel_scheduler.log"
    FAILURES=$((FAILURES + 1))
    return 1
  fi

  if "$VALIDATOR" "$test_log" "$validator_type"; then
    log "Prueba $name: VALIDACIÓN OK"
    PASSES=$((PASSES + 1))
  else
    err "Prueba $name: VALIDACIÓN FALLÓ (ver $test_log)"
    FAILURES=$((FAILURES + 1))
  fi
}

main() {
  if [[ "$(uname -s)" != "Linux" ]]; then
    warn "Este script está pensado para Linux (VM cátedra). En macOS la compilación puede fallar."
  fi

  if [[ ! -x "$VALIDATOR" ]]; then
    chmod +x "$VALIDATOR"
  fi

  prepare_run_dir
  write_memory_config

  if [[ "$DO_BUILD" -eq 1 ]]; then
    build_all
  else
    log "Omitiendo compilación (--no-build)"
  fi

  for mod in swap memory_stick kernel_memory kernel_scheduler cpu; do
    require_binary "$mod"
  done

  start_infra

  run_test "fifo" \
    "$PRUEBAS_DIR/configs/fifo_3_procesos.config" \
    "3" \
    "fifo" \
    "finalizó su ejecución" 3 45

  run_test "rr" \
    "$PRUEBAS_DIR/configs/rr_quantum.config" \
    "rr_loop" \
    "rr" \
    "finalizó su ejecución" 1 90

  run_test "largo_plazo" \
    "$PRUEBAS_DIR/configs/largo_plazo.config" \
    "3" \
    "largo_plazo" \
    "finalizó su ejecución" 3 60

  echo
  echo "========================================"
  if [[ "$FAILURES" -eq 0 ]]; then
    log "TODAS LAS PRUEBAS PASARON ($PASSES/3)"
  else
    err "PRUEBAS FALLIDAS: $FAILURES — OK: $PASSES/3"
    echo "Logs en: $RUN_DIR/"
    echo "  kernel_scheduler.out, cpu.out, kernel_memory.out"
    exit 1
  fi
}

main "$@"
