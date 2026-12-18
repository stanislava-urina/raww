Поняла, без лишних выдумок — давай приведём в порядок ровно три файла с их обычными именами: `run_rt.sh`, `sod_raw.c` и `config.ini`.

Ниже — готовые варианты прямо текстом (чтобы можно было скопировать и заменить свои файлы).

### Что исправила

* **`sod_raw.c`**:
* Убрала тестовый флаг `--crash-core` и функцию `trigger_test_core_crash` (с падением по `NULL`).
* Убрала неиспользуемое поле `peer_status_interval_ms` из `Config`, дефолтов и парсера INI.
* Разделила счётчик потерь и таймаутов: `lost_packets` считает недобор узлов (`remote_expected - complete_count`), а `lost_timeout_cycles` отдельно считает циклы `>= 1000` мкс и выводит их как `>=1000us`.


* **`run_rt.sh`**:
* Оставила запуск `./sod_raw` по умолчанию (как у вас было в `run_rt_4.sh`).
* Убрала лишний `sudo tee` внутри `cleanup()` (скрипт и так идёт от `root`).
* Заменила `echo` на `printf` при записи sysfs-параметров.


* **`config.ini`**:
* Оставила твои текущие параметры без изменений (`node_id=1`, `expected_nodes=3`, `interface_name=enp1s0f0`, `payload_size_bytes=2048`, `chunk_payload_bytes=1200`, `cycle_period_us=500`, `receive_timeout_us=1000`, `max_cycles=1000`, `cpu_affinity=2`).



---

### `config.ini`

```ini
node_id=1
expected_nodes=3
interface_name=enp1s0f0
payload_size_bytes=2048
chunk_payload_bytes=1200
cycle_period_us=500
receive_timeout_us=1000
max_cycles=1000
cpu_affinity=2

```

### `run_rt.sh`

```bash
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
    echo "sudo $0 $*"
    exit 1
fi

if [[ ! -x "$BIN" ]]; then
    echo "Ошибка: исполняемый файл $BIN не найден."
    echo "Сначала собери проект."
    exit 1
fi

if ! taskset -c "$CPU_CORE" true 2>/dev/null; then
    echo "Ошибка: CPU_CORE=$CPU_CORE недоступен."
    echo "Доступные ядра:"
    taskset -pc $$
    exit 1
fi

GOVERNOR_FILE="/sys/devices/system/cpu/cpu${CPU_CORE}/cpufreq/scaling_governor"

if [[ -w "$GOVERNOR_FILE" ]]; then
    OLD_GOVERNOR="$(cat "$GOVERNOR_FILE")"
    printf 'performance\n' > "$GOVERNOR_FILE" || true
fi

THP_FILE="/sys/kernel/mm/transparent_hugepage/enabled"

if [[ -w "$THP_FILE" ]]; then
    OLD_THP="$(cat "$THP_FILE")"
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

```

### `sod_raw.c`

```c
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define SOD_DATA_MAGIC         0x534f4432u
#define SOD_BEACON_MAGIC       0x534f4448u
#define MAX_NODES              256
#define RING_CAP               1000
#define MAX_FRAME_SIZE         1522
#define MAX_CONN_LOG           4096
#define PACKET_LOSS_TIMEOUT_NS 1000000LL

#pragma pack(push, 1)
typedef struct {
    uint8_t  dest[ETH_ALEN];
    uint8_t  src[ETH_ALEN];
    uint16_t ethertype;
} EthHeader;

typedef struct {
    uint32_t magic;
    uint16_t ver;
    uint16_t reserved;
    uint32_t node;
    uint64_t seq;
    uint32_t total;
    uint16_t idx;
    uint16_t count;
    uint16_t len;
} DataHeader;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t pad;
    uint32_t id;
} BeaconHeader;
#pragma pack(pop)

typedef struct {
    int      node_id;
    int      expected_nodes;
    bool     wait_for_nodes;

    char     interface_name[IFNAMSIZ];
    char     interface_ip[INET_ADDRSTRLEN];
    char     dest_mac[32];
    uint16_t data_ethertype;
    uint16_t discovery_ethertype;

    size_t   payload_size_bytes;
    size_t   chunk_payload_bytes;

    int      cycle_period_us;
    int      max_cycles;
    int      receive_timeout_us;
    int      heartbeat_interval_ms;
    int      peer_timeout_ms;

    bool     terminal_graph;
    int      graph_width;
    int      graph_refresh_ms;

    int      cpu_affinity;
    int      realtime_priority;
    bool     lock_memory;
    char     csv_path[256];
} Config;

static volatile sig_atomic_t g_stop = 0;

static void handle_signal(int sig) {
    (void)sig;
    g_stop = 1;
}

static inline uint64_t htonll_u64(uint64_t v) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return ((uint64_t)htonl((uint32_t)(v & 0xFFFFFFFFu)) << 32) |
           (uint64_t)htonl((uint32_t)(v >> 32));
#else
    return v;
#endif
}

static inline uint64_t ntohll_u64(uint64_t v) {
    return htonll_u64(v);
}

static inline int64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
}

static inline struct timespec ns_to_timespec(int64_t ns) {
    struct timespec ts;
    if (ns < 0) ns = 0;
    ts.tv_sec  = (time_t)(ns / 1000000000LL);
    ts.tv_nsec = (long)(ns % 1000000000LL);
    return ts;
}

static void config_set_defaults(Config *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->node_id                 = 1;
    cfg->expected_nodes          = 2;
    cfg->wait_for_nodes          = true;

    snprintf(cfg->interface_name, sizeof(cfg->interface_name), "%s", "auto");
    snprintf(cfg->interface_ip, sizeof(cfg->interface_ip), "%s", "192.168.1.33");
    snprintf(cfg->dest_mac, sizeof(cfg->dest_mac), "%s", "03:00:00:00:00:01");
    cfg->data_ethertype          = 0x88B5;
    cfg->discovery_ethertype     = 0x88B6;

    cfg->payload_size_bytes      = 2048;
    cfg->chunk_payload_bytes     = 1200;

    cfg->cycle_period_us         = 500;
    cfg->max_cycles              = 250000;
    cfg->receive_timeout_us      = 1000;
    cfg->heartbeat_interval_ms   = 250;
    cfg->peer_timeout_ms         = 1500;

    cfg->terminal_graph          = false;
    cfg->graph_width             = 48;
    cfg->graph_refresh_ms        = 100;

    cfg->cpu_affinity            = 2;
    cfg->realtime_priority       = 50;
    cfg->lock_memory             = true;
    snprintf(cfg->csv_path, sizeof(cfg->csv_path), "%s", "node1.csv");
}

static bool parse_bool(const char *s, bool *out) {
    if (strcmp(s, "1") == 0 || strcmp(s, "true") == 0 || strcmp(s, "TRUE") == 0 || strcmp(s, "yes") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(s, "0") == 0 || strcmp(s, "false") == 0 || strcmp(s, "FALSE") == 0 || strcmp(s, "no") == 0) {
        *out = false;
        return true;
    }
    return false;
}

static bool parse_u16_auto(const char *s, uint16_t *out) {
    char *end = NULL;
    errno = 0;
    unsigned long v = strtoul(s, &end, 0);
    if (errno != 0 || end == s || *end != '\0' || v == 0 || v > 0xFFFFu) {
        return false;
    }
    *out = (uint16_t)v;
    return true;
}

static bool parse_int_strict(const char *s, int *out) {
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool parse_size_strict(const char *s, size_t *out) {
    char *end = NULL;
    errno = 0;
    unsigned long v = strtoul(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') {
        return false;
    }
    *out = (size_t)v;
    return true;
}

static char *trim_inplace(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                       s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

static bool config_load_ini(Config *cfg, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "ERROR: Cannot open config: %s (%s)\n", path, strerror(errno));
        return false;
    }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim_inplace(line);
        char *val = trim_inplace(eq + 1);
        if (*key == '\0' || *val == '\0') continue;

        bool ok = true;
        if (strcmp(key, "node_id") == 0) ok = parse_int_strict(val, &cfg->node_id);
        else if (strcmp(key, "expected_nodes") == 0) ok = parse_int_strict(val, &cfg->expected_nodes);
        else if (strcmp(key, "wait_for_nodes") == 0) ok = parse_bool(val, &cfg->wait_for_nodes);
        else if (strcmp(key, "interface_name") == 0) snprintf(cfg->interface_name, sizeof(cfg->interface_name), "%s", val);
        else if (strcmp(key, "interface_ip") == 0) snprintf(cfg->interface_ip, sizeof(cfg->interface_ip), "%s", val);
        else if (strcmp(key, "dest_mac") == 0) snprintf(cfg->dest_mac, sizeof(cfg->dest_mac), "%s", val);
        else if (strcmp(key, "data_ethertype") == 0) ok = parse_u16_auto(val, &cfg->data_ethertype);
        else if (strcmp(key, "discovery_ethertype") == 0) ok = parse_u16_auto(val, &cfg->discovery_ethertype);
        else if (strcmp(key, "payload_size_bytes") == 0) ok = parse_size_strict(val, &cfg->payload_size_bytes);
        else if (strcmp(key, "chunk_payload_bytes") == 0) ok = parse_size_strict(val, &cfg->chunk_payload_bytes);
        else if (strcmp(key, "cycle_period_us") == 0) ok = parse_int_strict(val, &cfg->cycle_period_us);
        else if (strcmp(key, "max_cycles") == 0) ok = parse_int_strict(val, &cfg->max_cycles);
        else if (strcmp(key, "receive_timeout_us") == 0) ok = parse_int_strict(val, &cfg->receive_timeout_us);
        else if (strcmp(key, "heartbeat_interval_ms") == 0) ok = parse_int_strict(val, &cfg->heartbeat_interval_ms);
        else if (strcmp(key, "peer_timeout_ms") == 0) ok = parse_int_strict(val, &cfg->peer_timeout_ms);
        else if (strcmp(key, "graph_width") == 0) ok = parse_int_strict(val, &cfg->graph_width);
        else if (strcmp(key, "graph_refresh_ms") == 0) ok = parse_int_strict(val, &cfg->graph_refresh_ms);
        else if (strcmp(key, "terminal_graph") == 0) ok = parse_bool(val, &cfg->terminal_graph);
        else if (strcmp(key, "cpu_affinity") == 0) ok = parse_int_strict(val, &cfg->cpu_affinity);
        else if (strcmp(key, "realtime_priority") == 0) ok = parse_int_strict(val, &cfg->realtime_priority);
        else if (strcmp(key, "lock_memory") == 0) ok = parse_bool(val, &cfg->lock_memory);
        else if (strcmp(key, "csv_path") == 0) snprintf(cfg->csv_path, sizeof(cfg->csv_path), "%s", val);

        if (!ok) {
            fprintf(stderr, "ERROR: Invalid value for config key '%s': %s\n", key, val);
            fclose(f);
            return false;
        }
    }
    fclose(f);
    return true;
}

static bool config_validate(const Config *cfg) {
    if (cfg->node_id <= 0 || cfg->node_id >= MAX_NODES) {
        fprintf(stderr, "ERROR: node_id must be 1..255\n");
        return false;
    }
    if (cfg->expected_nodes < 1) {
        fprintf(stderr, "ERROR: expected_nodes must be >= 1\n");
        return false;
    }
    if (cfg->payload_size_bytes < 1024 || cfg->payload_size_bytes > 102400) {
        fprintf(stderr, "ERROR: payload_size_bytes must be 1024..102400\n");
        return false;
    }
    if (cfg->chunk_payload_bytes < 256 || cfg->chunk_payload_bytes > 1470) {
        fprintf(stderr, "ERROR: chunk_payload_bytes must be 256..1470 (safe Ethernet MTU)\n");
        return false;
    }
    if (cfg->data_ethertype == cfg->discovery_ethertype) {
        fprintf(stderr, "ERROR: data_ethertype and discovery_ethertype must differ\n");
        return false;
    }
    if (cfg->cpu_affinity < -1) {
        fprintf(stderr, "ERROR: cpu_affinity must be -1 or a CPU index\n");
        return false;
    }
    if (cfg->realtime_priority < 0 || cfg->realtime_priority > 99) {
        fprintf(stderr, "ERROR: realtime_priority must be 0..99\n");
        return false;
    }
    if (cfg->max_cycles < 0) {
        fprintf(stderr, "ERROR: max_cycles must be >= 0\n");
        return false;
    }
    if (cfg->receive_timeout_us < 0 || cfg->cycle_period_us < 0) {
        fprintf(stderr, "ERROR: timeouts and period must be >= 0\n");
        return false;
    }
    if (cfg->graph_width < 8) {
        fprintf(stderr, "ERROR: graph_width must be >= 8\n");
        return false;
    }
    return true;
}

static void print_usage(const char *prog) {
    printf(
        "Usage: %s [options]\n\n"
        "Options:\n"
        "  --config <path>              Load optional INI config file first\n"
        "  --node-id <1..255>           Node ID (default: 1)\n"
        "  --expected-nodes <N>         Total expected nodes (default: 2)\n"
        "  --wait-for-nodes <0|1>       Wait for all peers before start (default: 1)\n"
        "  --iface <name|auto>          Network interface name or 'auto' (default: auto)\n"
        "  --ip <ipv4>                  Interface IP when --iface auto (default: 192.168.1.33)\n"
        "  --dest-mac <xx:..:xx>        Destination L2 MAC (default: 03:00:00:00:00:01)\n"
        "  --data-ethertype <hex>       Data EtherType (default: 0x88B5)\n"
        "  --discovery-ethertype <hex>  Discovery EtherType (default: 0x88B6)\n"
        "  --payload <bytes>            Payload size 1024..102400 (default: 2048)\n"
        "  --chunk <bytes>              Chunk payload 256..1470 (default: 1200)\n"
        "  --period-us <us>             Cycle period in us (default: 500)\n"
        "  --max-cycles <N>             Max cycles, 0=infinite (default: 250000)\n"
        "  --timeout-us <us>            Receive timeout in us (default: 120)\n"
        "  --heartbeat-ms <ms>          Discovery beacon interval ms (default: 250)\n"
        "  --peer-timeout-ms <ms>       Peer disconnect timeout ms (default: 1500)\n"
        "  --terminal-graph <0|1>       Live terminal histogram (default: 0)\n"
        "  --graph-width <N>            Histogram bar width (default: 48)\n"
        "  --graph-refresh-ms <ms>      Live histogram refresh ms (default: 100)\n"
        "  --cpu <idx|-1>               CPU core affinity for RT loop (default: 2)\n"
        "  --rt-prio <0..99>            SCHED_FIFO priority, 0=off (default: 50)\n"
        "  --lock-mem <0|1>             mlockall RAM lock (default: 1)\n"
        "  --csv <path>                 CSV output file path (default: node1.csv)\n"
        "  -h, --help                   Show this help\n",
        prog
    );
}

static bool parse_args(Config *cfg, int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            exit(0);
        }
        if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            if (!config_load_ini(cfg, argv[++i])) return false;
        }
    }

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        const char *val = NULL;
        char key_buf[64];

        if (strcmp(arg, "--config") == 0) {
            i++;
            continue;
        }
        if (arg[0] != '-') {
            if (!config_load_ini(cfg, arg)) return false;
            continue;
        }

        const char *eq = strchr(arg, '=');
        if (eq) {
            size_t klen = (size_t)(eq - arg);
            if (klen >= sizeof(key_buf)) {
                fprintf(stderr, "ERROR: Unknown option: %s\n", arg);
                return false;
            }
            memcpy(key_buf, arg, klen);
            key_buf[klen] = '\0';
            arg = key_buf;
            val = eq + 1;
        } else {
            if (i + 1 >= argc) {
                fprintf(stderr, "ERROR: Missing value for option: %s\n", arg);
                return false;
            }
            val = argv[++i];
        }

        bool ok = true;
        if (strcmp(arg, "--node-id") == 0) ok = parse_int_strict(val, &cfg->node_id);
        else if (strcmp(arg, "--expected-nodes") == 0) ok = parse_int_strict(val, &cfg->expected_nodes);
        else if (strcmp(arg, "--wait-for-nodes") == 0) ok = parse_bool(val, &cfg->wait_for_nodes);
        else if (strcmp(arg, "--iface") == 0) snprintf(cfg->interface_name, sizeof(cfg->interface_name), "%s", val);
        else if (strcmp(arg, "--ip") == 0) snprintf(cfg->interface_ip, sizeof(cfg->interface_ip), "%s", val);
        else if (strcmp(arg, "--dest-mac") == 0) snprintf(cfg->dest_mac, sizeof(cfg->dest_mac), "%s", val);
        else if (strcmp(arg, "--data-ethertype") == 0) ok = parse_u16_auto(val, &cfg->data_ethertype);
        else if (strcmp(arg, "--discovery-ethertype") == 0) ok = parse_u16_auto(val, &cfg->discovery_ethertype);
        else if (strcmp(arg, "--payload") == 0) ok = parse_size_strict(val, &cfg->payload_size_bytes);
        else if (strcmp(arg, "--chunk") == 0) ok = parse_size_strict(val, &cfg->chunk_payload_bytes);
        else if (strcmp(arg, "--period-us") == 0) ok = parse_int_strict(val, &cfg->cycle_period_us);
        else if (strcmp(arg, "--max-cycles") == 0) ok = parse_int_strict(val, &cfg->max_cycles);
        else if (strcmp(arg, "--timeout-us") == 0) ok = parse_int_strict(val, &cfg->receive_timeout_us);
        else if (strcmp(arg, "--heartbeat-ms") == 0) ok = parse_int_strict(val, &cfg->heartbeat_interval_ms);
        else if (strcmp(arg, "--peer-timeout-ms") == 0) ok = parse_int_strict(val, &cfg->peer_timeout_ms);
        else if (strcmp(arg, "--terminal-graph") == 0) ok = parse_bool(val, &cfg->terminal_graph);
        else if (strcmp(arg, "--graph-width") == 0) ok = parse_int_strict(val, &cfg->graph_width);
        else if (strcmp(arg, "--graph-refresh-ms") == 0) ok = parse_int_strict(val, &cfg->graph_refresh_ms);
        else if (strcmp(arg, "--cpu") == 0) ok = parse_int_strict(val, &cfg->cpu_affinity);
        else if (strcmp(arg, "--rt-prio") == 0) ok = parse_int_strict(val, &cfg->realtime_priority);
        else if (strcmp(arg, "--lock-mem") == 0) ok = parse_bool(val, &cfg->lock_memory);
        else if (strcmp(arg, "--csv") == 0) snprintf(cfg->csv_path, sizeof(cfg->csv_path), "%s", val);
        else {
            fprintf(stderr, "ERROR: Unknown option: %s\n", arg);
            return false;
        }

        if (!ok) {
            fprintf(stderr, "ERROR: Invalid value for %s: %s\n", arg, val);
            return false;
        }
    }
    return config_validate(cfg);
}

static bool parse_mac(const char *mac_str, uint8_t mac[ETH_ALEN]) {
    unsigned int b[6] = {0};
    if (sscanf(mac_str, "%x:%x:%x:%x:%x:%x",
               &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        fprintf(stderr, "ERROR: Invalid MAC address format: %s\n", mac_str);
        return false;
    }
    for (int i = 0; i < 6; ++i) {
        if (b[i] > 0xFFu) {
            fprintf(stderr, "ERROR: Invalid MAC octet in: %s\n", mac_str);
            return false;
        }
        mac[i] = (uint8_t)b[i];
    }
    return true;
}

static void format_mac(const uint8_t mac[ETH_ALEN], char out[18]) {
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static bool resolve_interface_name(const Config *cfg, char out_name[IFNAMSIZ]) {
    if (cfg->interface_name[0] != '\0' && strcmp(cfg->interface_name, "auto") != 0) {
        snprintf(out_name, IFNAMSIZ, "%s", cfg->interface_name);
        return true;
    }
    if (cfg->interface_ip[0] == '\0' || strcmp(cfg->interface_ip, "0.0.0.0") == 0) {
        fprintf(stderr, "ERROR: Specify --iface (e.g. eth0) or valid --ip\n");
        return false;
    }

    struct ifaddrs *ifaddr = NULL;
    if (getifaddrs(&ifaddr) != 0) {
        fprintf(stderr, "ERROR: getifaddrs failed: %s\n", strerror(errno));
        return false;
    }

    bool found = false;
    for (struct ifaddrs *ifa = ifaddr; ifa != NULL; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
        char ip_buf[INET_ADDRSTRLEN] = {0};
        const struct sockaddr_in *sin = (const struct sockaddr_in *)ifa->ifa_addr;
        if (inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf))) {
            if (strcmp(cfg->interface_ip, ip_buf) == 0) {
                snprintf(out_name, IFNAMSIZ, "%s", ifa->ifa_name);
                found = true;
                break;
            }
        }
    }
    freeifaddrs(ifaddr);

    if (!found) {
        fprintf(stderr, "ERROR: No network interface found with IP: %s\n", cfg->interface_ip);
        return false;
    }
    return true;
}

static int open_raw_l2_socket(const char *ifname, uint16_t ethertype,
                              const uint8_t dst_mac[ETH_ALEN], int rcvbuf_bytes,
                              int *out_ifindex, uint8_t out_src_mac[ETH_ALEN],
                              const char *tag) {
    int sock = socket(AF_PACKET, SOCK_RAW, htons(ethertype));
    if (sock < 0) {
        fprintf(stderr, "ERROR: %s raw socket failed (need root/CAP_NET_RAW): %s\n",
                tag, strerror(errno));
        return -1;
    }

    if (rcvbuf_bytes > 0) {
        (void)setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf_bytes, sizeof(rcvbuf_bytes));
    }

    unsigned int idx = if_nametoindex(ifname);
    if (idx == 0) {
        fprintf(stderr, "ERROR: Interface not found: %s\n", ifname);
        close(sock);
        return -1;
    }
    *out_ifindex = (int)idx;

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", ifname);
    if (ioctl(sock, SIOCGIFHWADDR, &ifr) < 0) {
        fprintf(stderr, "ERROR: SIOCGIFHWADDR failed on %s: %s\n", ifname, strerror(errno));
        close(sock);
        return -1;
    }
    memcpy(out_src_mac, ifr.ifr_hwaddr.sa_data, ETH_ALEN);

    struct sockaddr_ll sll;
    memset(&sll, 0, sizeof(sll));
    sll.sll_family   = AF_PACKET;
    sll.sll_protocol = htons(ethertype);
    sll.sll_ifindex  = *out_ifindex;
    if (bind(sock, (struct sockaddr *)&sll, sizeof(sll)) < 0) {
        fprintf(stderr, "ERROR: %s raw bind failed on %s: %s\n", tag, ifname, strerror(errno));
        close(sock);
        return -1;
    }

    static const uint8_t bcast[ETH_ALEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    bool is_mcast = (dst_mac[0] & 0x01u) != 0;
    bool is_bcast = (memcmp(dst_mac, bcast, ETH_ALEN) == 0);
    if (is_mcast && !is_bcast) {
        struct packet_mreq mreq;
        memset(&mreq, 0, sizeof(mreq));
        mreq.mr_ifindex = *out_ifindex;
        mreq.mr_type    = PACKET_MR_MULTICAST;
        mreq.mr_alen    = ETH_ALEN;
        memcpy(mreq.mr_address, dst_mac, ETH_ALEN);
        if (setsockopt(sock, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
            fprintf(stderr, "ERROR: %s PACKET_ADD_MEMBERSHIP failed: %s\n", tag, strerror(errno));
            close(sock);
            return -1;
        }
    }

    return sock;
}

typedef struct {
    int                sock;
    int                ifindex;
    uint16_t           ethertype;
    uint8_t            src_mac[ETH_ALEN];
    uint8_t            dst_mac[ETH_ALEN];
    struct sockaddr_ll dst_addr;
    size_t             chunk_size;
} DataNet;

static bool data_net_init(DataNet *dn, const Config *cfg, const char *ifname,
                          const uint8_t dst_mac[ETH_ALEN]) {
    memset(dn, 0, sizeof(*dn));
    dn->sock       = -1;
    dn->ethertype  = cfg->data_ethertype;
    dn->chunk_size = cfg->chunk_payload_bytes;
    memcpy(dn->dst_mac, dst_mac, ETH_ALEN);

    dn->sock = open_raw_l2_socket(ifname, dn->ethertype, dn->dst_mac,
                                  4 * 1024 * 1024, &dn->ifindex, dn->src_mac, "data");
    if (dn->sock < 0) return false;

    dn->dst_addr.sll_family   = AF_PACKET;
    dn->dst_addr.sll_protocol = htons(dn->ethertype);
    dn->dst_addr.sll_ifindex  = dn->ifindex;
    dn->dst_addr.sll_halen    = ETH_ALEN;
    memcpy(dn->dst_addr.sll_addr, dn->dst_mac, ETH_ALEN);
    return true;
}

static void data_net_close(DataNet *dn) {
    if (dn->sock >= 0) {
        close(dn->sock);
        dn->sock = -1;
    }
}

static void data_net_send(const DataNet *dn, uint64_t seq, const uint8_t *data,
                          size_t data_len, int node_id) {
    const size_t chunk_max = dn->chunk_size;
    const uint16_t chunk_count = (uint16_t)((data_len + chunk_max - 1) / chunk_max);

    uint8_t frame[MAX_FRAME_SIZE];
    EthHeader eth;
    memcpy(eth.dest, dn->dst_mac, ETH_ALEN);
    memcpy(eth.src, dn->src_mac, ETH_ALEN);
    eth.ethertype = htons(dn->ethertype);
    memcpy(frame, &eth, sizeof(eth));

    for (uint16_t i = 0; i < chunk_count; ++i) {
        const size_t offset = (size_t)i * chunk_max;
        size_t length = data_len - offset;
        if (length > chunk_max) length = chunk_max;

        DataHeader hdr;
        hdr.magic    = htonl(SOD_DATA_MAGIC);
        hdr.ver      = htons(2);
        hdr.reserved = 0;
        hdr.node     = htonl((uint32_t)node_id);
        hdr.seq      = htonll_u64(seq);
        hdr.total    = htonl((uint32_t)data_len);
        hdr.idx      = htons(i);
        hdr.count    = htons(chunk_count);
        hdr.len      = htons((uint16_t)length);

        memcpy(frame + sizeof(EthHeader), &hdr, sizeof(hdr));
        memcpy(frame + sizeof(EthHeader) + sizeof(DataHeader), data + offset, length);

        const size_t frame_len = sizeof(EthHeader) + sizeof(DataHeader) + length;
        (void)sendto(dn->sock, frame, frame_len, 0,
                     (const struct sockaddr *)&dn->dst_addr, sizeof(dn->dst_addr));
    }
}

static bool data_net_recv_chunk(const DataNet *dn, int timeout_us,
                                int *node, uint64_t *seq, uint32_t *total,
                                uint16_t *idx, uint16_t *count,
                                uint8_t *chunk_buf, size_t chunk_cap, size_t *chunk_len) {
    struct pollfd pfd;
    pfd.fd      = dn->sock;
    pfd.events  = POLLIN;
    pfd.revents = 0;

    struct timespec ts;
    ts.tv_sec  = timeout_us / 1000000;
    ts.tv_nsec = (long)(timeout_us % 1000000) * 1000L;

    int res = ppoll(&pfd, 1, &ts, NULL);
    if (res <= 0) return false;

    uint8_t buffer[MAX_FRAME_SIZE];
    struct sockaddr_ll sender;
    socklen_t sender_len = sizeof(sender);
    ssize_t received = recvfrom(dn->sock, buffer, sizeof(buffer), 0,
                                (struct sockaddr *)&sender, &sender_len);
    if (received < (ssize_t)(sizeof(EthHeader) + sizeof(DataHeader))) return false;
    if (sender.sll_pkttype == PACKET_OUTGOING) return false;

    EthHeader eth;
    memcpy(&eth, buffer, sizeof(eth));
    if (ntohs(eth.ethertype) != dn->ethertype) return false;
    if (memcmp(eth.src, dn->src_mac, ETH_ALEN) == 0) return false;

    DataHeader hdr;
    memcpy(&hdr, buffer + sizeof(EthHeader), sizeof(hdr));
    if (ntohl(hdr.magic) != SOD_DATA_MAGIC || ntohs(hdr.ver) != 2) return false;

    const uint16_t length = ntohs(hdr.len);
    const size_t payload_offset = sizeof(EthHeader) + sizeof(DataHeader);
    if (payload_offset + length > (size_t)received || length > chunk_cap) return false;

    *node      = (int)ntohl(hdr.node);
    *seq       = ntohll_u64(hdr.seq);
    *total     = ntohl(hdr.total);
    *idx       = ntohs(hdr.idx);
    *count     = ntohs(hdr.count);
    *chunk_len = length;
    memcpy(chunk_buf, buffer + payload_offset, length);
    return true;
}

typedef struct {
    bool active;
    char mac[18];
} PeerEntry;

typedef struct {
    int             sock;
    int             ifindex;
    uint16_t        ethertype;
    uint8_t         src_mac[ETH_ALEN];
    uint8_t         dst_mac[ETH_ALEN];
    int             node_id;
    int             heartbeat_ms;
    int             timeout_ms;

    atomic_bool     stop;
    atomic_uint     version;
    pthread_t       thread;
    bool            started;
    pthread_mutex_t mu;
    PeerEntry       peers[MAX_NODES];
} Discovery;

static void *discovery_thread_fn(void *arg) {
    Discovery *d = (Discovery *)arg;
    int64_t last_seen_ns[MAX_NODES];
    bool    seen_active[MAX_NODES];
    memset(last_seen_ns, 0, sizeof(last_seen_ns));
    memset(seen_active, 0, sizeof(seen_active));

    struct sockaddr_ll dst;
    memset(&dst, 0, sizeof(dst));
    dst.sll_family   = AF_PACKET;
    dst.sll_protocol = htons(d->ethertype);
    dst.sll_ifindex  = d->ifindex;
    dst.sll_halen    = ETH_ALEN;
    memcpy(dst.sll_addr, d->dst_mac, ETH_ALEN);

    uint8_t tx_frame[sizeof(EthHeader) + sizeof(BeaconHeader)];
    memset(tx_frame, 0, sizeof(tx_frame));
    EthHeader tx_eth;
    memcpy(tx_eth.dest, d->dst_mac, ETH_ALEN);
    memcpy(tx_eth.src, d->src_mac, ETH_ALEN);
    tx_eth.ethertype = htons(d->ethertype);
    memcpy(tx_frame, &tx_eth, sizeof(tx_eth));

    uint8_t rx_buf[256];
    const int64_t hb_ns      = (int64_t)d->heartbeat_ms * 1000000LL;
    const int64_t timeout_ns = (int64_t)d->timeout_ms * 1000000LL;

    while (!atomic_load_explicit(&d->stop, memory_order_relaxed)) {
        BeaconHeader beacon;
        beacon.magic   = htonl(SOD_BEACON_MAGIC);
        beacon.version = htons(1);
        beacon.pad     = 0;
        beacon.id      = htonl((uint32_t)d->node_id);
        memcpy(tx_frame + sizeof(EthHeader), &beacon, sizeof(beacon));
        (void)sendto(d->sock, tx_frame, sizeof(tx_frame), 0,
                     (const struct sockaddr *)&dst, sizeof(dst));

        const int64_t deadline = now_ns() + hb_ns;
        while (!atomic_load_explicit(&d->stop, memory_order_relaxed)) {
            const int64_t cur = now_ns();
            if (cur >= deadline) break;

            int rem_ms = (int)((deadline - cur) / 1000000LL);
            if (rem_ms < 1) rem_ms = 1;
            if (rem_ms > 50) rem_ms = 50;

            struct pollfd pfd = { d->sock, POLLIN, 0 };
            if (poll(&pfd, 1, rem_ms) <= 0) continue;

            struct sockaddr_ll sender;
            socklen_t sender_len = sizeof(sender);
            ssize_t rec = recvfrom(d->sock, rx_buf, sizeof(rx_buf), 0,
                                   (struct sockaddr *)&sender, &sender_len);
            if (rec < (ssize_t)(sizeof(EthHeader) + sizeof(BeaconHeader))) continue;
            if (sender.sll_pkttype == PACKET_OUTGOING) continue;

            EthHeader rx_eth;
            memcpy(&rx_eth, rx_buf, sizeof(rx_eth));
            if (ntohs(rx_eth.ethertype) != d->ethertype) continue;
            if (memcmp(rx_eth.src, d->src_mac, ETH_ALEN) == 0) continue;

            BeaconHeader inc;
            memcpy(&inc, rx_buf + sizeof(EthHeader), sizeof(inc));
            if (ntohl(inc.magic) != SOD_BEACON_MAGIC || ntohs(inc.version) != 1) continue;

            int peer_id = (int)ntohl(inc.id);
            if (peer_id <= 0 || peer_id >= MAX_NODES || peer_id == d->node_id) continue;

            char mac_str[18];
            format_mac(rx_eth.src, mac_str);
            last_seen_ns[peer_id] = now_ns();
            bool newly_added = !seen_active[peer_id];
            seen_active[peer_id] = true;

            pthread_mutex_lock(&d->mu);
            bool mac_changed = (!d->peers[peer_id].active ||
                                strcmp(d->peers[peer_id].mac, mac_str) != 0);
            d->peers[peer_id].active = true;
            memcpy(d->peers[peer_id].mac, mac_str, sizeof(mac_str));
            pthread_mutex_unlock(&d->mu);

            if (newly_added || mac_changed) {
                atomic_fetch_add_explicit(&d->version, 1u, memory_order_release);
            }
        }

        const int64_t cur = now_ns();
        for (int pid = 1; pid < MAX_NODES; ++pid) {
            if (seen_active[pid] && (cur - last_seen_ns[pid] > timeout_ns)) {
                seen_active[pid] = false;
                pthread_mutex_lock(&d->mu);
                d->peers[pid].active = false;
                d->peers[pid].mac[0] = '\0';
                pthread_mutex_unlock(&d->mu);
                atomic_fetch_add_explicit(&d->version, 1u, memory_order_release);
            }
        }
    }
    return NULL;
}

static bool discovery_init(Discovery *d, const Config *cfg, const char *ifname,
                           const uint8_t dst_mac[ETH_ALEN]) {
    memset(d, 0, sizeof(*d));
    d->sock         = -1;
    d->ethertype    = cfg->discovery_ethertype;
    d->node_id      = cfg->node_id;
    d->heartbeat_ms = cfg->heartbeat_interval_ms;
    d->timeout_ms   = cfg->peer_timeout_ms;
    memcpy(d->dst_mac, dst_mac, ETH_ALEN);
    atomic_init(&d->stop, false);
    atomic_init(&d->version, 0u);
    pthread_mutex_init(&d->mu, NULL);

    d->sock = open_raw_l2_socket(ifname, d->ethertype, d->dst_mac, 0,
                                 &d->ifindex, d->src_mac, "discovery");
    if (d->sock < 0) {
        pthread_mutex_destroy(&d->mu);
        return false;
    }

    if (pthread_create(&d->thread, NULL, discovery_thread_fn, d) != 0) {
        fprintf(stderr, "ERROR: Failed to start discovery thread: %s\n", strerror(errno));
        close(d->sock);
        d->sock = -1;
        pthread_mutex_destroy(&d->mu);
        return false;
    }
    d->started = true;
    return true;
}

static void discovery_stop(Discovery *d) {
    if (d->started) {
        atomic_store_explicit(&d->stop, true, memory_order_relaxed);
        pthread_join(d->thread, NULL);
        d->started = false;
    }
    if (d->sock >= 0) {
        close(d->sock);
        d->sock = -1;
    }
    pthread_mutex_destroy(&d->mu);
}

static int discovery_snapshot(Discovery *d, PeerEntry out[MAX_NODES]) {
    int count = 0;
    pthread_mutex_lock(&d->mu);
    memcpy(out, d->peers, sizeof(PeerEntry) * MAX_NODES);
    for (int i = 1; i < MAX_NODES; ++i) {
        if (out[i].active) ++count;
    }
    pthread_mutex_unlock(&d->mu);
    return count;
}

static void apply_realtime_settings(const Config *cfg) {
    if (cfg->cpu_affinity >= 0) {
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(cfg->cpu_affinity, &set);
        int rc = pthread_setaffinity_np(pthread_self(), sizeof(set), &set);
        if (rc != 0) {
            fprintf(stderr, "WARN: CPU affinity (%d) failed: %s\n",
                    cfg->cpu_affinity, strerror(rc));
        }
    }
    if (cfg->lock_memory) {
        if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0) {
            fprintf(stderr, "WARN: mlockall failed: %s\n", strerror(errno));
        }
    }
    if (cfg->realtime_priority > 0) {
        struct sched_param p;
        memset(&p, 0, sizeof(p));
        p.sched_priority = cfg->realtime_priority;
        int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &p);
        if (rc != 0) {
            fprintf(stderr, "WARN: SCHED_FIFO (%d) failed: %s\n",
                    cfg->realtime_priority, strerror(rc));
        }
    }
}

static void print_histogram(const double *values, size_t count, int width,
                            const PeerEntry peers[MAX_NODES], uint64_t lost_packets,
                            uint64_t timeout_cycles) {
    static const double edges[15] = {
        50, 100, 110, 120, 130, 140, 150, 160, 170, 180, 190, 200, 250, 300, 400
    };
    static const char *labels[16] = {
        "0-50", "50-100", "100-110", "110-120", "120-130", "130-140",
        "140-150", "150-160", "160-170", "170-180", "180-190", "190-200",
        "200-250", "250-300", "300-400", ">400"
    };
    size_t bins[16] = {0};
    double sum = 0.0;
    size_t over200 = 0;

    for (size_t i = 0; i < count; ++i) {
        double v = values[i];
        sum += v;
        if (v > 200.0) ++over200;
        int b = 0;
        while (b < 15 && v >= edges[b]) ++b;
        ++bins[b];
    }

    size_t maximum = 1;
    for (int i = 0; i < 16; ++i) {
        if (bins[i] > maximum) maximum = bins[i];
    }

    double average = (count > 0) ? (sum / (double)count) : 0.0;
    printf("Average ALL: %.1f us | samples: %zu | >200 us: %zu | lost_packets: %llu | >=1000us: %llu | threshold: 200 us\n",
           average, count, over200, (unsigned long long)lost_packets, (unsigned long long)timeout_cycles);

    int peer_cnt = 0;
    for (int i = 1; i < MAX_NODES; ++i) {
        if (peers[i].active) ++peer_cnt;
    }
    printf("Connected devices: %s\n", (peer_cnt == 0) ? "(none)" : "");
    for (int i = 1; i < MAX_NODES; ++i) {
        if (peers[i].active) {
            printf("  Node %d @ %s\n", i, peers[i].mac);
        }
    }

    printf("\nDynamic histogram | last %zu cycles\n", count);
    for (int i = 0; i < 16; ++i) {
        int bar_len = (int)(((double)bins[i] / (double)maximum) * (double)width);
        if (bar_len < 0) bar_len = 0;
        printf("%8s us | ", labels[i]);
        for (int k = 0; k < bar_len; ++k) putchar('#');
        printf(" (%zu)\n", bins[i]);
    }
    fflush(stdout);
}

typedef struct {
    char entries[MAX_CONN_LOG][96];
    size_t count;
} ConnLog;

static void conn_log_add(ConnLog *log, const char *fmt, int node_id, uint64_t seq) {
    if (log->count < MAX_CONN_LOG) {
        snprintf(log->entries[log->count], sizeof(log->entries[0]), fmt, node_id,
                 (unsigned long long)seq);
        log->count++;
    }
}

typedef struct {
    uint8_t *payload;
    uint8_t *seen;
    uint64_t sequence;
    uint16_t chunk_count;
    bool     active;
    bool     complete;
    size_t   received_count;
} NodeState;

int main(int argc, char **argv) {
    Config cfg;
    config_set_defaults(&cfg);
    if (!parse_args(&cfg, argc, argv)) {
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    char ifname[IFNAMSIZ] = {0};
    if (!resolve_interface_name(&cfg, ifname)) return 1;

    uint8_t dst_mac[ETH_ALEN] = {0};
    if (!parse_mac(cfg.dest_mac, dst_mac)) return 1;

    printf("SOD raw-ethernet node=%d iface=%s dest=%s ethertype=0x%04x payload=%zu bytes chunk=%zu\n",
           cfg.node_id, ifname, cfg.dest_mac, cfg.data_ethertype,
           cfg.payload_size_bytes, cfg.chunk_payload_bytes);
    fflush(stdout);

    DataNet net;
    if (!data_net_init(&net, &cfg, ifname, dst_mac)) {
        return 1;
    }

    Discovery discovery;
    if (!discovery_init(&discovery, &cfg, ifname, dst_mac)) {
        data_net_close(&net);
        return 1;
    }

    apply_realtime_settings(&cfg);

    uint8_t *payload = (uint8_t *)malloc(cfg.payload_size_bytes);
    const size_t chunks = (cfg.payload_size_bytes + cfg.chunk_payload_bytes - 1) /
                          cfg.chunk_payload_bytes;
    uint8_t *node_payload_pool = (uint8_t *)calloc(MAX_NODES, cfg.payload_size_bytes);
    uint8_t *node_seen_pool    = (uint8_t *)calloc(MAX_NODES, chunks);
    uint8_t *chunk_buf         = (uint8_t *)malloc(cfg.chunk_payload_bytes);
    const size_t hist_cap      = (cfg.max_cycles > 0) ? (size_t)cfg.max_cycles : RING_CAP;
    double  *history           = (double *)calloc(hist_cap, sizeof(double));
    ConnLog *conn_log          = (ConnLog *)calloc(1, sizeof(ConnLog));

    if (!payload || !node_payload_pool || !node_seen_pool ||
        !chunk_buf || !history || !conn_log) {
        fprintf(stderr, "ERROR: Out of memory during initialization\n");
        free(payload);
        free(node_payload_pool);
        free(node_seen_pool);
        free(chunk_buf);
        free(history);
        free(conn_log);
        discovery_stop(&discovery);
        data_net_close(&net);
        return 1;
    }

    FILE *csv_file = NULL;
    if (cfg.csv_path[0] != '\0') {
        csv_file = fopen(cfg.csv_path, "w");
        if (!csv_file) {
            fprintf(stderr, "WARN: Cannot open CSV file '%s': %s\n",
                    cfg.csv_path, strerror(errno));
        } else {
            fprintf(csv_file, "cycle,latency_us,lost_packets\n");
        }
    }

    uint32_t rng = (uint32_t)cfg.node_id * 2654435761u + 1u;
    for (size_t i = 0; i < cfg.payload_size_bytes; ++i) {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        payload[i] = (uint8_t)(rng & 0xFFu);
    }

    NodeState nodes[MAX_NODES];
    memset(nodes, 0, sizeof(nodes));
    for (int i = 0; i < MAX_NODES; ++i) {
        nodes[i].payload = node_payload_pool + (size_t)i * cfg.payload_size_bytes;
        nodes[i].seen    = node_seen_pool + (size_t)i * chunks;
    }

    const int remote_expected = cfg.expected_nodes - 1;
    PeerEntry tracked_peers[MAX_NODES];
    PeerEntry current_peers[MAX_NODES];
    memset(tracked_peers, 0, sizeof(tracked_peers));
    memset(current_peers, 0, sizeof(current_peers));

    if (cfg.wait_for_nodes && remote_expected > 0) {
        printf("WAIT: waiting for %d other device(s)...", remote_expected);
        fflush(stdout);
        while (!g_stop && discovery_snapshot(&discovery, tracked_peers) < remote_expected) {
            struct timespec slp = { 0, 100000000L };
            nanosleep(&slp, NULL);
        }
        if (!g_stop) {
            printf("\nAll expected devices detected. Exchange starting.\n");
            for (int i = 1; i < MAX_NODES; ++i) {
                if (tracked_peers[i].active) {
                    printf("  Node %d @ %s\n", i, tracked_peers[i].mac);
                }
            }
            fflush(stdout);
        }
    } else {
        discovery_snapshot(&discovery, tracked_peers);
    }

    unsigned int last_peers_ver = atomic_load_explicit(&discovery.version, memory_order_acquire);
    for (int i = 1; i < MAX_NODES; ++i) {
        if (tracked_peers[i].active) {
            conn_log_add(conn_log, "Node %d connected at cycle %llu", i, 0);
        }
    }

    uint64_t sequence = 0;
    uint64_t lost_packets = 0;
    uint64_t lost_timeout_cycles = 0;
    size_t hist_count = 0;
    size_t hist_pos   = 0;
    int64_t dashboard_ns = now_ns();
    const int64_t recv_timeout_ns   = (int64_t)cfg.receive_timeout_us * 1000LL;
    const int64_t cycle_period_ns   = (int64_t)cfg.cycle_period_us * 1000LL;
    const int64_t graph_refresh_ns  = (int64_t)cfg.graph_refresh_ms * 1000000LL;

    while (!g_stop) {
        if (cfg.max_cycles > 0 && sequence >= (uint64_t)cfg.max_cycles) break;
        ++sequence;

        const int64_t start_ns = now_ns();
        data_net_send(&net, sequence, payload, cfg.payload_size_bytes, cfg.node_id);

        const int64_t deadline_ns = start_ns + recv_timeout_ns;
        int complete_count = 0;

        while (!g_stop) {
            const int64_t cur = now_ns();
            if (cur >= deadline_ns) break;

            int remaining_us = (int)((deadline_ns - cur) / 1000LL);
            if (remaining_us < 0) remaining_us = 0;

            int node = 0;
            uint64_t seq = 0;
            uint32_t total = 0;
            uint16_t idx = 0, count = 0;
            size_t chunk_len = 0;

            if (!data_net_recv_chunk(&net, remaining_us, &node, &seq, &total,
                                     &idx, &count, chunk_buf, cfg.chunk_payload_bytes, &chunk_len)) {
                continue;
            }
            if (node <= 0 || node >= MAX_NODES || node == cfg.node_id ||
                seq != sequence || total != cfg.payload_size_bytes ||
                count == 0 || idx >= count || count != chunks) {
                continue;
            }

            NodeState *st = &nodes[node];
            if (st->sequence != sequence) {
                st->sequence       = sequence;
                st->active         = true;
                st->complete       = false;
                st->chunk_count    = count;
                st->received_count = 0;
                memset(st->seen, 0, chunks);
            }
            if (!st->active || st->chunk_count != count || st->complete) continue;

            const size_t offset = (size_t)idx * cfg.chunk_payload_bytes;
            if (offset + chunk_len > cfg.payload_size_bytes) continue;

            memcpy(st->payload + offset, chunk_buf, chunk_len);
            if (!st->seen[idx]) {
                st->seen[idx] = 1;
                st->received_count++;
            }
            if (!st->complete && st->received_count == count) {
                st->complete = true;
                complete_count++;
            }
        }

        const int64_t rx_end_ns = now_ns();
        const int64_t elapsed_ns = rx_end_ns - start_ns;
        double total_time_us = (double)elapsed_ns / 1000.0;

        if (remote_expected > 0 && complete_count < remote_expected) {
            lost_packets += (uint64_t)(remote_expected - complete_count);
        }
        if (elapsed_ns >= PACKET_LOSS_TIMEOUT_NS) {
            lost_timeout_cycles++;
        }

        double csv_latency_us = (total_time_us >= 1000.0) ? 1000.0 : total_time_us;
        if (csv_file) {
            fprintf(csv_file, "%llu,%.3f,%llu\n",
                    (unsigned long long)sequence,
                    csv_latency_us,
                    (unsigned long long)lost_packets);
        }

        if (cfg.max_cycles > 0) {
            if (hist_count < hist_cap) {
                history[hist_count++] = total_time_us;
            }
        } else {
            history[hist_pos] = total_time_us;
            hist_pos = (hist_pos + 1) % RING_CAP;
            if (hist_count < RING_CAP) hist_count++;
        }

        unsigned int cur_ver = atomic_load_explicit(&discovery.version, memory_order_acquire);
        if (cur_ver != last_peers_ver) {
            last_peers_ver = cur_ver;
            discovery_snapshot(&discovery, current_peers);
            for (int i = 1; i < MAX_NODES; ++i) {
                if (tracked_peers[i].active && !current_peers[i].active) {
                    conn_log_add(conn_log, "Node %d disconnected after %llu cycles", i, sequence);
                } else if (!tracked_peers[i].active && current_peers[i].active) {
                    conn_log_add(conn_log, "Node %d connected after %llu cycles", i, sequence);
                }
            }
            memcpy(tracked_peers, current_peers, sizeof(tracked_peers));
        }

        if (cfg.terminal_graph) {
            const int64_t cur = now_ns();
            if (cur - dashboard_ns >= graph_refresh_ns) {
                dashboard_ns = cur;
                printf("\033[2J\033[H");
                print_histogram(history, hist_count, cfg.graph_width, tracked_peers, lost_packets, lost_timeout_cycles);
            }
        }

        if (cycle_period_ns > 0) {
            const int64_t next_ns = start_ns + cycle_period_ns;
            if (now_ns() < next_ns) {
                struct timespec next_ts = ns_to_timespec(next_ns);
                while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next_ts, NULL) == EINTR) {
                    if (g_stop) break;
                }
            }
        }
    }

    if (sequence > 0) {
        discovery_snapshot(&discovery, current_peers);
        printf("\nRun finished: %llu cycles. Final histogram (%s):\n",
               (unsigned long long)sequence,
               (cfg.max_cycles > 0) ? "all measured cycles" : "last window");
        print_histogram(history, hist_count, cfg.graph_width, current_peers, lost_packets, lost_timeout_cycles);
        printf("\nConnection log:\n");
        if (conn_log->count == 0) {
            printf("  (no connection changes detected)\n");
        } else {
            for (size_t i = 0; i < conn_log->count; ++i) {
                printf("  %s\n", conn_log->entries[i]);
            }
        }
        fflush(stdout);
    }

    if (csv_file) {
        fclose(csv_file);
    }
    discovery_stop(&discovery);
    data_net_close(&net);
    free(payload);
    free(node_payload_pool);
    free(node_seen_pool);
    free(chunk_buf);
    free(history);
    free(conn_log);
    return 0;
}
