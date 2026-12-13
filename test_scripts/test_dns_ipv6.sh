#!/usr/bin/env bash
#
# DNS Resolver - IPv6 integration tests
#
# Tests:
#   - DNS server listening on IPv6 loopback (::1)
#   - DNS queries sent to the server over IPv6
#   - Recursive mode over an IPv6 listener (when root hints are available)
#   - Optional IPv6 upstream transport through forwarding mode
#
# Public IPv6 tests are skipped when the environment has no IPv6 connectivity.
#
# Usage:
#   ./scripts/test_dns_ipv6.sh
#
# Optional environment variables:
#   DNS_SERVER_BIN, DNS_ROOT_HINTS, DNS_UPSTREAM_V6, DNS_TEST_TIMEOUT
#   DNS_IPV6_FORWARD_PORT, DNS_IPV6_RECURSIVE_PORT

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

DNS_SERVER_BIN="${DNS_SERVER_BIN:-${PROJECT_DIR}/build/bin/dns_server}"
DNS_ROOT_HINTS="${DNS_ROOT_HINTS:-${PROJECT_DIR}/config/named.root}"
DNS_UPSTREAM_V4="${DNS_UPSTREAM_V4:-8.8.8.8}"
DNS_UPSTREAM_V6="${DNS_UPSTREAM_V6:-2001:4860:4860::8888}"
DNS_TEST_TIMEOUT="${DNS_TEST_TIMEOUT:-6}"
DNS_IPV6_FORWARD_PORT="${DNS_IPV6_FORWARD_PORT:-5360}"
DNS_IPV6_RECURSIVE_PORT="${DNS_IPV6_RECURSIVE_PORT:-5361}"
SERVER_PID=""
TEMP_DIR="$(mktemp -d)"
TOTAL=0; PASSED=0; FAILED=0; SKIPPED=0

if [[ -t 1 ]]; then
    GREEN=$'\033[0;32m'; RED=$'\033[0;31m'; YELLOW=$'\033[1;33m'; BLUE=$'\033[0;34m'; RESET=$'\033[0m'
else
    GREEN=""; RED=""; YELLOW=""; BLUE=""; RESET=""
fi

header() { printf '\n%s============================================================%s\n%s %s%s\n' "$BLUE" "$RESET" "$BLUE" "$1" "$RESET"; }
pass() { TOTAL=$((TOTAL+1)); PASSED=$((PASSED+1)); printf '%s[PASS]%s %s\n' "$GREEN" "$RESET" "$1"; }
fail() { TOTAL=$((TOTAL+1)); FAILED=$((FAILED+1)); printf '%s[FAIL]%s %s\n' "$RED" "$RESET" "$1"; }
skip() { TOTAL=$((TOTAL+1)); SKIPPED=$((SKIPPED+1)); printf '%s[SKIP]%s %s\n' "$YELLOW" "$RESET" "$1"; }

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

if [[ ! -x "$DNS_SERVER_BIN" ]]; then
    echo "ERROR: executable not found: $DNS_SERVER_BIN (run make first)"
    exit 1
fi
if ! command -v dig >/dev/null 2>&1; then
    echo "ERROR: dig is required (install dnsutils)"
    exit 1
fi

# Check whether IPv6 loopback is configured in this environment.
if [[ -r /proc/net/if_inet6 ]] && ! awk '$1 == "00000000000000000000000000000001" { found=1 } END { exit !found }' /proc/net/if_inet6; then
    header "IPv6 TESTS"
    skip "IPv6 loopback (::1) is not configured in this environment"
    echo "Enable IPv6 loopback in the container/host and rerun this script."
    exit 0
fi

start_server() {
    local port="$1"; shift
    local log="$TEMP_DIR/server_${port}.log"
    stop_server
    "$DNS_SERVER_BIN" "$@" --listen-address ::1 --listen-port "$port" >"$log" 2>&1 &
    SERVER_PID=$!
    for _ in {1..30}; do
        if ! kill -0 "$SERVER_PID" 2>/dev/null; then
            echo "Server failed to start:"
            cat "$log"
            SERVER_PID=""
            return 1
        fi
        if dig @::1 -p "$port" example.com A +time=1 +tries=1 +noall +comments >/dev/null 2>&1; then
            return 0
        fi
        sleep 0.1
    done
    echo "Server did not respond on [::1]:$port:"
    cat "$log"
    stop_server
    return 1
}

test_query() {
    local label="$1" port="$2" name="$3" type="$4" output
    output="$(dig @::1 -p "$port" "$name" "$type" +time="$DNS_TEST_TIMEOUT" +tries=1 +noall +comments +answer 2>&1)"
    if grep -q 'status: NOERROR' <<<"$output" &&
       awk '!/^;/ && NF { found=1 } END { exit !found }' <<<"$output"; then
        pass "$label"
    else
        fail "$label"
        sed 's/^/  /' <<<"$output"
    fi
}

header "IPv6 LISTENER: FORWARDING MODE"
if start_server "$DNS_IPV6_FORWARD_PORT" --mode forwarding --upstream "$DNS_UPSTREAM_V4" --upstream-port 53; then
    test_query "IPv6 client -> IPv6 listener -> IPv4 upstream (A)" "$DNS_IPV6_FORWARD_PORT" www.google.com A
    test_query "IPv6 client -> IPv6 listener -> IPv4 upstream (AAAA)" "$DNS_IPV6_FORWARD_PORT" google.com AAAA
    stop_server
else
    fail "Forwarding server binds and responds on IPv6 loopback"
fi

header "IPv6 LISTENER: RECURSIVE MODE"
if [[ -f "$DNS_ROOT_HINTS" ]]; then
    if start_server "$DNS_IPV6_RECURSIVE_PORT" --mode recursive --root-hints "$DNS_ROOT_HINTS"; then
        test_query "IPv6 client -> recursive resolver (A)" "$DNS_IPV6_RECURSIVE_PORT" www.google.com A
        stop_server
    else
        fail "Recursive server binds and responds on IPv6 loopback"
    fi
else
    skip "Recursive IPv6 listener test: root hints file unavailable"
fi

header "IPv6 UPSTREAM TRANSPORT (OPTIONAL)"
# First check whether this environment can reach Google's public IPv6 DNS.
probe="$(dig @"$DNS_UPSTREAM_V6" example.com A +time=2 +tries=1 +noall +comments +answer 2>&1)"
if grep -q 'status: NOERROR' <<<"$probe"; then
    local_port=$((DNS_IPV6_FORWARD_PORT+2))
    if start_server "$local_port" --mode forwarding --upstream "$DNS_UPSTREAM_V6" --upstream-port 53; then
        test_query "Forwarding resolver uses IPv6 upstream transport" "$local_port" example.com A
        stop_server
    else
        fail "Server starts with IPv6 upstream address"
    fi
else
    skip "Public IPv6 upstream unavailable; IPv6 upstream transport test not run"
fi

header "IPv6 TEST SUMMARY"
printf 'Total: %d | Passed: %d | Failed: %d | Skipped: %d\n' "$TOTAL" "$PASSED" "$FAILED" "$SKIPPED"
(( FAILED == 0 ))
