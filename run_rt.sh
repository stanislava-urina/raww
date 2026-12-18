#!/usr/bin/env bash
set -euo pipefail

BIN="${SOD_RAW_BIN:-./sod_raw}"
CPU_CORE="${CPU_CORE:-2}"
RT_PRIO="${RT_PRIO:-50}"

USER_ARGS=("$@")

ORIG_GOVERNOR=""
ORIG_THP_ENABLED=""
ORIG_THP_DEFRAG=""
ORIG_SMT_ONLINE=""
DMA_FD=""
CPU_GOVERNOR_GLOB="/sys/devices/system/cpu/cpu${CPU_CORE}/cpufreq/scaling_governor"
THP_ENABLED_PATH="/sys/kernel/mm/transparent_hugepage/enabled"
THP_DEFRAG_PATH="/sys/kernel/mm/transparent_hugepage/defrag"

find_smt_sibling() {
  local target="$1"
  local topo="/sys/devices/system/cpu/cpu${target}/topology/thread_siblings_list"
  [[ -r "$topo" ]] || return 0
  IFS=',' read -r -a sibs < "$(printf '%s' "$topo")"
  for cpu in "${sibs[@]}"; do
    if [[ "$cpu" != "$target" ]]; then
      printf '%s\n' "$cpu"
      return 0
    fi
  done
}

SMT_SIBLING="$(find_smt_sibling "$CPU_CORE" || true)"

cleanup() {
  set +e
  if [[ -n "$DMA_FD" ]]; then
    exec {DMA_FD}>&-
  fi
  if [[ -n "$ORIG_SMT_ONLINE" && -n "$SMT_SIBLING" && -w "/sys/devices/system/cpu/cpu${SMT_SIBLING}/online" ]]; then
    printf '%s\n' "$ORIG_SMT_ONLINE" > "/sys/devices/system/cpu/cpu${SMT_SIBLING}/online"
  fi
  if [[ -n "$ORIG_GOVERNOR" && -w "$CPU_GOVERNOR_GLOB" ]]; then
    printf '%s\n' "$ORIG_GOVERNOR" > "$CPU_GOVERNOR_GLOB"
  fi
  if [[ -n "$ORIG_THP_ENABLED" && -w "$THP_ENABLED_PATH" ]]; then
    printf '%s\n' "$ORIG_THP_ENABLED" > "$THP_ENABLED_PATH"
  fi
  if [[ -n "$ORIG_THP_DEFRAG" && -w "$THP_DEFRAG_PATH" ]]; then
    printf '%s\n' "$ORIG_THP_DEFRAG" > "$THP_DEFRAG_PATH"
  fi
}
trap cleanup EXIT INT TERM

if [[ -w /dev/cpu_dma_latency ]]; then
  exec {DMA_FD}>/dev/cpu_dma_latency
  printf '\x00\x00\x00\x00' >&"$DMA_FD"
fi

if [[ -n "$SMT_SIBLING" && -r "/sys/devices/system/cpu/cpu${SMT_SIBLING}/online" && -w "/sys/devices/system/cpu/cpu${SMT_SIBLING}/online" ]]; then
  ORIG_SMT_ONLINE="$(cat "/sys/devices/system/cpu/cpu${SMT_SIBLING}/online")"
  if [[ "$ORIG_SMT_ONLINE" == "1" ]]; then
    printf '0\n' > "/sys/devices/system/cpu/cpu${SMT_SIBLING}/online"
  fi
fi

if [[ -r "$CPU_GOVERNOR_GLOB" && -w "$CPU_GOVERNOR_GLOB" ]]; then
  ORIG_GOVERNOR="$(cat "$CPU_GOVERNOR_GLOB")"
  printf 'performance\n' > "$CPU_GOVERNOR_GLOB"
fi

if [[ -r "$THP_ENABLED_PATH" && -w "$THP_ENABLED_PATH" ]]; then
  ORIG_THP_ENABLED="$(sed -n 's/.*\[\([^]]*\)\].*/\1/p' "$THP_ENABLED_PATH")"
  printf 'never\n' > "$THP_ENABLED_PATH"
fi

if [[ -r "$THP_DEFRAG_PATH" && -w "$THP_DEFRAG_PATH" ]]; then
  ORIG_THP_DEFRAG="$(sed -n 's/.*\[\([^]]*\)\].*/\1/p' "$THP_DEFRAG_PATH")"
  printf 'never\n' > "$THP_DEFRAG_PATH"
fi

DEFAULT_ARGS=(
  --cpu-affinity "$CPU_CORE"
  --rt-prio "$RT_PRIO"
)

exec taskset -c "$CPU_CORE" "$BIN" "${DEFAULT_ARGS[@]}" "${USER_ARGS[@]}"