#!/bin/bash

set -u

ROOT="$(pwd)"
SCRIPTS="/home/utnso/plug-n-pray-pruebas"
OUT="/tmp/test_mutex_cp2"

mkdir -p "$SCRIPTS"
mkdir -p "$OUT"

echo "============================================================"
echo " TEST MUTEX CP2"
echo "============================================================"

echo ""
echo "1) Matando procesos viejos..."
pkill -f "./bin/kernel_memory" 2>/dev/null || true
pkill -f "./bin/kernel_scheduler" 2>/dev/null || true
pkill -f "./bin/cpu" 2>/dev/null || true
pkill -f "./bin/io" 2>/dev/null || true
pkill -f "./bin/swap" 2>/dev/null || true
sleep 1

echo ""
echo "2) Creando scripts de prueba..."

cat > "$SCRIPTS/proceso1" <<'EOF'
MUTEX_CREATE MUTEX_1
MUTEX_LOCK MUTEX_1
NOOP
MUTEX_UNLOCK MUTEX_1
EXIT
EOF

cat > "$SCRIPTS/proceso2" <<'EOF'
NOOP
MUTEX_LOCK MUTEX_1
NOOP
MUTEX_UNLOCK MUTEX_1
EXIT
EOF

echo "Proceso1:"
cat "$SCRIPTS/proceso1"
echo ""
echo "Proceso2:"
cat "$SCRIPTS/proceso2"

echo ""
echo "3) Limpiando logs anteriores..."
rm -f "$ROOT/kernel_memory"/*.log
rm -f "$ROOT/kernel_scheduler"/*.log
rm -f "$ROOT/cpu"/*.log
rm -f "$OUT"/*

echo ""
echo "4) Compilando..."
cd "$ROOT/utils" && make clean && make || exit 1
cd "$ROOT/kernel_memory" && make clean && make || exit 1
cd "$ROOT/kernel_scheduler" && make clean && make || exit 1
cd "$ROOT/cpu" && make clean && make || exit 1

echo ""
echo "5) Levantando Kernel Memory..."
cd "$ROOT/kernel_memory"
./bin/kernel_memory kernel_memory.config > "$OUT/km.stdout" 2> "$OUT/km.stderr" &
KM_PID=$!
sleep 1

echo ""
echo "6) Levantando Kernel Scheduler con 2 procesos iniciales..."
cd "$ROOT/kernel_scheduler"
./bin/kernel_scheduler kernel_scheduler.config 2 > "$OUT/ks.stdout" 2> "$OUT/ks.stderr" &
KS_PID=$!
sleep 1

echo ""
echo "7) Levantando CPU..."
cd "$ROOT/cpu"
./bin/cpu cpu.config 1 > "$OUT/cpu.stdout" 2> "$OUT/cpu.stderr" &
CPU_PID=$!

echo ""
echo "8) Esperando ejecución..."
sleep 8

echo ""
echo "9) Cerrando procesos..."
kill $CPU_PID 2>/dev/null || true
kill $KS_PID 2>/dev/null || true
kill $KM_PID 2>/dev/null || true
sleep 1

echo ""
echo "============================================================"
echo " LOG KERNEL SCHEDULER"
echo "============================================================"
cat "$ROOT/kernel_scheduler/kernel_scheduler.log" 2>/dev/null || echo "No existe kernel_scheduler.log"

echo ""
echo "============================================================"
echo " LOG CPU"
echo "============================================================"
cat "$ROOT/cpu/cpu_1.log" 2>/dev/null || echo "No existe cpu_1.log"

echo ""
echo "============================================================"
echo " VALIDACIONES MUTEX"
echo "============================================================"

LOGS="$ROOT/kernel_scheduler/kernel_scheduler.log $ROOT/cpu/cpu_1.log"

grep -E "Solicitó syscall: MUTEX_CREATE" $LOGS >/dev/null 2>&1 && echo "OK - Scheduler recibió MUTEX_CREATE" || echo "FALLA - Scheduler recibió MUTEX_CREATE"
grep -E "Mutex creado" $LOGS >/dev/null 2>&1 && echo "OK - Scheduler creó mutex" || echo "FALLA - Scheduler creó mutex"
grep -E "tomó mutex|Toma el Mutex" $LOGS >/dev/null 2>&1 && echo "OK - Algún proceso tomó mutex" || echo "FALLA - Algún proceso tomó mutex"
grep -E "bloqueado por mutex" $LOGS >/dev/null 2>&1 && echo "OK - Algún proceso quedó bloqueado por mutex" || echo "FALLA - Algún proceso quedó bloqueado por mutex"
grep -E "liberó mutex|Libera el Mutex" $LOGS >/dev/null 2>&1 && echo "OK - Algún proceso liberó mutex" || echo "FALLA - Algún proceso liberó mutex"
grep -E "finalizó IO y pasa a READY|se asignó a PID" $LOGS >/dev/null 2>&1 && echo "OK - Proceso bloqueado volvió a READY" || echo "FALLA - Proceso bloqueado volvió a READY"

echo ""
echo "Logs auxiliares en: $OUT"
