#!/bin/bash

set -u

REPO=/home/utnso/tp-2026-1c-Grupo-26
SCRIPTS_BASE="/home/utnso/plug-n-pray-pruebas"

echo "======================================"
echo " TEST INTEGRACION CHECKPOINT 2"
echo "======================================"

cd "$REPO" || exit 1

echo ""
echo "1) Matando procesos viejos..."
pkill -f "./bin/kernel_memory" 2>/dev/null || true
pkill -f "./bin/kernel_scheduler" 2>/dev/null || true
pkill -f "./bin/cpu" 2>/dev/null || true
pkill -f "./bin/io" 2>/dev/null || true
pkill -f "./bin/swap" 2>/dev/null || true

sleep 1

echo ""
echo "2) Compilando módulos..."

for MOD in utils kernel_memory kernel_scheduler cpu io swap; do
    echo "Compilando $MOD..."
    cd "$REPO/$MOD" || exit 1
    make clean
    make
    if [ $? -ne 0 ]; then
        echo "ERROR compilando $MOD"
        exit 1
    fi
done

cd "$REPO" || exit 1

echo ""
echo "3) Creando scripts de pseudocódigo..."

mkdir -p "$SCRIPTS_BASE"

cat > "$SCRIPTS_BASE/proceso0" <<'EOF'
NOOP
NOOP
EXIT
EOF

cat > "$SCRIPTS_BASE/proceso_sleep" <<'EOF'
NOOP
SLEEP 1000
NOOP
EXIT
EOF

cat > "$SCRIPTS_BASE/proceso_mutex" <<'EOF'
MUTEX_CREATE MUTEX_1
MUTEX_LOCK MUTEX_1
NOOP
MUTEX_UNLOCK MUTEX_1
EXIT
EOF

echo "Scripts creados en $SCRIPTS_BASE"

echo ""
echo "4) Limpiando logs anteriores..."

rm -f "$REPO/kernel_memory/kernel_memory.log"
rm -f "$REPO/kernel_scheduler/kernel_scheduler.log"
rm -f "$REPO/cpu"/cpu_*.log
rm -f "$REPO/io/io.log"
rm -f "$REPO/swap/swap.log"
rm -f "$REPO/swap/swap.bin"

echo ""
echo "5) Levantando Kernel Memory..."

cd "$REPO/kernel_memory" || exit 1
./bin/kernel_memory kernel_memory.config > /tmp/km_cp2.out 2>&1 &
KM_PID=$!

sleep 1

if ! kill -0 $KM_PID 2>/dev/null; then
    echo "ERROR: Kernel Memory no quedó corriendo."
    cat /tmp/km_cp2.out
    exit 1
fi

echo "Kernel Memory PID: $KM_PID"

echo ""
echo "6) Levantando SWAP..."

cd "$REPO/swap" || exit 1
./bin/swap swap.config > /tmp/swap_cp2.out 2>&1 &
SWAP_PID=$!

sleep 1

echo "SWAP PID: $SWAP_PID"

echo ""
echo "7) Levantando Kernel Scheduler..."

cd "$REPO/kernel_scheduler" || exit 1
./bin/kernel_scheduler kernel_scheduler.config proceso0 > /tmp/ks_cp2.out 2>&1 &
KS_PID=$!

sleep 1

if ! kill -0 $KS_PID 2>/dev/null; then
    echo "ERROR: Kernel Scheduler no quedó corriendo."
    cat /tmp/ks_cp2.out
    exit 1
fi

echo "Kernel Scheduler PID: $KS_PID"

echo ""
echo "8) Levantando IOs..."

cd "$REPO/io" || exit 1
./bin/io io.config SLEEP > /tmp/io_sleep_cp2.out 2>&1 &
IO_SLEEP_PID=$!

./bin/io io.config STDIN > /tmp/io_stdin_cp2.out 2>&1 &
IO_STDIN_PID=$!

./bin/io io.config STDOUT > /tmp/io_stdout_cp2.out 2>&1 &
IO_STDOUT_PID=$!

sleep 1

echo "IO SLEEP PID: $IO_SLEEP_PID"
echo "IO STDIN PID: $IO_STDIN_PID"
echo "IO STDOUT PID: $IO_STDOUT_PID"

echo ""
echo "9) Levantando CPUs..."

cd "$REPO/cpu" || exit 1
./bin/cpu cpu.config 1 > /tmp/cpu1_cp2.out 2>&1 &
CPU1_PID=$!

./bin/cpu cpu.config 2 > /tmp/cpu2_cp2.out 2>&1 &
CPU2_PID=$!

sleep 5

echo ""
echo "======================================"
echo " LOGS PRINCIPALES"
echo "======================================"

echo ""
echo "---- Kernel Memory log ----"
cat "$REPO/kernel_memory/kernel_memory.log" 2>/dev/null || echo "No existe kernel_memory.log"

echo ""
echo "---- Kernel Scheduler log ----"
cat "$REPO/kernel_scheduler/kernel_scheduler.log" 2>/dev/null || echo "No existe kernel_scheduler.log"

echo ""
echo "---- CPU logs ----"
cat "$REPO/cpu"/cpu_*.log 2>/dev/null || echo "No existen logs de CPU"

echo ""
echo "---- IO log ----"
cat "$REPO/io/io.log" 2>/dev/null || echo "No existe io.log"

echo ""
echo "---- SWAP log ----"
cat "$REPO/swap/swap.log" 2>/dev/null || echo "No existe swap.log"

echo ""
echo "======================================"
echo " VALIDACIONES RAPIDAS"
echo "======================================"

echo ""
echo "Kernel Memory:"
grep -q "Kernel Memory escuchando" "$REPO/kernel_memory/kernel_memory.log" 2>/dev/null && echo "OK - Kernel Memory levantó" || echo "FALTA - Kernel Memory levantó"
grep -q "Kernel Scheduler" "$REPO/kernel_memory/kernel_memory.log" 2>/dev/null && echo "OK - Kernel Scheduler conectado a Kernel Memory" || echo "FALTA - Scheduler conectado a Memory"
grep -q "CPU" "$REPO/kernel_memory/kernel_memory.log" 2>/dev/null && echo "OK - CPU conectada a Kernel Memory" || echo "FALTA - CPU conectada a Memory"
grep -q "SWAP" "$REPO/kernel_memory/kernel_memory.log" 2>/dev/null && echo "OK - SWAP conectado a Kernel Memory" || echo "FALTA - SWAP conectado a Memory"

echo ""
echo "Kernel Scheduler:"
grep -q "Conectado a Kernel Memory" "$REPO/kernel_scheduler/kernel_scheduler.log" 2>/dev/null && echo "OK - Scheduler conectado a Memory" || echo "FALTA - Scheduler conectado a Memory"
grep -q "CPU" "$REPO/kernel_scheduler/kernel_scheduler.log" 2>/dev/null && echo "OK - Scheduler recibió CPU" || echo "FALTA - Scheduler recibió CPU"
grep -q "IO" "$REPO/kernel_scheduler/kernel_scheduler.log" 2>/dev/null && echo "OK - Scheduler recibió IO" || echo "FALTA - Scheduler recibió IO"

echo ""
echo "CPU:"
grep -q "Conectado a Kernel Scheduler" "$REPO/cpu"/cpu_*.log 2>/dev/null && echo "OK - CPU conectó a Scheduler" || echo "FALTA - CPU conectó a Scheduler"
grep -q "Conectado a Kernel Memory" "$REPO/cpu"/cpu_*.log 2>/dev/null && echo "OK - CPU conectó a Memory" || echo "FALTA - CPU conectó a Memory"

echo ""
echo "IO:"
grep -q "Conectado a Kernel Scheduler" "$REPO/io/io.log" 2>/dev/null && echo "OK - IO conectó a Scheduler" || echo "FALTA - IO conectó a Scheduler"

echo ""
echo "SWAP:"
grep -q "Conectado a Kernel Memory" "$REPO/swap/swap.log" 2>/dev/null && echo "OK - SWAP conectó a Memory" || echo "FALTA - SWAP conectó a Memory"

echo ""
echo "10) Cerrando procesos de prueba..."

kill $CPU1_PID 2>/dev/null || true
kill $CPU2_PID 2>/dev/null || true
kill $IO_SLEEP_PID 2>/dev/null || true
kill $IO_STDIN_PID 2>/dev/null || true
kill $IO_STDOUT_PID 2>/dev/null || true
kill $KS_PID 2>/dev/null || true
kill $SWAP_PID 2>/dev/null || true
kill $KM_PID 2>/dev/null || true

echo ""
echo "======================================"
echo " TEST FINALIZADO"
echo "======================================"
