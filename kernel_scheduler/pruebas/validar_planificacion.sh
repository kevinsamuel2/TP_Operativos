#!/usr/bin/env bash
# Valida logs del Kernel Scheduler según el enunciado (Check 2 - Planificación).
# Uso: ./validar_planificacion.sh [archivo_log] [fifo|rr|largo_plazo]

set -u

LOG="${1:-kernel_scheduler.log}"
TEST="${2:-fifo}"

if [[ ! -f "$LOG" ]]; then
  echo "ERROR: no existe el log '$LOG'"
  exit 1
fi

ok=0
fail=0

check() {
  local desc="$1"
  local pattern="$2"
  if grep -qE "$pattern" "$LOG"; then
    echo "[OK]   $desc"
    ok=$((ok + 1))
  else
    echo "[FAIL] $desc"
    echo "       patrón: $pattern"
    fail=$((fail + 1))
  fi
}

check_count_ge() {
  local desc="$1"
  local pattern="$2"
  local min="$3"
  local count
  count=$(grep -cE "$pattern" "$LOG" || true)
  if [[ "$count" -ge "$min" ]]; then
    echo "[OK]   $desc ($count veces, mínimo $min)"
    ok=$((ok + 1))
  else
    echo "[FAIL] $desc ($count veces, mínimo $min)"
    fail=$((fail + 1))
  fi
}

echo "=== Validando $TEST en $LOG ==="
echo

# Comunes a todas las pruebas de planificación
check "Conexión a Kernel Memory" "## Conectado a Kernel Memory"
check "Creación en NEW" "Se crea el proceso - Estado: NEW"
check "Largo plazo NEW -> READY" "Pasa del estado NEW al estado READY"
check "Corto plazo READY -> EXEC" "Pasa del estado READY al estado EXEC"
check "Fin de ejecución" "finalizó su ejecución"

case "$TEST" in
  fifo)
    echo
    echo "--- FIFO (3 procesos, orden 1 -> 2 -> 3) ---"
    check "Proceso 1 pasa a EXEC" "## \\(1\\) Pasa del estado READY al estado EXEC"
    check "Proceso 2 pasa a EXEC" "## \\(2\\) Pasa del estado READY al estado EXEC"
    check "Proceso 3 pasa a EXEC" "## \\(3\\) Pasa del estado READY al estado EXEC"

    if grep -q "## (1) Pasa del estado READY al estado EXEC" "$LOG" && \
       grep -q "## (2) Pasa del estado READY al estado EXEC" "$LOG" && \
       grep -q "## (3) Pasa del estado READY al estado EXEC" "$LOG"; then
      line1=$(grep -n "## (1) Pasa del estado READY al estado EXEC" "$LOG" | head -1 | cut -d: -f1)
      line2=$(grep -n "## (2) Pasa del estado READY al estado EXEC" "$LOG" | head -1 | cut -d: -f1)
      line3=$(grep -n "## (3) Pasa del estado READY al estado EXEC" "$LOG" | head -1 | cut -d: -f1)
      if [[ "$line1" -lt "$line2" && "$line2" -lt "$line3" ]]; then
        echo "[OK]   Orden FIFO de despacho: 1 antes que 2 antes que 3"
        ok=$((ok + 1))
      else
        echo "[FAIL] Orden FIFO de despacho incorrecto (líneas: 1=$line1 2=$line2 3=$line3)"
        fail=$((fail + 1))
      fi
    fi
    ;;

  rr)
    echo
    echo "--- RR (desalojo por quantum) ---"
    check_count_ge "Al menos un desalojo por quantum" "Desalojado por fin de quantum" 1
    check_count_ge "Varias transiciones EXEC -> READY" "Pasa del estado EXEC al estado READY" 2
    ;;

  largo_plazo)
    echo
    echo "--- Largo plazo (GRADO_MULTIPROGRAMACION=1, 3 procesos) ---"
    # Con grado 1, el segundo NEW->READY debe aparecer después del EXIT del primero
    if grep -q "## (1) finalizó su ejecución" "$LOG" && \
       grep -q "## (2) Pasa del estado NEW al estado READY" "$LOG"; then
      line_exit1=$(grep -n "## (1) finalizó su ejecución" "$LOG" | head -1 | cut -d: -f1)
      line_ready2=$(grep -n "## (2) Pasa del estado NEW al estado READY" "$LOG" | head -1 | cut -d: -f1)
      if [[ "$line_exit1" -lt "$line_ready2" ]]; then
        echo "[OK]   PID 2 entra a READY solo después de que PID 1 finaliza (grado multiprogramación)"
        ok=$((ok + 1))
      else
        echo "[FAIL] PID 2 pasó a READY antes de que PID 1 finalice"
        fail=$((fail + 1))
      fi
    else
      echo "[FAIL] No se encontraron logs de EXIT(1) y NEW->READY(2)"
      fail=$((fail + 1))
    fi

    if grep -q "## (2) finalizó su ejecución" "$LOG" && \
       grep -q "## (3) Pasa del estado NEW al estado READY" "$LOG"; then
      line_exit2=$(grep -n "## (2) finalizó su ejecución" "$LOG" | head -1 | cut -d: -f1)
      line_ready3=$(grep -n "## (3) Pasa del estado NEW al estado READY" "$LOG" | head -1 | cut -d: -f1)
      if [[ "$line_exit2" -lt "$line_ready3" ]]; then
        echo "[OK]   PID 3 entra a READY solo después de que PID 2 finaliza"
        ok=$((ok + 1))
      else
        echo "[FAIL] PID 3 pasó a READY antes de que PID 2 finalice"
        fail=$((fail + 1))
      fi
    else
      echo "[FAIL] No se encontraron logs de EXIT(2) y NEW->READY(3)"
      fail=$((fail + 1))
    fi
    ;;

  *)
    echo "ERROR: test desconocido '$TEST'. Usar: fifo | rr | largo_plazo"
    exit 1
    ;;
esac

echo
echo "=== Resultado: $ok OK, $fail FAIL ==="
[[ "$fail" -eq 0 ]]
