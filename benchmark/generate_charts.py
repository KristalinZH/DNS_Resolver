#!/usr/bin/env python3
"""
Генерира всички 7 benchmark графики от benchmark/results.json в docs/charts/.
Употреба:
python3 benchmark/generate_charts.py --input benchmark/results.json --output-dir docs/charts
"""
import argparse
import json
from pathlib import Path
import numpy as np
import matplotlib.pyplot as plt

C_BLUE = "#2563EB"
C_PURPLE = "#7C3AED"
C_ORANGE = "#EA580C"
C_GREEN = "#059669"
C_RED = "#DC2626"
C_TEAL = "#0D9488"
C_SLATE = "#475569"


def configure_style():
    plt.rcParams.update({
        "font.family": "DejaVu Sans",
        "font.size": 10.5,
        "axes.titlesize": 12.2,
        "axes.titleweight": "bold",
        "axes.labelsize": 10.5,
        "axes.edgecolor": "#CBD5E1",
        "axes.linewidth": 0.9,
        "xtick.color": "#334155",
        "ytick.color": "#334155",
        "text.color": "#0F172A",
        "figure.facecolor": "white",
        "axes.facecolor": "#F8FAFC",
        "grid.color": "#E2E8F0",
        "grid.linestyle": "--",
        "grid.linewidth": 0.7,
        "legend.frameon": True,
        "legend.facecolor": "white",
        "legend.edgecolor": "#CBD5E1",
    })


def style_ax(ax, grid_axis="y"):
    ax.grid(True, axis=grid_axis, zorder=0)
    ax.set_axisbelow(True)
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)


def generate_all(data: dict, out_dir: Path):
    out_dir.mkdir(parents=True, exist_ok=True)
    configure_style()

    # 1. Forwarding vs Recursive & Cache
    e1 = data["experiments"]["exp1_modes_and_cache"]
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14, 5.6), gridspec_kw={"width_ratios": [1.05, 1.15]})
    modes = ["Forwarding\n(upstream 8.8.8.8)", "Recursive\n(от Root Hints)"]
    cold_vals = [e1["forwarding"]["cold"]["latency_ms"]["avg"], e1["recursive"]["cold"]["latency_ms"]["avg"]]
    nc_vals = [e1["forwarding"]["no_cache"]["latency_ms"]["avg"], e1["recursive"]["no_cache"]["latency_ms"]["avg"]]
    warm_vals = [e1["forwarding"]["warm"]["latency_ms"]["avg"], e1["recursive"]["warm"]["latency_ms"]["avg"]]

    x = np.arange(len(modes))
    w = 0.25
    b1 = ax1.bar(x - w, cold_vals, w, label="Cold (първа заявка)", color=C_ORANGE, zorder=3)
    b2 = ax1.bar(x, nc_vals, w, label="Без кеш (--no-cache)", color=C_RED, zorder=3)
    b3 = ax1.bar(x + w, warm_vals, w, label="Warm (кеширано)", color=C_GREEN, zorder=3)
    ax1.set_yscale("log")
    ax1.set_ylim(0.5, 2500)
    ax1.set_xticks(x)
    ax1.set_xticklabels(modes, fontweight="bold")
    ax1.set_ylabel("Средна латентност (ms) — логаритмична скала")
    ax1.set_title("Средна латентност по режим и кеш")
    style_ax(ax1, "y")
    ax1.legend(loc="upper left", fontsize=9.5)

    for bars in (b1, b2, b3):
        for bar in bars:
            h = bar.get_height()
            lbl = f"{h:.2f}" if h < 10 else f"{h:.1f}"
            ax1.text(bar.get_x() + bar.get_width() / 2, h * 1.15, f"{lbl} ms",
                     ha="center", va="bottom", fontsize=8.8, fontweight="bold")

    for idx, (c_v, w_v) in enumerate(zip(cold_vals, warm_vals)):
        sp = c_v / w_v
        ax1.annotate(
            f"Ускорение\n{sp:.0f}×",
            xy=(idx + w, w_v * 1.5),
            xytext=(idx + 0.16, 12 if idx == 0 else 45),
            ha="center", fontsize=9, fontweight="bold", color=C_GREEN,
            bbox=dict(boxstyle="round,pad=0.3", fc="#ECFDF5", ec=C_GREEN, lw=1),
            arrowprops=dict(arrowstyle="->", color=C_GREEN, lw=1.2),
        )

    fwd_dom = {d["domain"]: d["latency_ms"] for d in e1["forwarding"]["cold"]["per_domain"]}
    rec_dom = {d["domain"]: d["latency_ms"] for d in e1["recursive"]["cold"]["per_domain"]}
    domains_sorted = sorted(rec_dom.keys(), key=lambda d: rec_dom[d])
    y = np.arange(len(domains_sorted))
    h_bar = 0.36
    ax2.barh(y - h_bar / 2, [fwd_dom[d] for d in domains_sorted], h_bar,
             label="Forwarding (Cold)", color=C_BLUE, zorder=3)
    ax2.barh(y + h_bar / 2, [rec_dom[d] for d in domains_sorted], h_bar,
             label="Recursive (Cold)", color=C_PURPLE, zorder=3)
    ax2.set_yticks(y)
    ax2.set_yticklabels(domains_sorted, fontsize=9.8)
    ax2.set_xlabel("Студена латентност (ms)")
    ax2.set_title("Студена резолюция по домейни (A записи)")
    ax2.set_xlim(0, max(rec_dom.values()) * 1.18)
    style_ax(ax2, "x")
    ax2.legend(loc="lower right", fontsize=9.5)
    for i, d in enumerate(domains_sorted):
        ax2.text(fwd_dom[d] + 15, i - h_bar / 2, f"{fwd_dom[d]:.0f} ms",
                 va="center", fontsize=8.2, color=C_BLUE)
        ax2.text(rec_dom[d] + 15, i + h_bar / 2, f"{rec_dom[d]:.0f} ms",
                 va="center", fontsize=8.2, color=C_PURPLE, fontweight="bold")
    fig.suptitle("Експеримент 1: Forwarding vs. Recursive и влияние на DNSCache (4 нишки)",
                 fontsize=13.5, fontweight="bold", y=0.99)
    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(out_dir / "01_modes_and_cache.png", dpi=180)
    plt.close(fig)

    # 2. ThreadPool Scaling
    e2 = data["experiments"]["exp2_thread_scaling"]
    threads = sorted(e2["forwarding"].keys(), key=int)
    x = np.arange(len(threads))
    fwd_qps = [e2["forwarding"][t]["qps"] / 1000.0 for t in threads]
    rec_qps = [e2["recursive"][t]["qps"] / 1000.0 for t in threads]
    fwd_err_low = [(e2["forwarding"][t]["qps"] - min(e2["forwarding"][t].get("all_runs_qps", [e2["forwarding"][t]["qps"]]))) / 1000.0 for t in threads]
    fwd_err_high = [(max(e2["forwarding"][t].get("all_runs_qps", [e2["forwarding"][t]["qps"]])) - e2["forwarding"][t]["qps"]) / 1000.0 for t in threads]
    rec_err_low = [(e2["recursive"][t]["qps"] - min(e2["recursive"][t].get("all_runs_qps", [e2["recursive"][t]["qps"]]))) / 1000.0 for t in threads]
    rec_err_high = [(max(e2["recursive"][t].get("all_runs_qps", [e2["recursive"][t]["qps"]])) - e2["recursive"][t]["qps"]) / 1000.0 for t in threads]
    fwd_lat = [e2["forwarding"][t]["latency_ms"]["avg"] for t in threads]
    rec_lat = [e2["recursive"][t]["latency_ms"]["avg"] for t in threads]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14.2, 5.6))
    w = 0.35
    ax1.bar(x - w / 2, fwd_qps, w, yerr=[fwd_err_low, fwd_err_high], capsize=4,
            error_kw=dict(ecolor="#1E3A8A", lw=1.3),
            label="Forwarding (медиана + min/max)", color=C_BLUE, zorder=3)
    ax1.bar(x + w / 2, rec_qps, w, yerr=[rec_err_low, rec_err_high], capsize=4,
            error_kw=dict(ecolor="#4C1D95", lw=1.3),
            label="Recursive (медиана + min/max)", color=C_PURPLE, zorder=3)
    ax1.set_xticks(x)
    ax1.set_xticklabels([f"{t} ниш." if t == "1" else f"{t} нишки" for t in threads], fontweight="bold")
    ax1.set_ylabel("Пропускателна способност (хил. QPS)")
    ax1.set_title("Мащабиране по QPS (dnsperf, 32 клиента, 0% загуби)")
    ax1.set_ylim(0, max(
        max(fq + fh for fq, fh in zip(fwd_qps, fwd_err_high)),
        max(rq + rh for rq, rh in zip(rec_qps, rec_err_high))
    ) * 1.22)
    style_ax(ax1, "y")
    ax1.legend(loc="upper left", fontsize=9.2)
    for i, (fq, rq) in enumerate(zip(fwd_qps, rec_qps)):
        top_f = fq + fwd_err_high[i]
        top_r = rq + rec_err_high[i]
        if fwd_err_high[i] > 20:
            ax1.text(i - w / 2, fq - 9, f"{fq:.1f}k", ha="center", va="center",
                     fontsize=8.8, fontweight="bold", color="white", zorder=5)
            ax1.text(i - w / 2, top_f + 2.5, f"max {top_f:.1f}k", ha="center", va="bottom",
                     fontsize=8.2, fontweight="bold", color="#1E3A8A")
        else:
            ax1.text(i - w / 2, top_f + 2.5, f"{fq:.1f}k", ha="center", va="bottom",
                     fontsize=8.8, fontweight="bold", color=C_BLUE)
        ax1.text(i + w / 2, top_r + 2.5, f"{rq:.1f}k", ha="center", va="bottom",
                 fontsize=8.8, fontweight="bold", color=C_PURPLE)

    ax2.plot(x, fwd_lat, marker="o", linewidth=2.5, markersize=8, color=C_BLUE,
             label="Forwarding (avg ms)", zorder=3)
    ax2.plot(x, rec_lat, marker="s", linewidth=2.5, markersize=8, color=C_PURPLE,
             label="Recursive (avg ms)", zorder=3)
    ax2.set_xticks(x)
    ax2.set_xticklabels([f"{t} ниш." if t == "1" else f"{t} нишки" for t in threads], fontweight="bold")
    ax2.set_ylabel("Средна латентност (ms)")
    ax2.set_title("Средна латентност спрямо броя worker нишки")
    ax2.set_ylim(0, max(max(fwd_lat), max(rec_lat)) * 1.2)
    style_ax(ax2, "y")
    ax2.legend(loc="upper right", fontsize=9.5)
    for i, (fl, rl) in enumerate(zip(fwd_lat, rec_lat)):
        ax2.text(i, fl - 0.20 if fl <= rl else fl + 0.14, f"{fl:.2f} ms",
                 ha="center", fontsize=9, fontweight="bold", color=C_BLUE)
        ax2.text(i, rl + 0.14 if rl >= fl else rl - 0.20, f"{rl:.2f} ms",
                 ha="center", fontsize=9, fontweight="bold", color=C_PURPLE)
    fig.suptitle("Експеримент 2: ThreadPool мащабиране (--threads 1, 2, 4, 8 | топъл кеш)",
                 fontsize=13.5, fontweight="bold", y=0.99)
    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(out_dir / "02_thread_scaling.png", dpi=180)
    plt.close(fig)

    # 3. Concurrency Sweep
    e3 = data["experiments"]["exp3_concurrency_sweep"]
    clients = sorted([int(k) for k in e3.keys()])
    x = np.arange(len(clients))
    qps_c = [e3[str(c)]["qps"] / 1000.0 for c in clients]
    p50_c = [e3[str(c)]["latency_ms"]["p50"] for c in clients]
    p95_c = [e3[str(c)]["latency_ms"]["p95"] for c in clients]
    p99_c = [e3[str(c)]["latency_ms"]["p99"] for c in clients]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14, 5.2))
    bars = ax1.bar(x, qps_c, width=0.55,
                   color=[C_TEAL if c != 4 else C_BLUE for c in clients], zorder=3)
    ax1.set_xticks(x)
    ax1.set_xticklabels([str(c) for c in clients], fontweight="bold")
    ax1.set_xlabel("Паралелни клиенти")
    ax1.set_ylabel("Пропускателна способност (хил. QPS)")
    ax1.set_title("Throughput при 1 → 64 клиенти")
    ax1.set_ylim(0, max(qps_c) * 1.2)
    style_ax(ax1, "y")
    for bar, val in zip(bars, qps_c):
        ax1.text(bar.get_x() + bar.get_width() / 2, val + 0.5, f"{val:.1f}k",
                 ha="center", va="bottom", fontsize=9.2, fontweight="bold")

    ax2.plot(x, p50_c, marker="o", lw=2.3, color=C_GREEN, label="p50 (медиана)", zorder=3)
    ax2.plot(x, p95_c, marker="s", lw=2.3, color=C_ORANGE, label="p95", zorder=3)
    ax2.plot(x, p99_c, marker="^", lw=2.3, color=C_RED, label="p99", zorder=3)
    ax2.fill_between(x, p50_c, p99_c, color=C_ORANGE, alpha=0.10, zorder=2)
    ax2.set_xticks(x)
    ax2.set_xticklabels([str(c) for c in clients], fontweight="bold")
    ax2.set_xlabel("Паралелни клиенти")
    ax2.set_ylabel("Латентност (ms)")
    ax2.set_title("Перцентили на латентността (p50 / p95 / p99)")
    ax2.set_ylim(0, max(p99_c) * 1.15)
    style_ax(ax2, "y")
    ax2.legend(loc="upper left", fontsize=9.5)
    for i in range(len(clients)):
        ax2.text(i, p99_c[i] + 0.35, f"{p99_c[i]:.2f}",
                 ha="center", fontsize=8.5, color=C_RED, fontweight="bold")
        if i >= 2:
            ax2.text(i, p50_c[i] - 0.55, f"{p50_c[i]:.2f}",
                     ha="center", fontsize=8.2, color=C_GREEN)
    fig.suptitle("Експеримент 3: Натоварване и Tail Latency при нарастваща конкурентност (Recursive, 4 нишки)",
                 fontsize=13.5, fontweight="bold", y=0.99)
    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(out_dir / "03_concurrency_tail_latency.png", dpi=180)
    plt.close(fig)

    # 4. Record Types
    e4 = data["experiments"]["exp4_record_types"]
    order_keys = sorted(e4.keys(), key=lambda k: e4[k]["cold_ms"] or 0)
    labels_rt = [f"{e4[k]['qtype']}\n({e4[k]['domain']})" for k in order_keys]
    cold_rt = [e4[k]["cold_ms"] for k in order_keys]
    warm_rt = [e4[k]["warm"]["latency_ms"]["avg"] for k in order_keys]
    qps_rt = [e4[k]["warm"]["qps"] / 1000.0 for k in order_keys]
    ans_rt = [e4[k]["cold_answers"] for k in order_keys]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14.2, 5.9),
                                   gridspec_kw={"width_ratios": [1.22, 0.95]})
    y = np.arange(len(order_keys))
    h = 0.36
    ax1.barh(y + h / 2, cold_rt, h, label="Cold (итеративна резолюция)",
             color=C_PURPLE, zorder=3)
    ax1.barh(y - h / 2, warm_rt, h, label="Warm (от DNSCache)",
             color=C_GREEN, zorder=3)
    ax1.set_xscale("log")
    ax1.set_xlim(0.08, 7000)
    ax1.set_yticks(y)
    ax1.set_yticklabels(labels_rt, fontsize=9.5, fontweight="bold")
    ax1.set_xlabel("Латентност (ms) — логаритмична скала")
    ax1.set_title("Cold vs. Warm латентност по тип запис")
    style_ax(ax1, "x")
    ax1.legend(loc="upper center", bbox_to_anchor=(0.5, -0.15), ncol=2, fontsize=9.2)
    for i, (cv, wv) in enumerate(zip(cold_rt, warm_rt)):
        sp = cv / wv
        ax1.text(cv * 1.15, i + h / 2, f"{cv:.1f} ms ({sp:.0f}×)",
                 va="center", fontsize=8.7, fontweight="bold", color=C_PURPLE)
        ax1.text(wv * 1.15, i - h / 2, f"{wv:.2f} ms",
                 va="center", fontsize=8.7, fontweight="bold", color=C_GREEN)

    ax2.barh(y, qps_rt, height=0.52, color=C_BLUE, zorder=3)
    ax2.set_yticks(y)
    ax2.set_yticklabels([f"{e4[k]['qtype']} ({ans_rt[i]} отг.)"
                         for i, k in enumerate(order_keys)], fontsize=9.5)
    ax2.set_xlabel("Пропускателна способност при топъл кеш (хил. QPS)")
    ax2.set_title("Warm QPS по тип запис (4 клиента)")
    ax2.set_xlim(0, max(qps_rt) * 1.25)
    style_ax(ax2, "x")
    for i, qv in enumerate(qps_rt):
        ax2.text(qv + 0.45, i, f"{qv:.1f}k QPS",
                 va="center", fontsize=9, fontweight="bold", color=C_BLUE)
    fig.suptitle("Експеримент 4: Производителност по типове DNS записи в Recursive режим",
                 fontsize=13.5, fontweight="bold", y=0.98)
    fig.tight_layout(rect=[0, 0.04, 1, 0.93])
    fig.savefig(out_dir / "04_record_types_recursive.png", dpi=180)
    plt.close(fig)

    # 5. Negative Caching
    e5 = data["experiments"]["exp5_negative_caching"]
    scenarios_neg = [
        ("Forwarding\nNXDOMAIN", e5["forwarding"]["nxdomain"]),
        ("Forwarding\nNODATA", e5["forwarding"]["nodata"]),
        ("Recursive\nNXDOMAIN", e5["recursive"]["nxdomain"]),
        ("Recursive\nNODATA", e5["recursive"]["nodata"]),
    ]
    x = np.arange(len(scenarios_neg))
    nc_lat = [s[1]["no_cache"]["latency_ms"]["avg"] for s in scenarios_neg]
    c_lat = [s[1]["cached"]["latency_ms"]["avg"] for s in scenarios_neg]
    nc_qps = [s[1]["no_cache"]["qps"] for s in scenarios_neg]
    c_qps = [s[1]["cached"]["qps"] for s in scenarios_neg]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14, 5.5))
    w = 0.35
    ax1.bar(x - w / 2, nc_lat, w, label="Без кеш (--no-cache)", color=C_RED, zorder=3)
    ax1.bar(x + w / 2, c_lat, w, label="Негативен кеш (SOA TTL)", color=C_GREEN, zorder=3)
    ax1.set_yscale("log")
    ax1.set_ylim(0.2, 1600)
    ax1.set_xticks(x)
    ax1.set_xticklabels([s[0] for s in scenarios_neg], fontweight="bold")
    ax1.set_ylabel("Средна латентност (ms) — логаритмична скала")
    ax1.set_title("Спад на латентността при негативно кеширане")
    style_ax(ax1, "y")
    ax1.legend(loc="upper left", fontsize=9.2)
    for i, (nl, cl) in enumerate(zip(nc_lat, c_lat)):
        ax1.text(i - w / 2, nl * 1.15, f"{nl:.1f} ms", ha="center", va="bottom",
                 fontsize=8.5, fontweight="bold", color=C_RED)
        ax1.text(i + w / 2, cl * 1.18, f"{cl:.2f} ms\n({nl / cl:.0f}×)",
                 ha="center", va="bottom", fontsize=8.4, fontweight="bold", color=C_GREEN)

    ax2.bar(x - w / 2, nc_qps, w, label="Без кеш (--no-cache)", color=C_ORANGE, zorder=3)
    ax2.bar(x + w / 2, c_qps, w, label="Негативен кеш (DNSCache)", color=C_TEAL, zorder=3)
    ax2.set_yscale("log")
    ax2.set_ylim(5, 300000)
    ax2.set_xticks(x)
    ax2.set_xticklabels([s[0] for s in scenarios_neg], fontweight="bold")
    ax2.set_ylabel("Пропускателна способност (QPS) — логаритмична скала")
    ax2.set_title("Увеличение на QPS при 10,000 негативни заявки")
    style_ax(ax2, "y")
    ax2.legend(loc="upper left", fontsize=9.2)
    for i, (nq, cq) in enumerate(zip(nc_qps, c_qps)):
        ax2.text(i - w / 2, nq * 1.22, f"{nq:.1f}", ha="center", va="bottom",
                 fontsize=8.5, fontweight="bold", color=C_ORANGE)
        ax2.text(i + w / 2, cq * 1.20, f"{cq / 1000:.1f}k\n(+{cq / nq:.0f}×)",
                 ha="center", va="bottom", fontsize=8.4, fontweight="bold", color=C_TEAL)
    fig.suptitle("Експеримент 5: Негативно кеширане (NXDOMAIN и NODATA) — Forwarding vs. Recursive",
                 fontsize=13.5, fontweight="bold", y=0.99)
    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(out_dir / "05_negative_caching.png", dpi=180)
    plt.close(fig)

    # 6. Dual-Stack IPv4 vs IPv6 (Python only; skips failed dnsperf IPv6)
    e6 = data["experiments"]["exp6_ipv4_vs_ipv6"]
    v4, v6 = e6["ipv4"]["python"], e6["ipv6"]["python"]
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(13.5, 5.1),
                                   gridspec_kw={"width_ratios": [0.85, 1.35]})
    bars = ax1.bar([0, 1], [v4["qps"], v6["qps"]], width=0.46,
                   color=[C_BLUE, C_PURPLE], zorder=3)
    ax1.set_xticks([0, 1])
    ax1.set_xticklabels(["IPv4\n(127.0.0.1)", "IPv6\n(::1)"], fontweight="bold", fontsize=10.5)
    ax1.set_ylabel("Пропускателна способност (QPS)")
    ax1.set_title("Throughput на Dual-Stack сокет (::)")
    ax1.set_ylim(0, max(v4["qps"], v6["qps"]) * 1.22)
    style_ax(ax1, "y")
    for bar, val in zip(bars, [v4["qps"], v6["qps"]]):
        ax1.text(bar.get_x() + bar.get_width() / 2, val + 300,
                 f"{val:,.0f} QPS\n(20k / 20k OK)", ha="center", va="bottom",
                 fontsize=9.5, fontweight="bold")
    diff_pct = (v6["qps"] - v4["qps"]) / v4["qps"] * 100
    ax1.text(0.5, max(v4["qps"], v6["qps"]) * 0.47,
             f"Разлика: {diff_pct:+.2f}%\n(практически идентично)",
             ha="center", va="center", fontsize=9.3, fontweight="bold",
             bbox=dict(boxstyle="round,pad=0.4", fc="white", ec="#94A3B8", lw=1))

    metrics = ["min", "p50", "avg", "p95", "p99", "max"]
    v4_m = [v4["latency_ms"][m] for m in metrics]
    v6_m = [v6["latency_ms"][m] for m in metrics]
    xm = np.arange(len(metrics))
    w = 0.36
    ax2.bar(xm - w / 2, v4_m, w, label="IPv4 (127.0.0.1)", color=C_BLUE, zorder=3)
    ax2.bar(xm + w / 2, v6_m, w, label="IPv6 (::1)", color=C_PURPLE, zorder=3)
    ax2.set_xticks(xm)
    ax2.set_xticklabels(metrics, fontweight="bold")
    ax2.set_ylabel("Латентност (ms)")
    ax2.set_title("Разпределение на латентността (16 клиента, 20,000 заявки)")
    ax2.set_ylim(0, max(max(v4_m), max(v6_m)) * 1.18)
    style_ax(ax2, "y")
    ax2.legend(loc="upper left", fontsize=9.5)
    for i, (a, b) in enumerate(zip(v4_m, v6_m)):
        ax2.text(i - w / 2, a + 0.12, f"{a:.2f}", ha="center", va="bottom",
                 fontsize=8.3, color=C_BLUE, fontweight="bold")
        ax2.text(i + w / 2, b + 0.12, f"{b:.2f}", ha="center", va="bottom",
                 fontsize=8.3, color=C_PURPLE, fontweight="bold")
    fig.suptitle("Експеримент 6: Dual-Stack сравнение — IPv4 vs. IPv6 (--listen-address ::, локален loopback)",
                 fontsize=13.5, fontweight="bold", y=0.99)
    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(out_dir / "06_ipv4_vs_ipv6_dualstack.png", dpi=180)
    plt.close(fig)

    # 7. Cache Stampede
    if "exp7_cache_stampede" in data["experiments"]:
        e7 = data["experiments"]["exp7_cache_stampede"]
        cb, wb = e7["cold_burst"], e7["warm_burst"]
        fig, (ax1, ax2, ax3) = plt.subplots(1, 3, figsize=(14.5, 5.0))
        b1 = ax1.bar(["Cold Burst\n(студен кеш)", "Warm Burst\n(загрят кеш)"],
                     [cb["qps"] / 1000.0, wb["qps"] / 1000.0], width=0.5,
                     color=[C_ORANGE, C_GREEN], zorder=3)
        ax1.set_ylabel("Пропускателна способност (хил. QPS)")
        ax1.set_title("Throughput (32 клиента, 6s)")
        ax1.set_ylim(0, max(cb["qps"], wb["qps"]) / 1000.0 * 1.22)
        style_ax(ax1, "y")
        for bar, val in zip(b1, [cb["qps"] / 1000.0, wb["qps"] / 1000.0]):
            ax1.text(bar.get_x() + bar.get_width() / 2, val + 2.5, f"{val:.1f}k QPS",
                     ha="center", fontweight="bold", fontsize=10)
        pct_gain = (wb["qps"] - cb["qps"]) / cb["qps"] * 100
        ax1.text(1, wb["qps"] / 2000.0, f"+{pct_gain:.1f}%\nQPS",
                 ha="center", va="center", fontsize=10.5, fontweight="bold", color="white")

        x2 = np.arange(2)
        w = 0.34
        cb_l = [cb["latency_ms"]["max"], cb["latency_ms"]["stddev"]]
        wb_l = [wb["latency_ms"]["max"], wb["latency_ms"]["stddev"]]
        ax2.bar(x2 - w / 2, cb_l, w, label="Cold Burst", color=C_RED, zorder=3)
        ax2.bar(x2 + w / 2, wb_l, w, label="Warm Burst", color=C_GREEN, zorder=3)
        ax2.set_yscale("log")
        ax2.set_ylim(0.2, 16000)
        ax2.set_xticks(x2)
        ax2.set_xticklabels(["Max Latency", "Latency StdDev"], fontweight="bold")
        ax2.set_ylabel("Време (ms) — логаритмична скала")
        ax2.set_title("Пикова латентност и стабилност")
        style_ax(ax2, "y")
        ax2.legend(loc="upper right", fontsize=9)
        for i, (cv, wv) in enumerate(zip(cb_l, wb_l)):
            ax2.text(i - w / 2, cv * 1.25,
                     f"{cv:,.1f} ms" if cv > 100 else f"{cv:.2f} ms",
                     ha="center", fontsize=8.8, fontweight="bold", color=C_RED)
            ax2.text(i + w / 2, wv * 1.25, f"{wv:.2f} ms",
                     ha="center", fontsize=8.8, fontweight="bold", color=C_GREEN)

        x3 = np.arange(2)
        cb_err = [cb["lost"], cb["rcodes"].get("SERVFAIL", 0)]
        wb_err = [wb["lost"], wb["rcodes"].get("SERVFAIL", 0)]
        ax3.bar(x3 - w / 2, cb_err, w, label="Cold Burst", color=C_RED, zorder=3)
        ax3.bar(x3 + w / 2, wb_err, w, label="Warm Burst", color=C_GREEN, zorder=3)
        ax3.set_xticks(x3)
        ax3.set_xticklabels(["Загубени\n(Timeouts)", "SERVFAIL\nотговори"], fontweight="bold")
        ax3.set_ylabel("Брой заявки")
        ax3.set_title("Ефект на Thundering Herd")
        ax3.set_ylim(0, max(max(cb_err), 1) * 1.3)
        style_ax(ax3, "y")
        ax3.legend(loc="upper right", fontsize=9)
        for i, (cv, wv) in enumerate(zip(cb_err, wb_err)):
            ax3.text(i - w / 2, cv + 0.6, str(cv), ha="center",
                     fontsize=10, fontweight="bold", color=C_RED)
            ax3.text(i + w / 2, wv + 0.6, str(wv), ha="center",
                     fontsize=10, fontweight="bold", color=C_GREEN)
        fig.suptitle("Експеримент 7: Cache Stampede анализ (Recursive режим, dnsperf Cold Burst vs. Warm Burst)",
                     fontsize=13.5, fontweight="bold", y=0.99)
        fig.tight_layout(rect=[0, 0, 1, 0.94])
        fig.savefig(out_dir / "07_cache_stampede.png", dpi=180)
        plt.close(fig)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", default="benchmark/results.json")
    parser.add_argument("--output-dir", default="docs/charts")
    args = parser.parse_args()
    with open(args.input, "r", encoding="utf-8") as f:
        data = json.load(f)
    generate_all(data, Path(args.output_dir))
    print(f"Generated charts in {args.output_dir}/")


if __name__ == "__main__":
    main()