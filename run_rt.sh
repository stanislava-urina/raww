#!/usr/bin/env bash

set -Eeuo pipefail

BIN="${SOD_RAW_BIN:-./sod_raw}"
CPU_CORE="${CPU_CORE:-2}"

OLD_GOVERNOR=""
GOVERNOR_FILE=""
OLD_THP=""
THP_FILE=""
LATENCY_FD=""

cleanup() {
    set +e

    if [[ -n "$LATENCY_FD" ]]; then
        exec {LATENCY_FD}>&-
    fi

    if [[ -n "$GOVERNOR_FILE" && -n "$OLD_GOVERNOR" ]]; then
        printf '%s\n' "$OLD_GOVERNOR" > "$GOVERNOR_FILE" || true
    fi

    if [[ -n "$THP_FILE" && -n "$OLD_THP" ]]; then
        printf '%s\n' "$OLD_THP" > "$THP_FILE" || true
    fi
}

trap cleanup EXIT

if [[ $EUID -ne 0 ]]; then
    echo "Запусти скрипт через sudo:"
    echo "sudo $0$*"
    exit 1
fi

if [[ ! -x "$BIN" ]]; then
    echo "Ошибка: исполняемый файл $BIN не найден."
    echo "Сначала собери проект."
    exit 1
fi

if ! taskset -c "$CPU_CORE" true 2>/dev/null; then
    echo "Ошибка: CPU_CORE=$CPU_CORE недоступен." echo "Доступные ядра:" taskset -pc $$
    exit 1
fi

GOVERNOR_FILE="/sys/devices/system/cpu/cpu${CPU_CORE}/cpufreq/scaling_governor"

if [[ -w "$GOVERNOR_FILE" ]]; then
    OLD_GOVERNOR="$(cat "$GOVERNOR_FILE")"
    printf 'performance\n' > "$GOVERNOR_FILE" || true
fi

THP_FILE="/sys/kernel/mm/transparent_hugepage/enabled"

if [[ -w "$THP_FILE" ]]; then
    OLD_THP="$(sed -n 's/.*\[\([^]]*\)\].*/\1/p' "$THP_FILE")"
    printf 'never\n' > "$THP_FILE" || true
fi

if [[ -e /dev/cpu_dma_latency ]]; then
    exec {LATENCY_FD}>/dev/cpu_dma_latency
    printf '\0\0\0\0' >&"$LATENCY_FD" || true
fi

echo "Запуск raw Ethernet"
echo "Бинарник: $BIN"
echo "Ядро CPU: $CPU_CORE"
echo

set +e
taskset -c "$CPU_CORE" "$BIN" "$@"
STATUS=$?
set -e

exit "$STATUS"