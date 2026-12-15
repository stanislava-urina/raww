#!/usr/bin/env bash
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TEST_SH="${SCRIPT_DIR}/test.sh"
BUILD_SH="${SCRIPT_DIR}/build_pmi.sh"
BASE_MD="${SCRIPT_DIR}/pmi.md"
OUT_MD="${SCRIPT_DIR}/pmi_with_results.md"
OUT_PDF="${SCRIPT_DIR}/pmi_with_results.pdf"
LOG_DIR="${SCRIPT_DIR}/test_logs"

IFACE="${1:-}"
NODE_ID="${2:-1}"
EXPECTED_NODES="${3:-3}"
CPU_CORE="${4:-2}"

if [[ -z "$IFACE" ]]; then
    echo "Использование: sudo bash $0 <интерфейс> [node_id] [expected_nodes] [cpu_core]"
    exit 1
fi

if [[ $EUID -ne 0 ]]; then
    exec sudo bash "$0" "$IFACE" "$NODE_ID" "$EXPECTED_NODES" "$CPU_CORE"
fi

echo "[1/3] Запуск тестов..."
bash "$TEST_SH" "$IFACE" "$NODE_ID" "$EXPECTED_NODES" "$CPU_CORE" || true

echo "[2/3] Формирование отчёта с результатами..."
if [[ ! -f "$BASE_MD" ]]; then
    echo "Ошибка: не найден $BASE_MD" >&2
    exit 1
fi

cp "$BASE_MD" "$OUT_MD"

{
    echo ""
    echo "---"
    echo ""
    echo "## 5. Автоматически собранные результаты испытаний"
    echo ""
    echo "- **Дата и время:** $(date '+%Y-%m-%d %H:%M:%S')"
    echo "- **Параметры запуска:** iface=\`$IFACE\`, node_id=\`$NODE_ID\`, expected_nodes=\`$EXPECTED_NODES\`, cpu=\`$CPU_CORE\`"
    echo ""

    for log_file in "$LOG_DIR"/*.log; do
        [[ -e "$log_file" ]] || continue
        name="$(basename "$log_file")"
        echo "### Лог: \`$name\`"
        echo ""
        echo '```text'
        grep -E "Run finished:|Average ALL:|Node [0-9]+ (connected|disconnected)|[RESTORE]|ERROR:|WARN:" "$log_file" \vert{} head -n 25 \vert{}\vert{} tail -n 15 "$log_file"
        echo '```'
        echo ""
    done
} >> "$OUT_MD"

echo "[3/3] Сборка PDF..."
if [[ -x "$BUILD_SH" ]]; then
    bash "$BUILD_SH" "$OUT_MD" "$OUT_PDF" || true
else
    echo "Скрипт $BUILD_SH не найден или не исполняемый — пропускаю шаг PDF."
fi

echo "Готово. Отчёт в Markdown: $OUT_MD"