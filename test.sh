#!/usr/bin/env bash
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RUN_RT="${SCRIPT_DIR}/run_rt.sh"
BIN="${SCRIPT_DIR}/sod_raw"
LOG_DIR="${SCRIPT_DIR}/test_logs"

IFACE="${1:-}"
NODE_ID="${2:-1}"
EXPECTED_NODES="${3:-3}"
CPU_CORE="${4:-2}"

if [[ -z "$IFACE" ]]; then
    echo "Использование: sudo bash $0 <интерфейс> [node_id] [expected_nodes] [cpu_core]"
    echo "Пример для узла 2 из 3: sudo bash $0 enp5s0f0 2 3 2"
    exit 1
fi

if [[ $EUID -ne 0 ]]; then
    exec sudo bash "$0" "$IFACE" "$NODE_ID" "$EXPECTED_NODES" "$CPU_CORE"
fi

mkdir -p "$LOG_DIR"
PASS=0
FAIL=0

record_pass() { echo -e "  [PASS] $1"; PASS=$((PASS + 1)); }
record_fail() { echo -e "  [FAIL] $1"; FAIL=$((FAIL + 1)); }

cleanup_procs() {
    pkill -INT -f "[s]od_raw" 2>/dev/null || true
    sleep 1
    pkill -KILL -f "[s]od_raw" 2>/dev/null || true
}

trap 'cleanup_procs' EXIT

echo "=================================================================="
echo " Запуск программы испытаний (ПМИ) для sod_raw"
echo " Интерфейс: $IFACE | Node ID: $NODE_ID | Всего узлов: $EXPECTED_NODES | CPU: $CPU_CORE"
echo " Логи сохраняются в: $LOG_DIR"
echo "=================================================================="

# ------------------------------------------------------------------
# [0/4] Проверка сборки sod_raw.c
# ------------------------------------------------------------------
echo -e "\n[0/4] Проверка сборки sod_raw.c..."
cleanup_procs
if timeout -k 3 30 bash "$RUN_RT" --help >/dev/null 2>&1 && [[ -x "$BIN" ]]; then
    record_pass "Компиляция sod_raw.c прошла без ошибок"
else
    record_fail "Не удалось скомпилировать sod_raw.c или таймаут сборки"
    exit 1
fi

# ------------------------------------------------------------------
# [TC-03a] Негативные тесты валидации конфигурации
# ------------------------------------------------------------------
echo -e "\n[TC-03a] Проверка валидации граничных и некорректных параметров..."
if "$BIN" --payload 512 >/dev/null 2>&1; then
    record_fail "Программа приняла payload < 1024 байт"
else
    record_pass "Отклонён payload=512 Б (< 1024 Б)"
fi

if "$BIN" --payload 150000 >/dev/null 2>&1; then
    record_fail "Программа приняла payload > 102400 байт"
else
    record_pass "Отклонён payload=150000 Б (> 102400 Б)"
fi

if "$BIN" --chunk 2000 >/dev/null 2>&1; then
    record_fail "Программа приняла chunk > 1470 байт"
else
    record_pass "Отклонён chunk=2000 Б (> 1470 Б)"
fi

# ------------------------------------------------------------------
# [TC-01] Функциональный тест (5000 циклов) + остановка по SIGINT
# ------------------------------------------------------------------
echo -e "\n[TC-01] Функциональный тест обмена (2048 Б, 5000 циклов)..."
cleanup_procs
LOG_TC01="${LOG_DIR}/tc01_functional.log"
timeout -k 3 45 bash "$RUN_RT" \
    --node-id "$NODE_ID" \
    --expected-nodes "$EXPECTED_NODES" \
    --iface "$IFACE" \
    --payload 2048 \
    --chunk 1200 \
    --period-us 500 \
    --timeout-us 120 \
    --max-cycles 5000 \
    --cpu "$CPU_CORE" >"$LOG_TC01" 2>&1
RC=$?

if [[ $RC -eq 0 ]] && grep -q "Run finished: 5000 cycles" "$LOG_TC01" && grep -q "\[RESTORE\]" "$LOG_TC01"; then
    record_pass "Выполнено 5000 циклов, настройки ядра восстановлены (tc01_functional.log)"
else
    record_fail "Сбой или таймаут в TC-01 (код=$RC). См. $LOG_TC01"
fi

echo "  [*] Проверка непрерывного режима с остановкой по SIGINT..."
cleanup_procs
LOG_TC01_INF="${LOG_DIR}/tc01_continuous_sigint.log"
bash "$RUN_RT" \
    --node-id "$NODE_ID" \
    --expected-nodes "$EXPECTED_NODES" \
    --iface "$IFACE" \
    --payload 2048 \
    --max-cycles 0 \
    --cpu "$CPU_CORE" >"$LOG_TC01_INF" 2>&1 &
PID_INF=$!

sleep 3
kill -INT "$PID_INF" 2>/dev/null || true
pkill -INT -f "[s]od_raw" 2>/dev/null || true

# Ждём выход максимум 5 секунд, затем добиваем принудительно, чтобы скрипт не вис
for _ in 1 2 3 4 5; do
    if ! kill -0 "$PID_INF" 2>/dev/null; then
        break
    fi
    sleep 1
done
if kill -0 "$PID_INF" 2>/dev/null; then
    pkill -KILL -f "[s]od_raw" 2>/dev/null || true
    kill -KILL "$PID_INF" 2>/dev/null || true
fi
wait "$PID_INF" 2>/dev/null || true

if grep -q "Final histogram" "$LOG_TC01_INF" && grep -q "\[RESTORE\]" "$LOG_TC01_INF"; then
    record_pass "Непрерывный цикл остановлен с выводом статистики и восстановлением ядра"
else
    record_fail "Некорректная остановка непрерывного цикла (см. $LOG_TC01_INF)"
fi

# ------------------------------------------------------------------
# [TC-03b] Граничные объёмы данных (1 КБ, 10 КБ, 50 КБ, 100 КБ)
# ------------------------------------------------------------------
echo -e "\n[TC-03b] Тест граничных объёмов полезной нагрузки..."
for SIZE in 1024 10240 51200 102400; do
    cleanup_procs
    KB=$((SIZE / 1024))
    LOG_SIZE="${LOG_DIR}/tc03_payload_${KB}kb.log"
    PERIOD=500
    TIMEOUT=150
    LIMIT_SEC=45
    if [[ $SIZE -ge 51200 ]]; then
        PERIOD=2000
        TIMEOUT=1000
        LIMIT_SEC=60
    fi

    timeout -k 3 "$LIMIT_SEC" bash "$RUN_RT" \
        --node-id "$NODE_ID" \
        --expected-nodes "$EXPECTED_NODES" \
        --iface "$IFACE" \
        --payload "$SIZE" \
        --chunk 1400 \
        --period-us "$PERIOD" \
        --timeout-us "$TIMEOUT" \
        --max-cycles 3000 \
        --cpu "$CPU_CORE" >"$LOG_SIZE" 2>&1
    RC=$?

    if [[ $RC -eq 0 ]] && grep -q "Run finished: 3000 cycles" "$LOG_SIZE"; then
        AVG_LINE=$(grep "Average ALL:" "$LOG_SIZE" | head -n 1 || true)
        record_pass "Пакет ${KB} КБ (${SIZE} Б): 3000 циклов | ${AVG_LINE}"
    else
        record_fail "Ошибка или таймаут при ${KB} КБ (код=$RC). См. $LOG_SIZE"
    fi
done

# ------------------------------------------------------------------
# [TC-02] Тест производительности (50 000 циклов, порог <= 200 мкс)
# ------------------------------------------------------------------
echo -e "\n[TC-02] Тест производительности (50 000 циклов, порог Average <= 200 мкс)..."
cleanup_procs
LOG_TC02="${LOG_DIR}/tc02_performance.log"
timeout -k 3 120 bash "$RUN_RT" \
    --node-id "$NODE_ID" \
    --expected-nodes "$EXPECTED_NODES" \
    --iface "$IFACE" \
    --payload 2048 \
    --chunk 1200 \
    --period-us 500 \
    --timeout-us 120 \
    --max-cycles 50000 \
    --cpu "$CPU_CORE" >"$LOG_TC02" 2>&1
RC=$?

AVG_US=$(awk '/Average ALL:/ {print $3}' "$LOG_TC02" | head -n 1)
if [[ $RC -eq 0 && -n "$AVG_US" ]]; then
    IS_OK=$(awk -v avg="$AVG_US" 'BEGIN {print (avg <= 200.0) ? 1 : 0}')
    if [[ "$IS_OK" -eq 1 ]]; then
        record_pass "Среднее время цикла = ${AVG_US} мкс <= 200 мкс (tc02_performance.log)"
    else
        record_fail "Среднее время цикла = ${AVG_US} мкс > 200 мкс (см. $LOG_TC02)"
    fi
else
    record_fail "Сбой или таймаут в TC-02 (код=$RC). См. $LOG_TC02"
fi

echo -e "\n=================================================================="
echo " ИТОГ ИСПЫТАНИЙ: УСПЕШНО = $PASS | ОШИБОК = $FAIL"
echo " Логи сохранены в: $LOG_DIR"
echo "=================================================================="