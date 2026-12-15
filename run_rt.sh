#!/usr/bin/env bash
set -uo pipefail

NODE_ID=1
EXPECTED_NODES=2
WAIT_FOR_NODES=1
INTERFACE_NAME="auto"
INTERFACE_IP="192.168.1.33"
DEST_MAC="03:00:00:00:00:01"
DATA_ETHERTYPE="0x88B5"
DISCOVERY_ETHERTYPE="0x88B6"

PAYLOAD_BYTES=2048
CHUNK_BYTES=1200
CYCLE_PERIOD_US=500
MAX_CYCLES=250000
RECEIVE_TIMEOUT_US=120
HEARTBEAT_MS=250
PEER_TIMEOUT_MS=1500

TERMINAL_GRAPH=0
GRAPH_WIDTH=48
GRAPH_REFRESH_MS=100

CPU_AFFINITY=2
RT_PRIORITY=50
LOCK_MEMORY=1

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC="${SCRIPT_DIR}/sod_raw.c"
BIN="${SCRIPT_DIR}/sod_raw"

if [[ ! -f "$SRC" ]]; then
    echo "Ошибка: исходный файл '$SRC' не найден." >&2
    exit 1
fi

FORCE_REBUILD=0
SHOW_HELP=0
CFG_CPU="$CPU_AFFINITY"
USER_ARGS=()

i=1
argc=$#
args=("$@")
while [[ $i -le$argc ]]; do
    arg="${args[$((i-1))]}"
    case "$arg" in
        --rebuild)
            FORCE_REBUILD=1
            ;;
        -h|--help)
            SHOW_HELP=1
            USER_ARGS+=("$arg")
            ;;
        --cpu)
            USER_ARGS+=("$arg")
            if [[ $i -lt$argc ]]; then
                i=$((i + 1))
                CFG_CPU="${args[$((i-1))]}"
                USER_ARGS+=("$CFG_CPU")
            fi
            ;;
        --cpu=*)
            CFG_CPU="${arg#--cpu=}"
            USER_ARGS+=("$arg")
            ;;
        *)
            USER_ARGS+=("$arg")
            ;;
    esac
    i=$((i + 1))
done

if [[ $FORCE_REBUILD -eq 1 \vert{}\vert{} ! -x "$BIN" || "$SRC" -nt "$BIN" ]]; then
    if ! command -v gcc >/dev/null 2>&1; then
        echo "Ошибка: компилятор gcc не найден. Установите: sudo apt install build-essential" >&2
        exit 1
    fi
    echo "[BUILD] Компиляция $SRC ->$BIN ..."
    gcc -std=gnu11 -O3 -march=native -mtune=native -flto -DNDEBUG -Wall -Wextra -pthread "$SRC" -o "$BIN" || exit 1
fi

if [[ $SHOW_HELP -eq 1 ]]; then
    "$BIN" --help
    echo ""
    echo "Дополнительный флаг run_rt.sh:"
    echo "  --rebuild                    Принудительно пересобрать sod_raw из sod_raw.c"
    exit 0
fi

if [[ $EUID -ne 0 ]]; then
    exec sudo bash "$0" "${USER_ARGS[@]}"
fi

declare -A ORIG_GOVERNOR
declare -A ORIG_SYSCTL
OFFLINED_SIBLINGS=()
ORIG_THP_ENABLED=""
ORIG_THP_DEFRAG=""
CLEANED_UP=0

cleanup() {
    if [[ $CLEANED_UP -eq 1 ]]; then
        return
    fi
    CLEANED_UP=1
    set +e

    exec 3>&- 2>/dev/null

    for sib in "${OFFLINED_SIBLINGS[@]}"; do
        echo 1 > "/sys/devices/system/cpu/cpu${sib}/online" 2>/dev/null
    done

    for gov_file in "${!ORIG_GOVERNOR[@]}"; do
        echo "${ORIG_GOVERNOR[$gov_file]}" > "$gov_file" 2>/dev/null
    done

    if [[ -n "$ORIG_THP_ENABLED" && -w /sys/kernel/mm/transparent_hugepage/enabled ]]; then
        echo "$ORIG_THP_ENABLED" > /sys/kernel/mm/transparent_hugepage/enabled 2>/dev/null
    fi
    if [[ -n "$ORIG_THP_DEFRAG" && -w /sys/kernel/mm/transparent_hugepage/defrag ]]; then
        echo "$ORIG_THP_DEFRAG" > /sys/kernel/mm/transparent_hugepage/defrag 2>/dev/null
    fi

    for key in "${!ORIG_SYSCTL[@]}"; do
        sysctl -w "${key}=${ORIG_SYSCTL[$key]}" >/dev/null 2>&1
    done

    echo "[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние."
}

trap cleanup EXIT INT TERM

echo "[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=${CFG_CPU})..."

if [[ -w /dev/cpu_dma_latency ]]; then
    exec 3>/dev/cpu_dma_latency
    printf '\x00\x00\x00\x00' >&3
fi

SIB_FILE="/sys/devices/system/cpu/cpu${CFG_CPU}/topology/thread_siblings_list"
if [[ "$CFG_CPU" =~ ^[0-9]+$ && "$CFG_CPU" -ge 0 && -f "$SIB_FILE" ]]; then
    SIBLINGS=$(tr ',' '\n' < "$SIB_FILE" | awk -F'-' '{
        if (NF == 2) { for (i=$1; i<=$2; i++) print i }
        else print $1
    }')
    for sib in $SIBLINGS; do
        if [[ "$sib" != "$CFG_CPU" && -w "/sys/devices/system/cpu/cpu${sib}/online" ]]; then
            if [[ "$(cat "/sys/devices/system/cpu/cpu${sib}/online")" == "1