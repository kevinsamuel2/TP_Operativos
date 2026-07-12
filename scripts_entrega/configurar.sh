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

read -r -p "IP de la máquina donde correrá Kernel Memory: " IP_MEMORY
read -r -p "IP de la máquina donde correrá Kernel Scheduler: " IP_SCHEDULER

echo
echo "Ruta detectada del TP:"
echo "$TP_ROOT"
echo

validar_ip() {
    local ip="$1"
    local -a octetos
    local octeto

    # Debe tener el formato número.número.número.número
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

if ! validar_ip "$IP_MEMORY"; then
    echo "Error: la IP de Kernel Memory no es válida: $IP_MEMORY"
    exit 1
fi

if ! validar_ip "$IP_SCHEDULER"; then
    echo "Error: la IP de Kernel Scheduler no es válida: $IP_SCHEDULER"
    exit 1
fi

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

echo "Eliminando configuraciones generadas anteriormente..."

rm -rf -- "$CONFIGURACIONES_LISTAS"

echo "Copiando configuraciones originales..."

cp -a -- "$CONFIGURACIONES" "$CONFIGURACIONES_LISTAS"

echo "Reemplazando direcciones IP..."

find "$CONFIGURACIONES_LISTAS" -type f -name "*.config" \
    -exec sed -i \
    -e "s|^IP_KERNEL_MEMORY=.*|IP_KERNEL_MEMORY=$IP_MEMORY|" \
    -e "s|^IP_MEMORIA=.*|IP_MEMORIA=$IP_MEMORY|" \
    -e "s|^IP_KERNEL_SCHEDULER=.*|IP_KERNEL_SCHEDULER=$IP_SCHEDULER|" \
    -e "s|^IP_KERNEL=.*|IP_KERNEL=$IP_SCHEDULER|" \
    {} +

echo "Configurando la ruta de pseudocódigos..."

find "$CONFIGURACIONES_LISTAS" \
    -type f \
    -name "kernel_memory.config" \
    -exec sed -i \
    "s|^SCRIPTS_BASEPATH=.*|SCRIPTS_BASEPATH=$SCRIPTS_PATH|" \
    {} +

verificar_valor() {
    local clave="$1"
    local esperado="$2"
    local archivo
    local valor

    while IFS= read -r archivo; do
        valor="$(sed -n "s/^${clave}=//p" "$archivo")"

        if [[ -n "$valor" && "$valor" != "$esperado" ]]; then
            echo "Error en $archivo"
            echo "Se esperaba: $clave=$esperado"
            echo "Se encontró: $clave=$valor"
            return 1
        fi
    done < <(
        grep -Rl "^${clave}=" "$CONFIGURACIONES_LISTAS" \
            --include="*.config"
    )
}

echo "Verificando configuraciones generadas..."

verificar_valor "IP_KERNEL_MEMORY" "$IP_MEMORY"
verificar_valor "IP_MEMORIA" "$IP_MEMORY"
verificar_valor "IP_KERNEL_SCHEDULER" "$IP_SCHEDULER"
verificar_valor "IP_KERNEL" "$IP_SCHEDULER"
verificar_valor "SCRIPTS_BASEPATH" "$SCRIPTS_PATH"

echo
echo "======================================"
echo " Configuraciones generadas correctamente"
echo "======================================"
echo
echo "Directorio generado:"
echo "$CONFIGURACIONES_LISTAS"
echo
echo "Kernel Memory:    $IP_MEMORY:5001"
echo "Kernel Scheduler: $IP_SCHEDULER:8001"
echo "Scripts:          $SCRIPTS_PATH"