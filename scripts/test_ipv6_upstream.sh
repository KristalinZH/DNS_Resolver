#!/usr/bin/env bash

set -u

DNS_SERVER_BIN="${DNS_SERVER_BIN:-./build/bin/dns_server}"
LISTEN_ADDRESS="::1"
LISTEN_PORT="5354"
IPV6_UPSTREAM="2001:4860:4860::8888"
IPV4_UPSTREAM="8.8.8.8"

SERVER_PID=""

cleanup() {
    if [[ -n "$SERVER_PID" ]]; then
        kill "$SERVER_PID" 2>/dev/null || true
        wait "$SERVER_PID" 2>/dev/null || true
    fi
}

trap cleanup EXIT INT TERM

if [[ ! -x "$DNS_SERVER_BIN" ]]; then
    echo "ERROR: DNS server executable not found: $DNS_SERVER_BIN"
    exit 1
fi

echo "========================================"
echo " IPv6 upstream connectivity test"
echo "========================================"

echo
echo "[1/3] Direct IPv4 upstream test"

IPV4_RESULT=$(dig +time=3 +tries=1 +noall +comments +answer \
    @"$IPV4_UPSTREAM" example.com A 2>&1 || true)

echo "$IPV4_RESULT"

if grep -q "status: NOERROR" <<< "$IPV4_RESULT"; then
    echo "IPv4 upstream: PASS"
else
    echo "IPv4 upstream: FAIL"
fi

echo
echo "[2/3] Direct IPv6 upstream test"

IPV6_RESULT=$(dig +time=3 +tries=1 +noall +comments +answer \
    @"$IPV6_UPSTREAM" example.com A 2>&1 || true)

echo "$IPV6_RESULT"

if grep -q "status: NOERROR" <<< "$IPV6_RESULT"; then
    echo "IPv6 upstream: PASS"
else
    echo "IPv6 upstream: FAIL"
fi

echo
echo "[3/3] DNS server forwarding through IPv6 upstream"

"$DNS_SERVER_BIN" \
    --mode forwarding \
    --upstream "$IPV6_UPSTREAM" \
    --listen-address "$LISTEN_ADDRESS" \
    --listen-port "$LISTEN_PORT" \
    > /tmp/dns_ipv6_upstream_server.log 2>&1 &

SERVER_PID=$!

sleep 1

if ! kill -0 "$SERVER_PID" 2>/dev/null; then
    echo "DNS server failed to start:"
    cat /tmp/dns_ipv6_upstream_server.log
    exit 1
fi

SERVER_RESULT=$(dig +time=4 +tries=1 +noall +comments +answer \
    @"$LISTEN_ADDRESS" -p "$LISTEN_PORT" example.com A 2>&1 || true)

echo "$SERVER_RESULT"

if grep -q "status: NOERROR" <<< "$SERVER_RESULT"; then
    echo "IPv6 forwarding server: PASS"
else
    echo "IPv6 forwarding server: FAIL"
fi

echo
echo "========================================"
echo " Test summary"
echo "========================================"

if grep -q "status: NOERROR" <<< "$IPV4_RESULT" &&
   grep -q "status: NOERROR" <<< "$IPV6_RESULT" &&
   grep -q "status: NOERROR" <<< "$SERVER_RESULT"; then
    echo "All IPv6 upstream tests passed."
else
    echo "One or more tests failed."
    echo
    echo "Server log:"
    cat /tmp/dns_ipv6_upstream_server.log
fi