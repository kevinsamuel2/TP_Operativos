#!/usr/bin/env bash

# Termina ante errores, variables inexistentes o fallos en pipelines.
set -euo pipefail

# Obtiene el directorio donde se encuentra este script.
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

# La raíz del TP es la carpeta superior a scripts_entrega.
TP_ROOT="$(cd -- "$SCRIPT_DIR/.." && pwd)"

CONFIGURACIONES="$TP_ROOT/configuraciones"
CONFIGURACIONES_LISTAS="$TP_ROOT/configuraciones_generadas"
SCRIPTS_PATH="$TP_ROOT/pruebas/catedra-preliminares"

echo "======================================"
echo " Configuración de despliegue - Grupo 26"
echo "======================================"
echo

read -r -p "IP de CPU (si corresponde, dejar vacío para omitir): " IP_CPU
read -r -p "IP de IO (si corresponde, dejar vacío para omitir): " IP_IO
read -r -p "IP de Kernel Memory: " IP_KERNEL_MEMORY
read -r -p "IP de Memory Stick: " IP_MEMORY_STICK
read -r -p "IP de Kernel Scheduler: " IP_KERNEL_SCHEDULER
read -r -p "IP de Swap (si corresponde, dejar vacío para omitir): " IP_SWAP

echo
echo "Ruta detectada del TP:"
echo "$TP_ROOT"
echo

# --------------------------------------------------
# Validación de direcciones IPv4
# --------------------------------------------------

validar_ip() {
    local ip="$1"
    local -a octetos
    local octeto

    # Debe tener el formato número.número.número.número.
    if [[ ! "$ip" =~ ^([0-9]{1,3}\.){3}[0-9]{1,3}$ ]]; then
        return 1
    fi

    IFS='.' read -r -a octetos <<< "$ip"

    # Cada número debe estar entre 0 y 255.
    for octeto in "${octetos[@]}"; do
        if ((10#$octeto > 255)); then
            return 1
        fi
    done

    return 0
}

# Validaciones opcionales: si se ingresó un valor no vacío, validar formato.
if [[ -n "$IP_CPU" ]] && ! validar_ip "$IP_CPU"; then
    echo "Error: la IP de CPU no es válida: $IP_CPU"
    exit 1
fi

if [[ -n "$IP_IO" ]] && ! validar_ip "$IP_IO"; then
    echo "Error: la IP de IO no es válida: $IP_IO"
    exit 1
fi

if ! validar_ip "$IP_KERNEL_MEMORY"; then
    echo "Error: la IP de Kernel Memory no es válida: $IP_KERNEL_MEMORY"
    exit 1
fi

if ! validar_ip "$IP_MEMORY_STICK"; then
    echo "Error: la IP de Memory Stick no es válida: $IP_MEMORY_STICK"
    exit 1
fi

if ! validar_ip "$IP_KERNEL_SCHEDULER"; then
    echo "Error: la IP de Kernel Scheduler no es válida: $IP_KERNEL_SCHEDULER"
    exit 1
fi

if [[ -n "$IP_SWAP" ]] && ! validar_ip "$IP_SWAP"; then
    echo "Error: la IP de Swap no es válida: $IP_SWAP"
    exit 1
fi

# --------------------------------------------------
# Validación de carpetas y pseudocódigos
# --------------------------------------------------

if [[ ! -d "$CONFIGURACIONES" ]]; then
    echo "Error: no se encontró la carpeta de configuraciones:"
    echo "$CONFIGURACIONES"
    exit 1
fi

if [[ ! -d "$SCRIPTS_PATH" ]]; then
    echo "Error: no se encontró la carpeta de pseudocódigos:"
    echo "$SCRIPTS_PATH"
    exit 1
fi

if ! compgen -G "$SCRIPTS_PATH/*.prc" > /dev/null; then
    echo "Error: no se encontraron archivos .prc en:"
    echo "$SCRIPTS_PATH"
    exit 1
fi

# --------------------------------------------------
# Generación de configuraciones
# --------------------------------------------------

echo "Eliminando configuraciones generadas anteriormente..."

rm -rf -- "$CONFIGURACIONES_LISTAS"

echo "Copiando configuraciones originales..."

cp -a -- "$CONFIGURACIONES" "$CONFIGURACIONES_LISTAS"

echo "Reemplazando direcciones IP de Kernel Memory y Scheduler..."

find "$CONFIGURACIONES_LISTAS" \
    -type f \
    -name "*.config" \
    -exec sed -i \
    -e "s|^IP_KERNEL_MEMORY=.*|IP_KERNEL_MEMORY=$IP_KERNEL_MEMORY|" \
    -e "s|^IP_MEMORIA=.*|IP_MEMORIA=$IP_KERNEL_MEMORY|" \
    -e "s|^IP_KERNEL_SCHEDULER=.*|IP_KERNEL_SCHEDULER=$IP_KERNEL_SCHEDULER|" \
    -e "s|^IP_KERNEL=.*|IP_KERNEL=$IP_KERNEL_SCHEDULER|" \
    {} +

# Reemplazos opcionales para IO/CPU/SWAP si se ingresaron
if [[ -n "$IP_IO" ]]; then
    find "$CONFIGURACIONES_LISTAS" -type f -name "*.config" -exec sed -i -e "s|^IP_IO=.*|IP_IO=$IP_IO|" -e "s|^IP_KERNEL_IO=.*|IP_KERNEL_IO=$IP_IO|" {} + || true
fi

if [[ -n "$IP_CPU" ]]; then
    find "$CONFIGURACIONES_LISTAS" -type f -name "*.config" -exec sed -i -e "s|^IP_CPU=.*|IP_CPU=$IP_CPU|" {} + || true
fi

if [[ -n "$IP_SWAP" ]]; then
    find "$CONFIGURACIONES_LISTAS" -type f -name "*.config" -exec sed -i -e "s|^IP_SWAP=.*|IP_SWAP=$IP_SWAP|" {} + || true
fi

# --------------------------------------------------
# Configuración de la IP propia de los Memory Stick
# --------------------------------------------------

echo "Configurando la IP de los Memory Stick..."

CANTIDAD_CONFIGS_STICK=0

while IFS= read -r -d '' archivo; do
    CANTIDAD_CONFIGS_STICK=$((CANTIDAD_CONFIGS_STICK + 1))

    if grep -q "^IP_MEMORY_STICK=" "$archivo"; then
        sed -i \
            "s|^IP_MEMORY_STICK=.*|IP_MEMORY_STICK=$IP_MEMORY_STICK|" \
            "$archivo"
    else
        # Si la clave todavía no existe, la agrega al archivo.
        printf '\nIP_MEMORY_STICK=%s\n' "$IP_MEMORY_STICK" >> "$archivo"
    fi
done < <(
    find "$CONFIGURACIONES_LISTAS" \
        -type f \
        -name "memory_stick_*.config" \
        -print0
)

if ((CANTIDAD_CONFIGS_STICK == 0)); then
    echo "Error: no se encontraron configuraciones de Memory Stick."
    exit 1
fi

# --------------------------------------------------
# Configuración de pseudocódigos
# --------------------------------------------------

echo "Configurando la ruta de pseudocódigos..."

find "$CONFIGURACIONES_LISTAS" \
    -type f \
    -name "kernel_memory.config" \
    -exec sed -i \
    "s|^SCRIPTS_BASEPATH=.*|SCRIPTS_BASEPATH=$SCRIPTS_PATH|" \
    {} +

# --------------------------------------------------
# Verificación de resultados
# --------------------------------------------------

verificar_valor() {
    local clave="$1"
    local esperado="$2"
    local archivo
    local valor
    local encontrados=0

    while IFS= read -r archivo; do
        encontrados=$((encontrados + 1))

        valor="$(sed -n "s/^${clave}=//p" "$archivo" | tail -n 1)"

        if [[ "$valor" != "$esperado" ]]; then
            echo "Error en $archivo"
            echo "Se esperaba: $clave=$esperado"
            echo "Se encontró: $clave=$valor"
            return 1
        fi
    done < <(
        grep -Rl \
            "^${clave}=" \
            "$CONFIGURACIONES_LISTAS" \
            --include="*.config" ||
            true
    )

    if ((encontrados == 0)); then
        echo "Error: no se encontró la clave $clave en las configuraciones."
        return 1
    fi
}

echo "Verificando configuraciones generadas..."

verificar_valor "IP_KERNEL_MEMORY" "$IP_KERNEL_MEMORY"
verificar_valor "IP_MEMORIA" "$IP_KERNEL_MEMORY" || true
verificar_valor "IP_KERNEL_SCHEDULER" "$IP_KERNEL_SCHEDULER"
verificar_valor "IP_KERNEL" "$IP_KERNEL_SCHEDULER" || true
verificar_valor "SCRIPTS_BASEPATH" "$SCRIPTS_PATH"

# Verificar que cada memory_stick_*.config tenga la clave IP_MEMORY_STICK
while IFS= read -r -d '' archivo; do
    if ! grep -q "^IP_MEMORY_STICK=" "$archivo"; then
        echo "Error: $archivo no contiene IP_MEMORY_STICK"
        exit 1
    fi
done < <(
    find "$CONFIGURACIONES_LISTAS" -type f -name "memory_stick_*.config" -print0
)

echo
echo "======================================"
echo " Configuraciones generadas correctamente"
echo "======================================"
echo
echo "Directorio generado:"
echo "$CONFIGURACIONES_LISTAS"
echo
echo "Kernel Memory:    $IP_KERNEL_MEMORY:5001"
echo "Kernel Scheduler: $IP_KERNEL_SCHEDULER:8001"
echo "Memory Stick:     $IP_MEMORY_STICK"
if [[ -n "$IP_CPU" ]]; then
    echo "CPU:              $IP_CPU"
fi
if [[ -n "$IP_IO" ]]; then
    echo "IO:               $IP_IO"
fi
if [[ -n "$IP_SWAP" ]]; then
    echo "Swap:             $IP_SWAP"
fi
echo "Scripts:          $SCRIPTS_PATH"
echo
