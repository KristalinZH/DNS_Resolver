#!/usr/bin/env python3
import argparse
import concurrent.futures
import csv
import json
import os
import platform
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
from collections import Counter
from pathlib import Path

QTYPES = {
    "A": 1,
    "NS": 2,
    "CNAME": 5,
    "SOA": 6,
    "PTR": 12,
    "MX": 15,
    "TXT": 16,
    "AAAA": 28,
}
RCODES = {
    0: "NOERROR",
    1: "FORMERR",
    2: "SERVFAIL",
    3: "NXDOMAIN",
    4: "NOTIMP",
    5: "REFUSED",
}

# Стабилни домейни, които резолват чисто и в forwarding, и в recursive режим
COLD_TEST_DOMAINS = [
    ("example.com", "A"),
    ("google.com", "A"),
    ("cloudflare.com", "A"),
    ("github.com", "A"),
    ("wikipedia.org", "A"),
    ("ietf.org", "A"),
    ("mozilla.org", "A"),
    ("python.org", "A"),
]

RECORD_TYPE_SAMPLES = [
    ("example.com", "A"),
    ("google.com", "AAAA"),
    ("google.com", "MX"),
    ("cloudflare.com", "NS"),
    ("google.com", "TXT"),
    ("docs.python.org", "CNAME"),
]

# Чисти NXDOMAIN (без Cloudflare Compact Denial) и гарантирани NODATA (apex CNAME / без MX)
NEGATIVE_SAMPLES = {
    "nxdomain": [
        ("nxdomain-bench-check-98765.google.com", "A"),
        ("nxdomain-bench-check-98765.wikipedia.org", "A"),
    ],
    "nodata": [
        ("dns.google", "MX"),
        ("google.com", "CNAME"),
    ],
}


def build_dns_query(txid: int, domain: str, qtype: int) -> bytes:
    header = struct.pack("!HHHHHH", txid, 0x0100, 1, 0, 0, 0)
    labels = b"".join(
        bytes([len(part)]) + part.encode("ascii")
        for part in domain.strip(".").split(".")
        if part
    )
    return header + labels + b"\x00" + struct.pack("!HH", qtype, 1)


def send_single_query(
    host: str, port: int, domain: str, qtype_name: str, txid: int = 1, timeout: float = 4.0
):
    family = socket.AF_INET6 if ":" in host else socket.AF_INET
    qtype = QTYPES[qtype_name]
    packet = build_dns_query(txid, domain, qtype)
    target = (host, port, 0, 0) if family == socket.AF_INET6 else (host, port)

    sock = socket.socket(family, socket.SOCK_DGRAM)
    sock.settimeout(timeout)
    t0 = time.perf_counter()
    try:
        sock.sendto(packet, target)
        resp, _ = sock.recvfrom(4096)
        dt_ms = (time.perf_counter() - t0) * 1000.0
        if len(resp) < 12:
            return None, "MALFORMED", 0
        resp_txid, flags, _qd, ancount, _ns, _ar = struct.unpack("!HHHHHH", resp[:12])
        if resp_txid != txid:
            return None, "TXID_MISMATCH", 0
        rcode = RCODES.get(flags & 0x000F, f"RCODE_{flags & 0x000F}")
        return dt_ms, rcode, ancount
    except socket.timeout:
        return None, "TIMEOUT", 0
    except OSError:
        return None, "ERROR", 0
    finally:
        sock.close()


def percentile(sorted_vals: list[float], p: float) -> float:
    if not sorted_vals:
        return 0.0
    idx = min(len(sorted_vals) - 1, int(round((p / 100.0) * (len(sorted_vals) - 1))))
    return sorted_vals[idx]


def summarize_latencies(
    latencies_ms: list[float],
    elapsed_s: float,
    rcodes: Counter,
    sent: int,
    timeouts: int,
    errors: int,
    nodata_count: int = 0,
) -> dict:
    s = sorted(latencies_ms)
    ok = len(s)
    return {
        "sent": sent,
        "completed": ok,
        "timeouts": timeouts,
        "errors": errors,
        "elapsed_s": round(elapsed_s, 4),
        "qps": round(ok / elapsed_s, 2) if elapsed_s > 0 else 0.0,
        "latency_ms": {
            "min": round(s[0], 3) if s else 0.0,
            "avg": round(sum(s) / ok, 3) if ok else 0.0,
            "p50": round(percentile(s, 50), 3),
            "p95": round(percentile(s, 95), 3),
            "p99": round(percentile(s, 99), 3),
            "max": round(s[-1], 3) if s else 0.0,
        },
        "rcodes": dict(rcodes),
        "nodata_responses": nodata_count,
    }


def _py_worker(
    worker_id: int,
    host: str,
    port: int,
    pairs: list[tuple[str, str]],
    queries: int,
    timeout: float,
):
    family = socket.AF_INET6 if ":" in host else socket.AF_INET
    target = (host, port, 0, 0) if family == socket.AF_INET6 else (host, port)
    sock = socket.socket(family, socket.SOCK_DGRAM)
    sock.settimeout(timeout)

    latencies = []
    rcodes = Counter()
    timeouts = 0
    errors = 0
    nodata = 0

    try:
        for i in range(queries):
            domain, qtype_name = pairs[(worker_id + i) % len(pairs)]
            txid = ((worker_id * 10007) + i + 1) & 0xFFFF
            if txid == 0:
                txid = 1
            packet = build_dns_query(txid, domain, QTYPES[qtype_name])
            t0 = time.perf_counter()
            try:
                sock.sendto(packet, target)
                resp, _ = sock.recvfrom(4096)
                dt_ms = (time.perf_counter() - t0) * 1000.0
                if len(resp) < 12:
                    errors += 1
                    continue
                resp_txid, flags, _qd, ancount, _ns, _ar = struct.unpack("!HHHHHH", resp[:12])
                if resp_txid != txid:
                    errors += 1
                    continue
                rcode = RCODES.get(flags & 0x000F, f"RCODE_{flags & 0x000F}")
                rcodes[rcode] += 1
                if rcode == "NOERROR" and ancount == 0:
                    nodata += 1
                latencies.append(dt_ms)
            except socket.timeout:
                timeouts += 1
            except OSError:
                errors += 1
    finally:
        sock.close()
    return latencies, rcodes, timeouts, errors, nodata


def run_python_load(
    host: str,
    port: int,
    pairs: list[tuple[str, str]],
    clients: int,
    total_queries: int,
    timeout: float = 4.0,
) -> dict:
    per_client = total_queries // clients
    remainder = total_queries % clients
    t_start = time.perf_counter()

    all_lat = []
    total_rc = Counter()
    total_to = 0
    total_err = 0
    total_nodata = 0

    with concurrent.futures.ThreadPoolExecutor(max_workers=clients) as pool:
        futs = [
            pool.submit(
                _py_worker,
                cid,
                host,
                port,
                pairs,
                per_client + (1 if cid < remainder else 0),
                timeout,
            )
            for cid in range(clients)
            if (per_client + (1 if cid < remainder else 0)) > 0
        ]
        for f in concurrent.futures.as_completed(futs):
            lats, rc, to, err, nd = f.result()
            all_lat.extend(lats)
            total_rc.update(rc)
            total_to += to
            total_err += err
            total_nodata += nd

    elapsed = time.perf_counter() - t_start
    return summarize_latencies(all_lat, elapsed, total_rc, total_queries, total_to, total_err, total_nodata)


def warmup_cache(host: str, port: int, pairs: list[tuple[str, str]], timeout: float = 5.0):
    results = []
    for idx, (domain, qtype) in enumerate(pairs, start=1):
        dt, rc, an = send_single_query(host, port, domain, qtype, txid=idx, timeout=timeout)
        if dt is None or rc == "SERVFAIL":
            dt, rc, an = send_single_query(host, port, domain, qtype, txid=idx + 1000, timeout=timeout)
        results.append({"domain": domain, "qtype": qtype, "latency_ms": dt, "rcode": rc, "answers": an})
    return results


def run_dnsperf(
    host: str,
    port: int,
    pairs: list[tuple[str, str]],
    duration_s: int = 8,
    clients: int = 32,
) -> dict | None:
    if not shutil.which("dnsperf"):
        return None

    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as tf:
        for domain, qtype in pairs:
            tf.write(f"{domain} {qtype}\n")
        qfile = tf.name

    try:
        family_flag = "inet6" if ":" in host else "inet"
        cmd = [
            "dnsperf",
            "-f",
            family_flag,
            "-s",
            host,
            "-p",
            str(port),
            "-d",
            qfile,
            "-l",
            str(duration_s),
            "-c",
            str(clients),
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
        out = proc.stdout + "\n" + proc.stderr

        def extract(pattern, cast=float, default=0.0):
            m = re.search(pattern, out)
            return cast(m.group(1)) if m else default

        lat_m = re.search(r"Average Latency \(s\):\s+([\d.]+)\s+\(min\s+([\d.]+),\s+max\s+([\d.]+)\)", out)
        avg_ms = round(float(lat_m.group(1)) * 1000.0, 3) if lat_m else 0.0
        min_ms = round(float(lat_m.group(2)) * 1000.0, 3) if lat_m else 0.0
        max_ms = round(float(lat_m.group(3)) * 1000.0, 3) if lat_m else 0.0
        stddev_ms = round(extract(r"Latency StdDev \(s\):\s+([\d.]+)") * 1000.0, 3)

        rc_line = re.search(r"Response codes:\s+(.+)", out)
        rcodes = {}
        if rc_line:
            for code, cnt in re.findall(r"([A-Z0-9_]+)\s+(\d+)", rc_line.group(1)):
                rcodes[code] = int(cnt)

        return {
            "tool": "dnsperf",
            "family": family_flag,
            "duration_s": duration_s,
            "clients": clients,
            "sent": extract(r"Queries sent:\s+(\d+)", int, 0),
            "completed": extract(r"Queries completed:\s+(\d+)", int, 0),
            "lost": extract(r"Queries lost:\s+(\d+)", int, 0),
            "qps": round(extract(r"Queries per second:\s+([\d.]+)"), 2),
            "latency_ms": {
                "min": min_ms,
                "avg": avg_ms,
                "max": max_ms,
                "stddev": stddev_ms,
            },
            "rcodes": rcodes,
        }
    finally:
        if os.path.exists(qfile):
            os.remove(qfile)


def run_dnsperf_median(
    host: str,
    port: int,
    pairs: list[tuple[str, str]],
    duration_s: int,
    clients: int,
    repeats: int = 3,
) -> dict | None:
    runs = []
    for _ in range(repeats):
        r = run_dnsperf(host, port, pairs, duration_s=duration_s, clients=clients)
        if r is None:
            return None
        runs.append(r)
        time.sleep(0.2)
    ordered = sorted(runs, key=lambda x: x["qps"])
    median_run = dict(ordered[len(ordered) // 2])
    median_run["all_runs_qps"] = [r["qps"] for r in runs]
    return median_run


class DNSServerProcess:
    def __init__(self, binary: str, args: list[str], startup_wait: float = 0.5):
        self.binary = binary
        self.args = args
        self.startup_wait = startup_wait
        self.proc = None

    def __enter__(self):
        cmd = [self.binary, *self.args]
        self.proc = subprocess.Popen(
            cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True
        )
        time.sleep(self.startup_wait)
        if self.proc.poll() is not None:
            out, err = self.proc.communicate()
            raise RuntimeError(
                f"dns_server exited early ({self.proc.returncode}):\nCMD: {' '.join(cmd)}\nOUT: {out}\nERR: {err}"
            )
        return self

    def __exit__(self, exc_type, exc, tb):
        if self.proc and self.proc.poll() is None:
            self.proc.send_signal(signal.SIGTERM)
            try:
                self.proc.wait(timeout=3.0)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        time.sleep(0.25)


def print_header(title: str):
    print(f"\n{'=' * 72}\n{title}\n{'=' * 72}")


def main():
    parser = argparse.ArgumentParser(description="Full Benchmark Suite for C++20 DNS Resolver")
    parser.add_argument("--binary", default="./build/bin/dns_server", help="Path to dns_server binary")
    parser.add_argument("--root-hints", default="config/named.root", help="Path to root hints file")
    parser.add_argument("--upstream", default="8.8.8.8", help="Default upstream IP (forwarding mode)")
    parser.add_argument("--port", type=int, default=5353, help="Listening UDP port")
    parser.add_argument("--output-dir", default="benchmark", help="Directory for JSON/CSV output")
    parser.add_argument("--threads-list", type=int, nargs="+", default=[1, 2, 4, 8])
    parser.add_argument("--quick", action="store_true", help="Shorter run for quick validation")
    args = parser.parse_args()

    if not os.path.isfile(args.binary):
        sys.exit(f"Binary not found: {args.binary}")
    if not os.path.isfile(args.root_hints):
        sys.exit(f"Root hints file not found: {args.root_hints}")

    out_dir = Path(args.output_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    warm_queries = 4000 if args.quick else 20000
    nocache_fwd_queries = 60 if args.quick else 200
    nocache_rec_queries = 20 if args.quick else 48
    dnsperf_duration = 3 if args.quick else 6
    dnsperf_repeats = 1 if args.quick else 3
    stampede_duration = 3 if args.quick else 6

    results = {
        "metadata": {
            "timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "hostname": platform.node(),
            "platform": platform.platform(),
            "cpu_count": os.cpu_count(),
            "binary": args.binary,
            "defaults": {
                "upstream": args.upstream,
                "root_hints": args.root_hints,
                "port": args.port,
            },
            "has_dnsperf": bool(shutil.which("dnsperf")),
            "quick_mode": args.quick,
        },
        "experiments": {},
    }
    summary_rows = []

    def add_summary(exp, name, mode, cache, threads, tool, qps, avg_ms, p50_ms, p95_ms, p99_ms, rcodes):
        summary_rows.append({
            "experiment": exp,
            "scenario": name,
            "mode": mode,
            "cache": cache,
            "threads": threads,
            "tool": tool,
            "qps": qps,
            "avg_ms": avg_ms,
            "p50_ms": p50_ms,
            "p95_ms": p95_ms,
            "p99_ms": p99_ms,
            "rcodes": json.dumps(rcodes),
        })

    # ------------------------------------------------------------------
    # 1. Forwarding vs Recursive (Cold / Warm / No-Cache)
    # ------------------------------------------------------------------
    print_header("1/7: Forwarding vs. Recursive (Cold Cache, Warm Cache, --no-cache)")
    exp1 = {}
    for mode in ("forwarding", "recursive"):
        base_args = [
            "--mode", mode,
            "--listen-address", "127.0.0.1",
            "--listen-port", str(args.port),
            "--threads", "4",
        ]
        if mode == "forwarding":
            base_args += ["--upstream", args.upstream]
        else:
            base_args += ["--root-hints", args.root_hints]

        with DNSServerProcess(args.binary, base_args):
            t0 = time.perf_counter()
            cold_raw = warmup_cache("127.0.0.1", args.port, COLD_TEST_DOMAINS, timeout=6.0)
            cold_elapsed = time.perf_counter() - t0
            cold_lats = [r["latency_ms"] for r in cold_raw if r["latency_ms"] is not None]
            cold_rc = Counter(r["rcode"] for r in cold_raw if r["latency_ms"] is not None)
            cold_to = sum(1 for r in cold_raw if r["rcode"] == "TIMEOUT")
            cold_err = len(cold_raw) - len(cold_lats) - cold_to
            cold_summary = summarize_latencies(cold_lats, cold_elapsed, cold_rc, len(cold_raw), cold_to, cold_err)
            cold_summary["per_domain"] = cold_raw

            # Warm тестът ползва само успешно кешираните NOERROR домейни
            warm_pairs = [(r["domain"], r["qtype"]) for r in cold_raw if r["rcode"] == "NOERROR"]
            if not warm_pairs:
                warm_pairs = COLD_TEST_DOMAINS[:4]
            warm_summary = run_python_load(
                "127.0.0.1", args.port, warm_pairs, clients=16, total_queries=warm_queries
            )
            warm_summary["warmed_domain_count"] = len(warm_pairs)

        print(f"  [{mode:10s} | COLD    ] avg={cold_summary['latency_ms']['avg']:7.2f} ms | p95={cold_summary['latency_ms']['p95']:7.2f} ms | RCODEs={cold_summary['rcodes']}")
        print(f"  [{mode:10s} | WARM    ] QPS={warm_summary['qps']:9.1f} | avg={warm_summary['latency_ms']['avg']:6.2f} ms | p95={warm_summary['latency_ms']['p95']:6.2f} ms | p99={warm_summary['latency_ms']['p99']:6.2f} ms | domains={len(warm_pairs)}")

        add_summary("exp1_modes", f"{mode}_cold", mode, "on", 4, "python", cold_summary["qps"], cold_summary["latency_ms"]["avg"], cold_summary["latency_ms"]["p50"], cold_summary["latency_ms"]["p95"], cold_summary["latency_ms"]["p99"], cold_summary["rcodes"])
        add_summary("exp1_modes", f"{mode}_warm", mode, "on", 4, "python", warm_summary["qps"], warm_summary["latency_ms"]["avg"], warm_summary["latency_ms"]["p50"], warm_summary["latency_ms"]["p95"], warm_summary["latency_ms"]["p99"], warm_summary["rcodes"])

        with DNSServerProcess(args.binary, base_args + ["--no-cache"]):
            q_cnt = nocache_fwd_queries if mode == "forwarding" else nocache_rec_queries
            c_cnt = 8 if mode == "forwarding" else 4
            nocache_summary = run_python_load(
                "127.0.0.1", args.port, warm_pairs, clients=c_cnt, total_queries=q_cnt, timeout=6.0
            )

        print(f"  [{mode:10s} | NO-CACHE] QPS={nocache_summary['qps']:9.1f} | avg={nocache_summary['latency_ms']['avg']:6.2f} ms | p95={nocache_summary['latency_ms']['p95']:6.2f} ms | RCODEs={nocache_summary['rcodes']}")
        add_summary("exp1_modes", f"{mode}_nocache", mode, "off", 4, "python", nocache_summary["qps"], nocache_summary["latency_ms"]["avg"], nocache_summary["latency_ms"]["p50"], nocache_summary["latency_ms"]["p95"], nocache_summary["latency_ms"]["p99"], nocache_summary["rcodes"])

        exp1[mode] = {"cold": cold_summary, "warm": warm_summary, "no_cache": nocache_summary}
    results["experiments"]["exp1_modes_and_cache"] = exp1

    # ------------------------------------------------------------------
    # 2. Thread Scaling (dnsperf median of 3 runs with warmup)
    # ------------------------------------------------------------------
    print_header(f"2/7: ThreadPool Scaling (--threads) with Warm Cache (median of {dnsperf_repeats} runs)")
    exp2 = {}
    for mode in ("forwarding", "recursive"):
        exp2[mode] = {}
        for t_cnt in args.threads_list:
            srv_args = [
                "--mode", mode,
                "--listen-address", "127.0.0.1",
                "--listen-port", str(args.port),
                "--threads", str(t_cnt),
            ]
            srv_args += ["--upstream", args.upstream] if mode == "forwarding" else ["--root-hints", args.root_hints]

            with DNSServerProcess(args.binary, srv_args):
                warmup_cache("127.0.0.1", args.port, COLD_TEST_DOMAINS[:4], timeout=6.0)
                if shutil.which("dnsperf"):
                    res = run_dnsperf_median(
                        "127.0.0.1",
                        args.port,
                        COLD_TEST_DOMAINS[:4],
                        duration_s=dnsperf_duration,
                        clients=32,
                        repeats=dnsperf_repeats,
                    )
                    print(f"  [{mode:10s} | threads={t_cnt}] dnsperf: {res['qps']:9.1f} QPS (runs={res['all_runs_qps']}) | avg={res['latency_ms']['avg']:.3f} ms | lost={res['lost']}")
                    add_summary("exp2_threads", f"{mode}_t{t_cnt}", mode, "on", t_cnt, "dnsperf", res["qps"], res["latency_ms"]["avg"], "", "", "", res["rcodes"])
                else:
                    res = run_python_load("127.0.0.1", args.port, COLD_TEST_DOMAINS[:4], clients=16, total_queries=warm_queries)
                    print(f"  [{mode:10s} | threads={t_cnt}] python:  {res['qps']:9.1f} QPS | avg={res['latency_ms']['avg']:.3f} ms")
                    add_summary("exp2_threads", f"{mode}_t{t_cnt}", mode, "on", t_cnt, "python", res["qps"], res["latency_ms"]["avg"], res["latency_ms"]["p50"], res["latency_ms"]["p95"], res["latency_ms"]["p99"], res["rcodes"])
                exp2[mode][str(t_cnt)] = res
    results["experiments"]["exp2_thread_scaling"] = exp2

    # ------------------------------------------------------------------
    # 3. Concurrency Sweep (Latency Percentiles p50/p95/p99)
    # ------------------------------------------------------------------
    print_header("3/7: Concurrency Sweep (1 -> 64 clients, --threads 4, Warm Cache)")
    exp3 = {}
    client_counts = [1, 4, 8, 16, 32, 64]
    srv_args = [
        "--mode", "recursive",
        "--root-hints", args.root_hints,
        "--listen-address", "127.0.0.1",
        "--listen-port", str(args.port),
        "--threads", "4",
    ]
    with DNSServerProcess(args.binary, srv_args):
        warmup_cache("127.0.0.1", args.port, COLD_TEST_DOMAINS[:4], timeout=6.0)
        for c_cnt in client_counts:
            q_total = 3000 if args.quick else 12000
            res = run_python_load("127.0.0.1", args.port, COLD_TEST_DOMAINS[:4], clients=c_cnt, total_queries=q_total)
            exp3[str(c_cnt)] = res
            print(f"  [clients={c_cnt:2d}] QPS={res['qps']:8.1f} | p50={res['latency_ms']['p50']:5.2f} ms | p95={res['latency_ms']['p95']:5.2f} ms | p99={res['latency_ms']['p99']:5.2f} ms")
            add_summary("exp3_concurrency", f"clients_{c_cnt}", "recursive", "on", 4, "python", res["qps"], res["latency_ms"]["avg"], res["latency_ms"]["p50"], res["latency_ms"]["p95"], res["latency_ms"]["p99"], res["rcodes"])
    results["experiments"]["exp3_concurrency_sweep"] = exp3

    # ------------------------------------------------------------------
    # 4. Record Types in Recursive Mode (Cold vs Warm)
    # ------------------------------------------------------------------
    print_header("4/7: DNS Record Types in Recursive Mode (Cold vs. Warm)")
    exp4 = {}
    with DNSServerProcess(args.binary, srv_args):
        for domain, qtype in RECORD_TYPE_SAMPLES:
            cold_ms, cold_rc, cold_an = send_single_query("127.0.0.1", args.port, domain, qtype, txid=42, timeout=6.0)
            warm_res = run_python_load("127.0.0.1", args.port, [(domain, qtype)], clients=4, total_queries=400 if args.quick else 1000)
            key = f"{qtype}_{domain}"
            exp4[key] = {
                "domain": domain,
                "qtype": qtype,
                "cold_ms": round(cold_ms, 3) if cold_ms is not None else None,
                "cold_rcode": cold_rc,
                "cold_answers": cold_an,
                "warm": warm_res,
            }
            c_str = f"{cold_ms:6.2f} ms" if cold_ms is not None else "TIMEOUT"
            print(f"  [{qtype:5s} | {domain:18s}] Cold={c_str} ({cold_rc}, ans={cold_an}) | Warm avg={warm_res['latency_ms']['avg']:5.2f} ms | QPS={warm_res['qps']:8.1f}")
            add_summary("exp4_qtypes", key, "recursive", "on", 4, "python", warm_res["qps"], warm_res["latency_ms"]["avg"], warm_res["latency_ms"]["p50"], warm_res["latency_ms"]["p95"], warm_res["latency_ms"]["p99"], warm_res["rcodes"])
    results["experiments"]["exp4_record_types"] = exp4

    # ------------------------------------------------------------------
    # 5. Negative Caching (NXDOMAIN & NODATA)
    # ------------------------------------------------------------------
    print_header("5/7: Negative Caching (NXDOMAIN & NODATA — Cache ON vs. --no-cache)")
    exp5 = {}
    for mode in ("forwarding", "recursive"):
        exp5[mode] = {}
        base_args = [
            "--mode", mode,
            "--listen-address", "127.0.0.1",
            "--listen-port", str(args.port),
            "--threads", "4",
        ]
        base_args += ["--upstream", args.upstream] if mode == "forwarding" else ["--root-hints", args.root_hints]

        for neg_kind, pairs in NEGATIVE_SAMPLES.items():
            with DNSServerProcess(args.binary, base_args):
                w_info = warmup_cache("127.0.0.1", args.port, pairs, timeout=6.0)
                cached_res = run_python_load("127.0.0.1", args.port, pairs, clients=8, total_queries=3000 if args.quick else 10000)
            with DNSServerProcess(args.binary, base_args + ["--no-cache"]):
                q_cnt = 40 if mode == "forwarding" else 16
                uncached_res = run_python_load("127.0.0.1", args.port, pairs, clients=4, total_queries=q_cnt, timeout=6.0)

            exp5[mode][neg_kind] = {"warmup_check": w_info, "cached": cached_res, "no_cache": uncached_res}
            print(f"  [{mode:10s} | {neg_kind:8s} | CACHED  ] QPS={cached_res['qps']:8.1f} | avg={cached_res['latency_ms']['avg']:6.2f} ms | RCODEs={cached_res['rcodes']} | nodata={cached_res['nodata_responses']}")
            print(f"  [{mode:10s} | {neg_kind:8s} | NO-CACHE] QPS={uncached_res['qps']:8.1f} | avg={uncached_res['latency_ms']['avg']:6.2f} ms | RCODEs={uncached_res['rcodes']} | nodata={uncached_res['nodata_responses']}")
            add_summary("exp5_negative", f"{mode}_{neg_kind}_cached", mode, "on", 4, "python", cached_res["qps"], cached_res["latency_ms"]["avg"], cached_res["latency_ms"]["p50"], cached_res["latency_ms"]["p95"], cached_res["latency_ms"]["p99"], cached_res["rcodes"])
            add_summary("exp5_negative", f"{mode}_{neg_kind}_nocache", mode, "off", 4, "python", uncached_res["qps"], uncached_res["latency_ms"]["avg"], uncached_res["latency_ms"]["p50"], uncached_res["latency_ms"]["p95"], uncached_res["latency_ms"]["p99"], uncached_res["rcodes"])
    results["experiments"]["exp5_negative_caching"] = exp5

    # ------------------------------------------------------------------
    # 6. IPv4 vs. IPv6 Dual-Stack (--listen-address ::)
    # ------------------------------------------------------------------
    print_header("6/7: IPv4 (127.0.0.1) vs. IPv6 (::1) on Dual-Stack Socket (::)")
    exp6 = {}
    dual_args = [
        "--mode", "forwarding",
        "--upstream", args.upstream,
        "--listen-address", "::",
        "--listen-port", str(args.port),
        "--threads", "4",
    ]
    with DNSServerProcess(args.binary, dual_args):
        warmup_cache("127.0.0.1", args.port, COLD_TEST_DOMAINS[:4], timeout=6.0)
        for label, host in (("ipv4", "127.0.0.1"), ("ipv6", "::1")):
            py_res = run_python_load(host, args.port, COLD_TEST_DOMAINS[:4], clients=16, total_queries=warm_queries)
            dp_res = run_dnsperf_median(
                host, args.port, COLD_TEST_DOMAINS[:4], duration_s=dnsperf_duration, clients=32, repeats=dnsperf_repeats
            )
            exp6[label] = {"python": py_res, "dnsperf": dp_res}
            dp_str = f" | dnsperf={dp_res['qps']:9.1f} QPS" if dp_res else ""
            print(f"  [{label:4s} ({host:9s})] python={py_res['qps']:8.1f} QPS (p50={py_res['latency_ms']['p50']:.2f} ms, p99={py_res['latency_ms']['p99']:.2f} ms){dp_str}")
            add_summary("exp6_dualstack", f"{label}_python", "forwarding", "on", 4, "python", py_res["qps"], py_res["latency_ms"]["avg"], py_res["latency_ms"]["p50"], py_res["latency_ms"]["p95"], py_res["latency_ms"]["p99"], py_res["rcodes"])
            if dp_res:
                add_summary("exp6_dualstack", f"{label}_dnsperf", "forwarding", "on", 4, "dnsperf", dp_res["qps"], dp_res["latency_ms"]["avg"], "", "", "", dp_res["rcodes"])
    results["experiments"]["exp6_ipv4_vs_ipv6"] = exp6

    # ------------------------------------------------------------------
    # 7. Cache Stampede Analysis (dnsperf cold burst vs warm burst)
    # ------------------------------------------------------------------
    if shutil.which("dnsperf"):
        print_header("7/7: Cache Stampede Analysis (Recursive Cold Burst vs. Warm Burst)")
        exp7 = {}
        stampede_pairs = [("example.com", "A"), ("google.com", "AAAA"), ("cloudflare.com", "A"), ("wikipedia.org", "MX")]
        rec_args = [
            "--mode", "recursive",
            "--root-hints", args.root_hints,
            "--listen-address", "127.0.0.1",
            "--listen-port", str(args.port),
            "--threads", "4",
        ]

        with DNSServerProcess(args.binary, rec_args):
            exp7["cold_burst"] = run_dnsperf("127.0.0.1", args.port, stampede_pairs, duration_s=stampede_duration, clients=32)
        with DNSServerProcess(args.binary, rec_args):
            warmup_cache("127.0.0.1", args.port, stampede_pairs, timeout=6.0)
            exp7["warm_burst"] = run_dnsperf("127.0.0.1", args.port, stampede_pairs, duration_s=stampede_duration, clients=32)

        for k in ("cold_burst", "warm_burst"):
            r = exp7[k]
            print(f"  [{k:10s}] QPS={r['qps']:9.1f} | lost={r['lost']:3d} | max_lat={r['latency_ms']['max']:7.2f} ms | RCODEs={r['rcodes']}")
            add_summary("exp7_stampede", k, "recursive", "on", 4, "dnsperf", r["qps"], r["latency_ms"]["avg"], "", "", "", r["rcodes"])
        results["experiments"]["exp7_cache_stampede"] = exp7

    json_path = out_dir / "results.json"
    csv_path = out_dir / "results_summary.csv"
    with open(json_path, "w", encoding="utf-8") as jf:
        json.dump(results, jf, indent=2, ensure_ascii=False)
    with open(csv_path, "w", newline="", encoding="utf-8") as cf:
        writer = csv.DictWriter(cf, fieldnames=list(summary_rows[0].keys()))
        writer.writeheader()
        writer.writerows(summary_rows)

    print(f"\nReady! Results are saved in:\n  - {json_path}\n  - {csv_path}")


if __name__ == "__main__":
    main()