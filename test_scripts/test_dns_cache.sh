#!/usr/bin/env bash
#
# DNS Resolver - Cache behavior/performance comparison
#
# Compares repeated PTR lookups with cache enabled and disabled.
# The first query is the cold baseline; subsequent queries should be
# substantially faster when a valid cache entry is available.
#
# This script reports timings but does not fail based on a timing threshold:
# CI/container/network load can make wall-clock measurements noisy.
#
# Usage:
#   ./scripts/test_dns_cache.sh
#
# Optional environment variables:
#   DNS_SERVER_BIN, DNS_ROOT_HINTS, DNS_TEST_HOST, DNS_TEST_TIMEOUT
#   DNS_CACHE_PORT, DNS_NO_CACHE_PORT, DNS_CACHE_REPEATS, DNS_PTR_NAME

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

DNS_SERVER_BIN="${DNS_SERVER_BIN:-${PROJECT_DIR}/build/bin/dns_server}"
DNS_ROOT_HINTS="${DNS_ROOT_HINTS:-${PROJECT_DIR}/config/named.root}"
DNS_TEST_HOST="${DNS_TEST_HOST:-127.0.0.1}"
DNS_TEST_TIMEOUT="${DNS_TEST_TIMEOUT:-8}"
DNS_CACHE_PORT="${DNS_CACHE_PORT:-5358}"
DNS_NO_CACHE_PORT="${DNS_NO_CACHE_PORT:-5359}"
DNS_CACHE_REPEATS="${DNS_CACHE_REPEATS:-5}"
DNS_PTR_NAME="${DNS_PTR_NAME:-8.8.8.8.in-addr.arpa}"
DNS_PTR_TYPE="${DNS_PTR_TYPE:-PTR}"

TEMP_DIR="$(mktemp -d)"
SERVER_PID=""
TOTAL=0; PASSED=0; FAILED=0
QUERY_STATUS=""
QUERY_ELAPSED=""
CACHE_TIMES=()
NO_CACHE_TIMES=()

if [[ -t 1 ]]; then GREEN=$'\033[0;32m'; RED=$'\033[0;31m'; YELLOW=$'\033[1;33m'; BLUE=$'\033[0;34m'; RESET=$'\033[0m'
else GREEN=""; RED=""; YELLOW=""; BLUE=""; RESET=""; fi

header() { printf '\n%s============================================================%s\n%s %s%s\n' "$BLUE" "$RESET" "$BLUE" "$1" "$RESET"; }
pass() { TOTAL=$((TOTAL+1)); PASSED=$((PASSED+1)); printf '%s[PASS]%s %s\n' "$GREEN" "$RESET" "$1"; }
fail() { TOTAL=$((TOTAL+1)); FAILED=$((FAILED+1)); printf '%s[FAIL]%s %s\n' "$RED" "$RESET" "$1"; }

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

start_server() {
    local port="$1" cache_mode="$2" log="$TEMP_DIR/server_${port}.log"
    local -a args=(--mode recursive --listen-address "$DNS_TEST_HOST" --listen-port "$port" --root-hints "$DNS_ROOT_HINTS")
    stop_server
    [[ "$cache_mode" == off ]] && args+=(--no-cache)
    "$DNS_SERVER_BIN" "${args[@]}" >"$log" 2>&1 &
    SERVER_PID=$!
    for _ in {1..30}; do
        if ! kill -0 "$SERVER_PID" 2>/dev/null; then
            echo "Server startup failed:"
            cat "$log"
            SERVER_PID=""
            return 1
        fi
        if dig @"$DNS_TEST_HOST" -p "$port" example.com A +time=1 +tries=1 +noall +comments >/dev/null 2>&1; then return 0; fi
        sleep 0.1
    done
    echo "Server did not respond:"
    cat "$log"
    stop_server
    return 1
}

run_query() {
    local label="$1" port="$2" output_file="$3"
    local start end elapsed output
    start="$(date +%s%N)"
    output="$(dig @"$DNS_TEST_HOST" -p "$port" "$DNS_PTR_NAME" "$DNS_PTR_TYPE" \
        +time="$DNS_TEST_TIMEOUT" +tries=1 +noall +comments +answer +stats 2>&1)"
    end="$(date +%s%N)"
    QUERY_ELAPSED="$(awk -v s="$start" -v e="$end" 'BEGIN { printf "%.3f", (e-s)/1000000000 }')"
    printf '%s\n' "$output" >"$output_file"

    if grep -q 'status: NOERROR' <<<"$output" &&
       awk '!/^;/ && NF { found=1 } END { exit !found }' <<<"$output"; then
        QUERY_STATUS=PASS
        pass "$label ($QUERY_ELAPSED s)"
    else
        QUERY_STATUS=FAIL
        fail "$label ($QUERY_ELAPSED s)"
        sed 's/^/  /' "$output_file"
    fi
}

run_configuration() {
    local label="$1" port="$2" cache_mode="$3"
    local i elapsed
    header "$label (cache=$cache_mode)"
    if ! start_server "$port" "$cache_mode"; then
        fail "$label server startup"
        return 1
    fi

    for ((i=1; i<=DNS_CACHE_REPEATS+1; i++)); do
        if (( i == 1 )); then
            run_query "$label first PTR query" "$port" "$TEMP_DIR/${label}_${i}.txt"
        else
            run_query "$label repeat $((i-1))" "$port" "$TEMP_DIR/${label}_${i}.txt"
        fi
        if [[ "$cache_mode" == on ]]; then CACHE_TIMES+=("$QUERY_ELAPSED"); else NO_CACHE_TIMES+=("$QUERY_ELAPSED"); fi
    done
    stop_server
}

average() {
    local sum=0 value
    for value in "$@"; do sum="$(awk -v a="$sum" -v b="$value" 'BEGIN { printf "%.6f", a+b }')"; done
    awk -v s="$sum" -v n="$#" 'BEGIN { if (n) printf "%.3f", s/n; else print "N/A" }'
}

header "DNS CACHE COMPARISON"
printf 'Query: %s %s\nRepeats after first: %s\n' "$DNS_PTR_NAME" "$DNS_PTR_TYPE" "$DNS_CACHE_REPEATS"

run_configuration "CACHE ON" "$DNS_CACHE_PORT" on
run_configuration "CACHE OFF" "$DNS_NO_CACHE_PORT" off

header "TIMING SUMMARY"
printf 'Cache ON average:  %s s\n' "$(average "${CACHE_TIMES[@]}")"
printf 'Cache OFF average: %s s\n' "$(average "${NO_CACHE_TIMES[@]}")"
echo "Timings are informational; this test does not enforce a speed threshold."
printf '\nPassed: %d | Failed: %d\n' "$PASSED" "$FAILED"
(( FAILED == 0 ))
