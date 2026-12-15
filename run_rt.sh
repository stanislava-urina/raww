#!/usr/bin/env bash
set -uo pipefail

# ==================== НАСТРОЙКИ УЗЛА (можно переопределять флагами) ====================
NODE_ID=1
EXPECTED_NODES=2
WAIT_FOR_NODES=1              # 1 = ждать подключения остальных узлов, 0 = старт сразу
INTERFACE_NAME="auto"         # имя интерфейса (например eth0 / enp3s0) или "auto" (по IP)
INTERFACE_IP="192.168.1.33"   # IP сетевого интерфейса (используется при INTERFACE_NAME="auto")
DEST_MAC="03:00:00:00:00:01"
DATA_ETHERTYPE="0x88B5"
DISCOVERY_ETHERTYPE="0x88B6"

PAYLOAD_BYTES=2048
CHUNK_BYTES=1200
CYCLE_PERIOD_US=500
MAX_CYCLES=250000             # 0 = бесконечный прогон (остановка по Ctrl+C)
RECEIVE_TIMEOUT_US=120
HEARTBEAT_MS=250
PEER_TIMEOUT_MS=1500

TERMINAL_GRAPH=0              # 1 = живая гистограмма в терминале, 0 = только итог
GRAPH_WIDTH=48
GRAPH_REFRESH_MS=100

CPU_AFFINITY=2                # ядро CPU для RT-потока (-1 = без привязки)
RT_PRIORITY=50                # приоритет SCHED_FIFO (1..99, 0 = обычный планировщик)
LOCK_MEMORY=1                 # 1 = mlockall (блокировка памяти в RAM)
# =======================================================================================

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC="${SCRIPT_DIR}/sod_raw.c"
BIN="${SCRIPT_DIR}/sod_raw"

if [[ ! -f "$SRC" ]]; then
    echo "Ошибка: исходный файл '$SRC' не найден." >&2
    exit 1
fi

# Разбираем служебные флаги скрипта (--rebuild, --help) и отслеживаем --cpu
FORCE_REBUILD=0
SHOW_HELP=0
CFG_CPU="$CPU_AFFINITY"
USER_ARGS=()

i=1
argc=$#
args=("$@")
while [[ $i -le $argc ]]; do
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
            if [[ $i -lt $argc ]]; then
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

# Автосборка бинарного файла при отсутствии или изменении sod_raw.c
if [[ $FORCE_REBUILD -eq 1 || ! -x "$BIN" || "$SRC" -nt "$BIN" ]]; then
    if ! command -v gcc >/dev/null 2>&1; then
        echo "Ошибка: компилятор gcc не найден. Установите: sudo apt install build-essential" >&2
        exit 1
    fi
    echo "[BUILD] Компиляция $SRC -> $BIN ..."
    gcc -std=gnu11 -O3 -march=native -mtune=native -flto -DNDEBUG -Wall -Wextra -pthread "$SRC" -o "$BIN" || exit 1
fi

if [[ $SHOW_HELP -eq 1 ]]; then
    "$BIN" --help
    echo ""
    echo "Дополнительный флаг run_rt.sh:"
    echo "  --rebuild                    Принудительно пересобрать sod_raw из sod_raw.c"
    exit 0
fi

# Для Raw Ethernet (AF_PACKET), SCHED_FIFO, mlockall и тюнинга ядра нужны права root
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

    # 1. Закрываем /dev/cpu_dma_latency -> разрешаем штатные C-states
    exec 3>&- 2>/dev/null

    # 2. Включаем обратно SMT-близнецов
    for sib in "${OFFLINED_SIBLINGS[@]}"; do
        echo 1 > "/sys/devices/system/cpu/cpu${sib}/online" 2>/dev/null
    done

    # 3. Возвращаем CPU governor
    for gov_file in "${!ORIG_GOVERNOR[@]}"; do
        echo "${ORIG_GOVERNOR[$gov_file]}" > "$gov_file" 2>/dev/null
    done

    # 4. Возвращаем THP
    if [[ -n "$ORIG_THP_ENABLED" && -w /sys/kernel/mm/transparent_hugepage/enabled ]]; then
        echo "$ORIG_THP_ENABLED" > /sys/kernel/mm/transparent_hugepage/enabled 2>/dev/null
    fi
    if [[ -n "$ORIG_THP_DEFRAG" && -w /sys/kernel/mm/transparent_hugepage/defrag ]]; then
        echo "$ORIG_THP_DEFRAG" > /sys/kernel/mm/transparent_hugepage/defrag 2>/dev/null
    fi

    # 5. Возвращаем sysctl
    for key in "${!ORIG_SYSCTL[@]}"; do
        sysctl -w "${key}=${ORIG_SYSCTL[$key]}" >/dev/null 2>&1
    done

    echo "[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние."
}

trap cleanup EXIT INT TERM

echo "[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=${CFG_CPU})..."

# 1. Блокируем глубокие C-states (держим C0)
if [[ -w /dev/cpu_dma_latency ]]; then
    exec 3>/dev/cpu_dma_latency
    printf '\x00\x00\x00\x00' >&3
fi

# 2. Отключаем SMT-близнеца (Hyper-Threading) для целевого ядра
SIB_FILE="/sys/devices/system/cpu/cpu${CFG_CPU}/topology/thread_siblings_list"
if [[ "$CFG_CPU" =~ ^[0-9]+$ && "$CFG_CPU" -ge 0 && -f "$SIB_FILE" ]]; then
    SIBLINGS=$(tr ',' '\n' < "$SIB_FILE" | awk -F'-' '{
        if (NF == 2) { for (i=$1; i<=$2; i++) print i }
        else print $1
    }')
    for sib in $SIBLINGS; do
        if [[ "$sib" != "$CFG_CPU" && -w "/sys/devices/system/cpu/cpu${sib}/online" ]]; then
            if [[ "$(cat "/sys/devices/system/cpu/cpu${sib}/online")" == "1" ]]; then
                echo 0 > "/sys/devices/system/cpu/cpu${sib}/online" 2>/dev/null && OFFLINED_SIBLINGS+=("$sib")
            fi
        fi
    done
fi

# 3. Максимальная частота CPU (performance)
for gov_file in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    if [[ -f "$gov_file" ]]; then
        ORIG_GOVERNOR["$gov_file"]="$(cat "$gov_file")"
        echo "performance" > "$gov_file" 2>/dev/null || true
    fi
done

# 4. Отключаем Transparent Huge Pages (защита от пауз дефрагментации памяти)
if [[ -w /sys/kernel/mm/transparent_hugepage/enabled ]]; then
    ORIG_THP_ENABLED="$(awk '{for(i=1;i<=NF;i++) if($i ~ /^\[.*\]$/) {gsub(/[\[\]]/,"",$i); print $i}}' /sys/kernel/mm/transparent_hugepage/enabled)"
    echo never > /sys/kernel/mm/transparent_hugepage/enabled 2>/dev/null || true
fi
if [[ -w /sys/kernel/mm/transparent_hugepage/defrag ]]; then
    ORIG_THP_DEFRAG="$(awk '{for(i=1;i<=NF;i++) if($i ~ /^\[.*\]$/) {gsub(/[\[\]]/,"",$i); print $i}}' /sys/kernel/mm/transparent_hugepage/defrag)"
    echo never > /sys/kernel/mm/transparent_hugepage/defrag 2>/dev/null || true
fi

# 5. Тонкая настройка ядра без net.core.busy_poll
SYSCTL_TARGETS=(
    "kernel.sched_rt_runtime_us=-1"
    "kernel.nmi_watchdog=0"
    "kernel.watchdog=0"
    "kernel.numa_balancing=0"
    "vm.stat_interval=60"
    "net.core.rmem_max=16777216"
    "net.core.wmem_max=16777216"
    "net.core.netdev_max_backlog=16384"
)

for entry in "${SYSCTL_TARGETS[@]}"; do
    key="${entry%%=*}"
    val="${entry#*=}"
    if cur="$(sysctl -n "$key" 2>/dev/null)"; then
        ORIG_SYSCTL["$key"]="$cur"
        sysctl -w "${key}=${val}" >/dev/null 2>&1 || true
    fi
done

DEFAULT_ARGS=(
    --node-id "$NODE_ID"
    --expected-nodes "$EXPECTED_NODES"
    --wait-for-nodes "$WAIT_FOR_NODES"
    --iface "$INTERFACE_NAME"
    --ip "$INTERFACE_IP"
    --dest-mac "$DEST_MAC"
    --data-ethertype "$DATA_ETHERTYPE"
    --discovery-ethertype "$DISCOVERY_ETHERTYPE"
    --payload "$PAYLOAD_BYTES"
    --chunk "$CHUNK_BYTES"
    --period-us "$CYCLE_PERIOD_US"
    --max-cycles "$MAX_CYCLES"
    --timeout-us "$RECEIVE_TIMEOUT_US"
    --heartbeat-ms "$HEARTBEAT_MS"
    --peer-timeout-ms "$PEER_TIMEOUT_MS"
    --terminal-graph "$TERMINAL_GRAPH"
    --graph-width "$GRAPH_WIDTH"
    --graph-refresh-ms "$GRAPH_REFRESH_MS"
    --cpu "$CPU_AFFINITY"
    --rt-prio "$RT_PRIORITY"
    --lock-mem "$LOCK_MEMORY"
)

# 6. Запуск приложения: стартуем на служебном ядре 0 (там остаётся Discovery),
# а главный RT-поток обмена в sod_raw сам перенесётся на CFG_CPU с SCHED_FIFO.
if [[ "$CFG_CPU" =~ ^[0-9]+$ && "$CFG_CPU" -gt 0 ]]; then
    taskset -c 0 "$BIN" "${DEFAULT_ARGS[@]}" "${USER_ARGS[@]}"
else
    "$BIN" "${DEFAULT_ARGS[@]}" "${USER_ARGS[@]}"
fi
