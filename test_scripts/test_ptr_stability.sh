#!/usr/bin/env bash
#
# DNS Resolver - Recursive PTR stability test
#
# Runs:
#   - Direct upstream baseline queries
#   - Cold recursive queries (fresh server/cache each time)
#   - Warm recursive queries (same server/cache instance)
#
# Usage:
#   ./scripts/test_ptr_stability.sh
#
# Optional environment variables:
#   DNS_SERVER_BIN, DNS_ROOT_HINTS, DNS_UPSTREAM, DNS_UPSTREAM_PORT
#   DNS_TEST_HOST, DNS_TEST_PORT, DNS_TEST_TIMEOUT
#   DNS_PTR_NAME, DNS_COLD_RUNS, DNS_WARM_RUNS

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

DNS_SERVER_BIN="${DNS_SERVER_BIN:-${PROJECT_DIR}/build/bin/dns_server}"
DNS_ROOT_HINTS="${DNS_ROOT_HINTS:-${PROJECT_DIR}/config/named.root}"
DNS_UPSTREAM="${DNS_UPSTREAM:-8.8.8.8}"
DNS_UPSTREAM_PORT="${DNS_UPSTREAM_PORT:-53}"
DNS_TEST_HOST="${DNS_TEST_HOST:-127.0.0.1}"
DNS_TEST_PORT="${DNS_TEST_PORT:-5356}"
DNS_TEST_TIMEOUT="${DNS_TEST_TIMEOUT:-8}"
DNS_PTR_NAME="${DNS_PTR_NAME:-8.8.8.8.in-addr.arpa}"
DNS_COLD_RUNS="${DNS_COLD_RUNS:-5}"
DNS_WARM_RUNS="${DNS_WARM_RUNS:-10}"

TEMP_DIR="$(mktemp -d)"
SERVER_PID=""
TOTAL=0; PASSED=0; FAILED=0

if [[ -t 1 ]]; then GREEN=$'\033[0;32m'; RED=$'\033[0;31m'; BLUE=$'\033[0;34m'; RESET=$'\033[0m'
else GREEN=""; RED=""; BLUE=""; RESET=""; fi

header() { printf '\n%s============================================================%s\n%s %s%s\n' "$BLUE" "$RESET" "$BLUE" "$1" "$RESET"; }
stop_server() {
    if [[ -n "$SERVER_PID" ]] && kill -0 "$SERVER_PID" 2>/dev/null; then
        kill -TERM "$SERVER_PID" 2>/dev/null || true
        for _ in {1..30}; do kill -0 "$SERVER_PID" 2>/dev/null || break; sleep 0.1; done
        kill -0 "$SERVER_PID" 2>/dev/null && kill -KILL "$SERVER_PID" 2>/dev/null || true
        wait "$SERVER_PID" 2>/dev/null || true
    fi
    SERVER_PID=""
}
cleanup() { stop_server; rm -rf "$TEMP_DIR"; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

if [[ ! -x "$DNS_SERVER_BIN" ]]; then echo "ERROR: binary missing: $DNS_SERVER_BIN (run make first)"; exit 1; fi
if [[ ! -f "$DNS_ROOT_HINTS" ]]; then echo "ERROR: root hints missing: $DNS_ROOT_HINTS"; exit 1; fi
if ! command -v dig >/dev/null 2>&1; then echo "ERROR: dig is required"; exit 1; fi

record() {
    local label="$1" output="$2" start="$3" end="$4"
    local elapsed status
    elapsed="$(awk -v s="$start" -v e="$end" 'BEGIN { printf "%.3f s", (e-s)/1000000000 }')"
    if grep -q 'status: NOERROR' <<<"$output" &&
       awk '!/^;/ && NF { found=1 } END { exit !found }' <<<"$output"; then
        status=PASS; TOTAL=$((TOTAL+1)); PASSED=$((PASSED+1))
    else
        status=FAIL; TOTAL=$((TOTAL+1)); FAILED=$((FAILED+1))
    fi
    printf '[%s] %-28s %s\n' "$status" "$label" "$elapsed"
    if [[ "$status" == FAIL ]]; then sed 's/^/  /' <<<"$output"; fi
}

query() {
    local label="$1" host="$2" port="$3" output_file="$4"
    local start end output
    start="$(date +%s%N)"
    output="$(dig @"$host" -p "$port" "$DNS_PTR_NAME" PTR \
        +time="$DNS_TEST_TIMEOUT" +tries=1 +noall +comments +answer +stats 2>&1)"
    end="$(date +%s%N)"
    printf '%s\n' "$output" >"$output_file"
    record "$label" "$output" "$start" "$end"
}

start_server() {
    local log="$1"
    stop_server
    "$DNS_SERVER_BIN" --mode recursive --listen-address "$DNS_TEST_HOST" \
        --listen-port "$DNS_TEST_PORT" --root-hints "$DNS_ROOT_HINTS" >"$log" 2>&1 &
    SERVER_PID=$!
    for _ in {1..30}; do
        if ! kill -0 "$SERVER_PID" 2>/dev/null; then
            echo "Server failed to start:"
            cat "$log"
            SERVER_PID=""
            return 1
        fi
        if dig @"$DNS_TEST_HOST" -p "$DNS_TEST_PORT" example.com A +time=1 +tries=1 +noall +comments >/dev/null 2>&1; then return 0; fi
        sleep 0.1
    done
    echo "Server did not respond:"
    cat "$log"
    stop_server
    return 1
}

header "PTR STABILITY TEST"
printf 'PTR: %s PTR | upstream: %s:%s | timeout: %ss\n' \
    "$DNS_PTR_NAME" "$DNS_UPSTREAM" "$DNS_UPSTREAM_PORT"

header "1. DIRECT UPSTREAM BASELINE"
for i in 1 2 3; do
    query "Direct upstream attempt $i" "$DNS_UPSTREAM" "$DNS_UPSTREAM_PORT" "$TEMP_DIR/upstream_$i.txt"
done

header "2. COLD RECURSIVE QUERIES"
for ((i=1; i<=DNS_COLD_RUNS; i++)); do
    echo "--- Cold attempt $i/$DNS_COLD_RUNS ---"
    log="$TEMP_DIR/cold_server_$i.log"
    if start_server "$log"; then
        query "Cold recursive $i" "$DNS_TEST_HOST" "$DNS_TEST_PORT" "$TEMP_DIR/cold_$i.txt"
        stop_server
    else
        TOTAL=$((TOTAL+1)); FAILED=$((FAILED+1))
    fi
done

header "3. WARM RECURSIVE QUERIES"
warm_log="$TEMP_DIR/warm_server.log"
if start_server "$warm_log"; then
    for ((i=1; i<=DNS_WARM_RUNS; i++)); do
        query "Warm recursive $i" "$DNS_TEST_HOST" "$DNS_TEST_PORT" "$TEMP_DIR/warm_$i.txt"
    done
    stop_server
else
    TOTAL=$((TOTAL+1)); FAILED=$((FAILED+1))
fi

header "SUMMARY"
printf 'Total: %d | Passed: %d | Failed: %d\n' "$TOTAL" "$PASSED" "$FAILED"
if (( FAILED > 0 )); then
    echo "Relevant server logs:"
    for log in "$TEMP_DIR"/cold_server_*.log "$TEMP_DIR/warm_server.log"; do
        [[ -f "$log" ]] && { echo "--- $log"; cat "$log"; }
    done
fi
(( FAILED == 0 ))
