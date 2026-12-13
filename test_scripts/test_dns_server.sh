#!/usr/bin/env bash
#
# DNS Resolver - Integration test suite
#
# Covers:
#   - Forwarding and recursive modes
#   - Cache enabled / disabled
#   - A, AAAA, MX, NS, TXT, CNAME and PTR answers
#   - NXDOMAIN and RD=0 behavior
#   - Repeated and concurrent requests
#   - CLI validation
#
# Usage:
#   ./scripts/test_dns_server.sh
#
# Optional environment variables:
#   DNS_SERVER_BIN=/path/to/dns_server
#   DNS_UPSTREAM=8.8.8.8
#   DNS_UPSTREAM_PORT=53
#   DNS_ROOT_HINTS=/path/to/named.root
#   DNS_TEST_HOST=127.0.0.1
#   DNS_TEST_TIMEOUT=5
#   DNS_PARALLEL_REQUESTS=20
#   DNS_PARALLEL_JOBS=10
#   DNS_TEST_BASE_PORT=5354
#   CNAME_TEST_NAME=www.github.com

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

DNS_SERVER_BIN="${DNS_SERVER_BIN:-${PROJECT_DIR}/build/bin/dns_server}"
DNS_UPSTREAM="${DNS_UPSTREAM:-8.8.8.8}"
DNS_UPSTREAM_PORT="${DNS_UPSTREAM_PORT:-53}"
DNS_ROOT_HINTS="${DNS_ROOT_HINTS:-${PROJECT_DIR}/config/named.root}"
DNS_TEST_HOST="${DNS_TEST_HOST:-127.0.0.1}"
DNS_TEST_TIMEOUT="${DNS_TEST_TIMEOUT:-5}"
DNS_PARALLEL_REQUESTS="${DNS_PARALLEL_REQUESTS:-20}"
DNS_PARALLEL_JOBS="${DNS_PARALLEL_JOBS:-10}"
DNS_TEST_BASE_PORT="${DNS_TEST_BASE_PORT:-5354}"
CNAME_TEST_NAME="${CNAME_TEST_NAME:-www.github.com}"

TOTAL=0
PASSED=0
FAILED=0
SKIPPED=0
SERVER_PID=""
CURRENT_PORT=""
TEMP_DIR="$(mktemp -d)"

if [[ -t 1 ]]; then
    GREEN=$'\033[0;32m'; RED=$'\033[0;31m'; YELLOW=$'\033[1;33m'
    BLUE=$'\033[0;34m'; CYAN=$'\033[0;36m'; RESET=$'\033[0m'
else
    GREEN=""; RED=""; YELLOW=""; BLUE=""; CYAN=""; RESET=""
fi

header() { printf '\n%s============================================================%s\n%s %s%s\n' "$BLUE" "$RESET" "$BLUE" "$1" "$RESET"; }
section() { printf '\n%s--- %s ---%s\n' "$CYAN" "$1" "$RESET"; }
pass() { TOTAL=$((TOTAL+1)); PASSED=$((PASSED+1)); printf '%s[PASS]%s %s\n' "$GREEN" "$RESET" "$1"; }
fail() { TOTAL=$((TOTAL+1)); FAILED=$((FAILED+1)); printf '%s[FAIL]%s %s\n' "$RED" "$RESET" "$1"; }
skip() { TOTAL=$((TOTAL+1)); SKIPPED=$((SKIPPED+1)); printf '%s[SKIP]%s %s\n' "$YELLOW" "$RESET" "$1"; }

stop_server() {
    if [[ -n "$SERVER_PID" ]] && kill -0 "$SERVER_PID" 2>/dev/null; then
        kill -TERM "$SERVER_PID" 2>/dev/null || true
        for _ in {1..30}; do
            kill -0 "$SERVER_PID" 2>/dev/null || break
            sleep 0.1
        done
        if kill -0 "$SERVER_PID" 2>/dev/null; then
            kill -KILL "$SERVER_PID" 2>/dev/null || true
        fi
        wait "$SERVER_PID" 2>/dev/null || true
    fi
    SERVER_PID=""
}

cleanup() {
    stop_server
    rm -rf "$TEMP_DIR"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

check_environment() {
    header "ENVIRONMENT CHECK"
    if [[ ! -x "$DNS_SERVER_BIN" ]]; then
        printf '%sDNS server binary missing or not executable:%s %s\n' "$RED" "$RESET" "$DNS_SERVER_BIN"
        echo "Build first with: make"
        exit 1
    fi
    pass "DNS server executable exists"

    if ! command -v dig >/dev/null 2>&1; then
        echo "The 'dig' command is required (usually provided by dnsutils)."
        exit 1
    fi
    pass "dig is installed"

    if [[ -f "$DNS_ROOT_HINTS" ]]; then
        pass "Root hints file exists"
    else
        echo "Root hints unavailable; recursive configurations will be skipped."
    fi

    printf 'Binary:      %s\nUpstream:    %s:%s\nRoot hints:  %s\nListen host: %s\n' \
        "$DNS_SERVER_BIN" "$DNS_UPSTREAM" "$DNS_UPSTREAM_PORT" "$DNS_ROOT_HINTS" "$DNS_TEST_HOST"
}

start_server() {
    local mode="$1" cache="$2" port="$3"
    local log_file="$TEMP_DIR/server_${port}.log"
    local -a args=(--mode "$mode" --listen-address "$DNS_TEST_HOST" --listen-port "$port")

    stop_server
    CURRENT_PORT="$port"

    if [[ "$mode" == "forwarding" ]]; then
        args+=(--upstream "$DNS_UPSTREAM" --upstream-port "$DNS_UPSTREAM_PORT")
    else
        args+=(--root-hints "$DNS_ROOT_HINTS")
    fi
    [[ "$cache" == "false" ]] && args+=(--no-cache)

    "$DNS_SERVER_BIN" "${args[@]}" >"$log_file" 2>&1 &
    SERVER_PID=$!

    for _ in {1..30}; do
        if ! kill -0 "$SERVER_PID" 2>/dev/null; then
            echo "Server failed to start (port $port):"
            cat "$log_file"
            SERVER_PID=""
            return 1
        fi
        if dig @"$DNS_TEST_HOST" -p "$port" example.com A +time=1 +tries=1 +noall +comments >/dev/null 2>&1; then
            return 0
        fi
        sleep 0.1
    done

    echo "Server did not respond on port $port:"
    cat "$log_file"
    stop_server
    return 1
}

run_dig() {
    local name="$1" type="$2"
    dig @"$DNS_TEST_HOST" -p "$CURRENT_PORT" "$name" "$type" \
        +time="$DNS_TEST_TIMEOUT" +tries=1 +noall +comments +answer 2>&1
}

has_answer() {
    grep -q 'status: NOERROR' <<<"$1" &&
        awk '!/^;/ && NF { found=1 } END { exit !found }' <<<"$1"
}
has_status() { grep -q "status: $2" <<<"$1"; }

test_record() {
    local label="$1" name="$2" type="$3" output
    if output="$(run_dig "$name" "$type")" && has_answer "$output"; then
        pass "$label"
    else
        fail "$label"
        printf '  Query: %s %s\n%s\n' "$name" "$type" "$output" | sed 's/^/  /'
    fi
}

test_nxdomain() {
    local output
    output="$(run_dig this-name-should-not-exist-928374.invalid A)"
    if has_status "$output" NXDOMAIN; then pass "NXDOMAIN response"
    else fail "NXDOMAIN response"; sed 's/^/  /' <<<"$output"; fi
}

test_rd0() {
    local output
    output="$(dig @"$DNS_TEST_HOST" -p "$CURRENT_PORT" www.google.com A \
        +norecurse +time="$DNS_TEST_TIMEOUT" +tries=1 +noall +comments +answer 2>&1)"
    if has_answer "$output"; then pass "RD=0 query receives an answer (cache/available data)"
    else fail "RD=0 query receives an answer"; sed 's/^/  /' <<<"$output"; fi
}

test_parallel() {
    local count="$DNS_PARALLEL_REQUESTS" jobs="$DNS_PARALLEL_JOBS"
    local -a pids=()
    local successes=0 failures=0 i pid
    section "CONCURRENT REQUESTS ($count requests, max $jobs at once)"

    for ((i=1; i<=count; i++)); do
        (
            local out
            out="$(dig @"$DNS_TEST_HOST" -p "$CURRENT_PORT" www.google.com A \
                +time="$DNS_TEST_TIMEOUT" +tries=1 +noall +comments +answer 2>&1)"
            has_answer "$out"
        ) &
        pids+=("$!")

        if (( ${#pids[@]} >= jobs )); then
            pid="${pids[0]}"
            if wait "$pid"; then successes=$((successes+1)); else failures=$((failures+1)); fi
            pids=("${pids[@]:1}")
        fi
    done
    for pid in "${pids[@]}"; do
        if wait "$pid"; then successes=$((successes+1)); else failures=$((failures+1)); fi
    done

    if (( failures == 0 )); then pass "All $count concurrent requests succeeded"
    else fail "Concurrent requests: $successes/$count succeeded ($failures failed)"; fi
}

test_configuration() {
    local mode="$1" cache="$2" port="$3"
    header "${mode^^} MODE | CACHE ${cache^^}"

    if [[ "$mode" == recursive && ! -f "$DNS_ROOT_HINTS" ]]; then
        skip "Recursive mode ($cache): root hints unavailable"
        return
    fi
    if ! start_server "$mode" "$cache" "$port"; then
        fail "Server startup ($mode, cache=$cache)"
        return
    fi

    section "DNS RECORD TYPES"
    test_record "A record" www.google.com A
    test_record "AAAA record" google.com AAAA
    test_record "MX record" gmail.com MX
    test_record "NS record" example.com NS
    test_record "TXT record" google.com TXT
    test_record "CNAME record" "$CNAME_TEST_NAME" CNAME
    test_record "PTR record" 8.8.8.8.in-addr.arpa PTR

    section "RESPONSE BEHAVIOR"
    test_nxdomain
    test_rd0

    section "REPEATED QUERY"
    local first second
    first="$(run_dig www.google.com A)"
    second="$(run_dig www.google.com A)"
    if has_answer "$first" && has_answer "$second"; then
        pass "Repeated query succeeds (functional check; not a cache-hit measurement)"
    else
        fail "Repeated query succeeds"
    fi

    test_parallel
    stop_server
}

test_cli() {
    header "COMMAND-LINE VALIDATION"
    local output
    if output="$("$DNS_SERVER_BIN" --help 2>&1)" && grep -q -- '--mode' <<<"$output"; then pass "--help"
    else fail "--help"; fi

    if "$DNS_SERVER_BIN" --mode invalid >"$TEMP_DIR/cli_mode.log" 2>&1; then fail "Invalid mode rejected"
    else pass "Invalid mode rejected"; fi

    if "$DNS_SERVER_BIN" --mode forwarding --listen-port 99999 >"$TEMP_DIR/cli_port.log" 2>&1; then
        fail "Invalid listen port rejected"
    else pass "Invalid listen port rejected"; fi

    if "$DNS_SERVER_BIN" --unknown-option >"$TEMP_DIR/cli_unknown.log" 2>&1; then
        fail "Unknown option rejected"
    else pass "Unknown option rejected"; fi

    if "$DNS_SERVER_BIN" --mode forwarding --root-hints "$DNS_ROOT_HINTS" >"$TEMP_DIR/cli_conflict.log" 2>&1; then
        fail "Incompatible options rejected"
    else pass "Incompatible options rejected"; fi

    if "$DNS_SERVER_BIN" --mode recursive --root-hints "$TEMP_DIR/missing.named.root" >"$TEMP_DIR/cli_root.log" 2>&1; then
        fail "Missing root hints rejected"
    else pass "Missing root hints rejected"; fi
}

summary() {
    header "INTEGRATION TEST SUMMARY"
    printf 'Total:   %d\nPassed:  %d\nFailed:  %d\nSkipped: %d\n' "$TOTAL" "$PASSED" "$FAILED" "$SKIPPED"
    (( FAILED == 0 ))
}

main() {
    header "DNS RESOLVER INTEGRATION TEST SUITE"
    check_environment
    test_cli
    test_configuration forwarding true "$DNS_TEST_BASE_PORT"
    test_configuration forwarding false "$((DNS_TEST_BASE_PORT+1))"
    test_configuration recursive true "$((DNS_TEST_BASE_PORT+2))"
    test_configuration recursive false "$((DNS_TEST_BASE_PORT+3))"
    summary
}
main "$@"
