
#!/usr/bin/env bash

# ============================================================
# DNS Resolver - Integration Test Suite
#
# Tests:
#   - Forwarding mode
#   - Recursive mode
#   - Cache enabled / disabled
#   - DNS record types: A, AAAA, MX, NS, TXT, CNAME, PTR
#   - NXDOMAIN response
#   - RD flag behavior
#   - Concurrent requests
#   - CLI validation
#   - Root hints validation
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
# ============================================================

set -uo pipefail

# ------------------------------------------------------------
# Configuration
# ------------------------------------------------------------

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

BASE_PORT=5354

# ------------------------------------------------------------
# Colors
# ------------------------------------------------------------

if [[ -t 1 ]]; then
    GREEN='\033[0;32m'
    RED='\033[0;31m'
    YELLOW='\033[1;33m'
    BLUE='\033[0;34m'
    CYAN='\033[0;36m'
    RESET='\033[0m'
else
    GREEN=''
    RED=''
    YELLOW=''
    BLUE=''
    CYAN=''
    RESET=''
fi

# ------------------------------------------------------------
# Test counters and temporary files
# ------------------------------------------------------------

TOTAL_TESTS=0
PASSED_TESTS=0
FAILED_TESTS=0
SKIPPED_TESTS=0

TEMP_DIR="$(mktemp -d)"

SERVER_PID=""

CURRENT_PORT=""

SERVER_LOG="${TEMP_DIR}/server.log"

# ------------------------------------------------------------
# Output helpers
# ------------------------------------------------------------

print_header()
{
    echo
    echo -e "${BLUE}============================================================${RESET}"
    echo -e "${BLUE} $1${RESET}"
    echo -e "${BLUE}============================================================${RESET}"
}

print_section()
{
    echo
    echo -e "${CYAN}--- $1 ---${RESET}"
}

pass()
{
    ((TOTAL_TESTS += 1))
    ((PASSED_TESTS += 1))

    echo -e "${GREEN}[PASS]${RESET} $1"
}

fail()
{
    ((TOTAL_TESTS += 1))
    ((FAILED_TESTS += 1))

    echo -e "${RED}[FAIL]${RESET} $1"
}

skip()
{
    ((TOTAL_TESTS += 1))
    ((SKIPPED_TESTS += 1))

    echo -e "${YELLOW}[SKIP]${RESET} $1"
}

# ------------------------------------------------------------
# Cleanup
# ------------------------------------------------------------

stop_server()
{
    if [[ -n "${SERVER_PID}" ]] &&
       kill -0 "${SERVER_PID}" 2>/dev/null; then

        echo -e "${YELLOW}Stopping DNS server (PID ${SERVER_PID})...${RESET}"

        kill "${SERVER_PID}" 2>/dev/null || true

        # Give the server time to shut down.
        for _ in {1..20}; do
            if ! kill -0 "${SERVER_PID}" 2>/dev/null; then
                break
            fi

            sleep 0.1
        done

        # Force termination if it did not stop.
        if kill -0 "${SERVER_PID}" 2>/dev/null; then
            kill -9 "${SERVER_PID}" 2>/dev/null || true
        fi

        wait "${SERVER_PID}" 2>/dev/null || true
    fi

    SERVER_PID=""
}

cleanup()
{
    stop_server

    rm -rf "${TEMP_DIR}"
}

trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# ------------------------------------------------------------
# Environment validation
# ------------------------------------------------------------

check_environment()
{
    print_header "ENVIRONMENT CHECK"

    if [[ ! -x "${DNS_SERVER_BIN}" ]]; then
        echo -e "${RED}DNS server executable not found or not executable:${RESET}"
        echo "  ${DNS_SERVER_BIN}"
        echo
        echo "Build the project first or set DNS_SERVER_BIN."
        exit 1
    fi

    pass "DNS server executable exists"

    if ! command -v dig >/dev/null 2>&1; then
        echo -e "${RED}The 'dig' command is required.${RESET}"
        echo "Install the dnsutils package."
        exit 1
    fi

    pass "dig is installed"

    if [[ ! -f "${DNS_ROOT_HINTS}" ]]; then
        echo -e "${YELLOW}Root hints file not found:${RESET}"
        echo "  ${DNS_ROOT_HINTS}"
        echo "Recursive mode tests will be skipped."
    else
        pass "Root hints file exists"
    fi

    echo
    echo "Executable:  ${DNS_SERVER_BIN}"
    echo "Upstream:    ${DNS_UPSTREAM}:${DNS_UPSTREAM_PORT}"
    echo "Root hints:  ${DNS_ROOT_HINTS}"
    echo "Test host:   ${DNS_TEST_HOST}"
}

# ------------------------------------------------------------
# Start and stop server
# ------------------------------------------------------------

start_server()
{
    local mode="$1"
    local cache_enabled="$2"
    local port="$3"

    stop_server

    CURRENT_PORT="${port}"

    : > "${SERVER_LOG}"

    local args=(
        --mode "${mode}"
        --listen-address "${DNS_TEST_HOST}"
        --listen-port "${port}"
    )

    if [[ "${mode}" == "forwarding" ]]; then
        args+=(
            --upstream "${DNS_UPSTREAM}"
            --upstream-port "${DNS_UPSTREAM_PORT}"
        )
    else
        args+=(
            --root-hints "${DNS_ROOT_HINTS}"
        )
    fi

    if [[ "${cache_enabled}" == "false" ]]; then
        args+=(--no-cache)
    fi

    echo
    echo "Starting DNS server:"
    echo "  Mode:  ${mode}"
    echo "  Cache: ${cache_enabled}"
    echo "  Port:  ${port}"

    "${DNS_SERVER_BIN}" "${args[@]}" > "${SERVER_LOG}" 2>&1 &

    SERVER_PID=$!

    # Wait for the process to initialize.
    sleep 0.5

    if ! kill -0 "${SERVER_PID}" 2>/dev/null; then
        echo -e "${RED}Server failed to start.${RESET}"
        cat "${SERVER_LOG}"

        SERVER_PID=""
        return 1
    fi

    if ! grep -q "DNS server listening" "${SERVER_LOG}"; then
        echo -e "${YELLOW}Server is running, but its startup message was not detected.${RESET}"
        cat "${SERVER_LOG}"
    fi

    return 0
}

# ------------------------------------------------------------
# DNS query helpers
# ------------------------------------------------------------

run_dig()
{
    local name="$1"
    local type="$2"

    dig \
        @"${DNS_TEST_HOST}" \
        -p "${CURRENT_PORT}" \
        "${name}" \
        "${type}" \
        +time="${DNS_TEST_TIMEOUT}" \
        +tries=1 \
        +noall \
        +comments \
        +answer
}

has_answer()
{
    local output="$1"

    grep -q "status: NOERROR" <<< "${output}" &&
    awk '!/^;/ && NF { found=1 } END { exit !found }' <<< "${output}"
}

has_status()
{
    local output="$1"
    local status="$2"

    grep -q "status: ${status}" <<< "${output}"
}

# ------------------------------------------------------------
# Individual DNS tests
# ------------------------------------------------------------

test_dns_record()
{
    local description="$1"
    local name="$2"
    local type="$3"

    local output

    if output="$(run_dig "${name}" "${type}" 2>&1)" &&
       has_answer "${output}"; then

        pass "${description}"
    else
        fail "${description}"

        echo "  Query: ${name} ${type}"
        echo "  Response:"
        echo "${output}" | sed 's/^/    /'
    fi
}

test_nxdomain()
{
    local description="NXDOMAIN response"

    local name="this-name-should-not-exist-928374.example.com"

    local output

    if output="$(run_dig "${name}" A 2>&1)" &&
       has_status "${output}" "NXDOMAIN"; then

        pass "${description}"
    else
        fail "${description}"

        echo "${output}" | sed 's/^/    /'
    fi
}

test_norecurse()
{
    local description="Query with RD=0"

    local output

    if output="$(
        dig \
            @"${DNS_TEST_HOST}" \
            -p "${CURRENT_PORT}" \
            www.google.com \
            A \
            +norecurse \
            +time="${DNS_TEST_TIMEOUT}" \
            +tries=1 \
            +noall \
            +comments \
            +answer 2>&1
    )" && has_answer "${output}"; then

        pass "${description}"
    else
        fail "${description}"

        echo "${output}" | sed 's/^/    /'
    fi
}

# ------------------------------------------------------------
# Concurrent requests
# ------------------------------------------------------------

test_parallel_requests()
{
    local count="${DNS_PARALLEL_REQUESTS}"
    local jobs="${DNS_PARALLEL_JOBS}"

    print_section "CONCURRENT REQUESTS (${count} requests)"

    local -a pids=()

    local i

    for ((i = 1; i <= count; i++)); do
        (
            dig \
                @"${DNS_TEST_HOST}" \
                -p "${CURRENT_PORT}" \
                www.google.com \
                A \
                +time="${DNS_TEST_TIMEOUT}" \
                +tries=1 \
                +noall \
                +comments \
                +answer \
                > "${TEMP_DIR}/parallel_${i}.log" 2>&1

            has_answer "$(cat "${TEMP_DIR}/parallel_${i}.log")"
        ) &

        pids+=("$!")

        # Limit the number of simultaneous processes.
        if (( ${#pids[@]} >= jobs )); then
            wait "${pids[0]}" 2>/dev/null
            local result=$?

            if (( result == 0 )); then
                ((PARALLEL_SUCCESSES += 1))
            else
                ((PARALLEL_FAILURES += 1))
            fi

            pids=("${pids[@]:1}")
        fi
    done

    # Wait for remaining requests.
    for pid in "${pids[@]}"; do
        if wait "${pid}" 2>/dev/null; then
            ((PARALLEL_SUCCESSES += 1))
        else
            ((PARALLEL_FAILURES += 1))
        fi
    done

    if (( PARALLEL_FAILURES == 0 )); then
        pass "All ${count} concurrent DNS requests succeeded"
    else
        fail "Concurrent DNS requests: ${PARALLEL_SUCCESSES}/${count} succeeded"

        echo "  Successful: ${PARALLEL_SUCCESSES}"
        echo "  Failed:     ${PARALLEL_FAILURES}"
    fi
}

# ------------------------------------------------------------
# Full DNS test suite for one server configuration
# ------------------------------------------------------------

test_dns_configuration()
{
    local mode="$1"
    local cache_enabled="$2"
    local port="$3"

    print_header "${mode^^} MODE | CACHE ${cache_enabled^^}"

    if [[ "${mode}" == "recursive" ]] &&
       [[ ! -f "${DNS_ROOT_HINTS}" ]]; then

        skip "Recursive mode skipped: root hints file unavailable"
        return
    fi

    if ! start_server "${mode}" "${cache_enabled}" "${port}"; then
        fail "Server startup (${mode}, cache=${cache_enabled})"
        return
    fi

    print_section "DNS RECORD TYPES"

    test_dns_record "A record" \
        "www.google.com" A

    test_dns_record "AAAA record" \
        "google.com" AAAA

    test_dns_record "MX record" \
        "gmail.com" MX

    test_dns_record "NS record" \
        "example.com" NS

    test_dns_record "TXT record" \
        "google.com" TXT

    test_dns_record "CNAME record" \
        "www.youtube.com" CNAME

    test_dns_record "PTR record" \
        "8.8.8.8" PTR

    print_section "DNS RESPONSE BEHAVIOR"

    test_nxdomain

    test_norecurse

    print_section "CACHE BEHAVIOR"

    # Repeated query: both requests must succeed.
    # This checks that enabling the cache does not break responses.
    local first
    local second

    if first="$(run_dig www.google.com A 2>&1)" &&
       has_answer "${first}" &&
       second="$(run_dig www.google.com A 2>&1)" &&
       has_answer "${second}"; then

        pass "Repeated query succeeds"
    else
        fail "Repeated query succeeds"
    fi

    test_parallel_requests

    stop_server
}

# ------------------------------------------------------------
# CLI tests
# ------------------------------------------------------------

test_cli()
{
    print_header "COMMAND-LINE VALIDATION"

    local output

    # Help should exit successfully.
    if output="$("${DNS_SERVER_BIN}" --help 2>&1)"; then
        if grep -q -- "--mode" <<< "${output}"; then
            pass "--help"
        else
            fail "--help output"
        fi
    else
        fail "--help"
    fi

    # Invalid mode should fail.
    if "${DNS_SERVER_BIN}" --mode invalid \
        > "${TEMP_DIR}/cli_invalid.log" 2>&1; then

        fail "Invalid mode rejected"
    else
        pass "Invalid mode rejected"
    fi

    # Invalid port should fail.
    if "${DNS_SERVER_BIN}" \
        --mode forwarding \
        --listen-port 99999 \
        > "${TEMP_DIR}/cli_port.log" 2>&1; then

        fail "Invalid listen port rejected"
    else
        pass "Invalid listen port rejected"
    fi

    # Unknown option should fail.
    if "${DNS_SERVER_BIN}" --unknown-option \
        > "${TEMP_DIR}/cli_unknown.log" 2>&1; then

        fail "Unknown option rejected"
    else
        pass "Unknown option rejected"
    fi

    # Forwarding mode with recursive-only option should fail.
    if "${DNS_SERVER_BIN}" \
        --mode forwarding \
        --root-hints "${DNS_ROOT_HINTS}" \
        > "${TEMP_DIR}/cli_conflict.log" 2>&1; then

        fail "Incompatible options rejected"
    else
        pass "Incompatible options rejected"
    fi

    # Recursive mode with a missing root hints file should fail.
    if "${DNS_SERVER_BIN}" \
        --mode recursive \
        --root-hints "${TEMP_DIR}/missing_named.root" \
        > "${TEMP_DIR}/cli_root_hints.log" 2>&1; then

        fail "Missing root hints file rejected"
    else
        pass "Missing root hints file rejected"
    fi
}

# ------------------------------------------------------------
# Summary
# ------------------------------------------------------------

print_summary()
{
    print_header "TEST SUMMARY"

    echo -e "Total tests:   ${TOTAL_TESTS}"
    echo -e "${GREEN}Passed:        ${PASSED_TESTS}${RESET}"
    echo -e "${RED}Failed:        ${FAILED_TESTS}${RESET}"
    echo -e "${YELLOW}Skipped:       ${SKIPPED_TESTS}${RESET}"

    echo

    if (( FAILED_TESTS == 0 )); then
        echo -e "${GREEN}ALL EXECUTED TESTS PASSED.${RESET}"
        return 0
    fi

    echo -e "${RED}SOME TESTS FAILED.${RESET}"
    return 1
}

# ------------------------------------------------------------
# Main
# ------------------------------------------------------------

main()
{
    print_header "DNS RESOLVER INTEGRATION TEST SUITE"

    check_environment

    # Initialize concurrency counters.
    PARALLEL_SUCCESSES=0
    PARALLEL_FAILURES=0

    # CLI validation does not require a running server.
    test_cli

    # Forwarding mode:
    #   - cache enabled
    #   - cache disabled
    test_dns_configuration \
        forwarding true "${BASE_PORT}"

    test_dns_configuration \
        forwarding false "$((BASE_PORT + 1))"

    # Recursive mode:
    #   - cache enabled
    #   - cache disabled
    test_dns_configuration \
        recursive true "$((BASE_PORT + 2))"

    test_dns_configuration \
        recursive false "$((BASE_PORT + 3))"

    print_summary
}

main "$@"
