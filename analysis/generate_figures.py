#!/usr/bin/env python3
"""
Generate all 6 publication-grade IEEE IoT-J vector PDF figures for PQ-DRIFT
from real ns-3.48 + signetlabdei/lorawan + liboqs CSV datasets.
"""
import os
import csv
import math
import statistics
from collections import defaultdict
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import matplotlib.patches as mpatches
from matplotlib.patches import FancyBboxPatch, FancyArrowPatch

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "data")
FIGS = os.path.join(os.path.dirname(HERE), "figures")
os.makedirs(FIGS, exist_ok=True)

plt.rcParams.update({
    "font.family": "serif",
    "font.serif": ["DejaVu Serif", "Times New Roman", "Times"],
    "mathtext.fontset": "stix",
    "font.size": 8.5,
    "axes.titlesize": 9.0,
    "axes.labelsize": 8.5,
    "xtick.labelsize": 7.8,
    "ytick.labelsize": 7.8,
    "legend.fontsize": 7.4,
    "axes.linewidth": 0.7,
    "grid.linewidth": 0.45,
    "lines.linewidth": 1.35,
    "lines.markersize": 4.5,
    "pdf.fonttype": 42,
    "ps.fonttype": 42,
    "figure.dpi": 300,
})

C_BLUE   = "#0072B2"
C_RED    = "#D55E00"
C_GREEN  = "#009E73"
C_PURPLE = "#CC79A7"
C_ORANGE = "#E69F00"
C_SKY    = "#56B4E9"
C_DARK   = "#222222"
C_GRAY   = "#777777"

def lora_airtime(pl, sf):
    t_sym = (2 ** sf) / 125e3
    de = 1 if sf >= 11 else 0
    num = 8 * pl - 4 * sf + 28 + 16
    den = 4 * (sf - 2 * de)
    n_pl = 8 + max(math.ceil(num / den) * 5, 0)
    return (8 + 4.25) * t_sym + n_pl * t_sym

# =============================================================================
# FIG 1: PQ-DRIFT System Architecture, Dual-Mode Frame Layout & KEM-Ratchet
# =============================================================================
def make_fig1():
    fig, ax = plt.subplots(figsize=(7.16, 3.40))
    ax.set_xlim(0, 100)
    ax.set_ylim(0, 48.5)
    ax.axis("off")

    def box(x, y, w, h, fc, ec, title, body="", title_size=6.7, body_size=5.9, lw=0.95):
        p = FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.32,rounding_size=0.9",
                           facecolor=fc, edgecolor=ec, linewidth=lw)
        ax.add_patch(p)
        if body:
            ax.text(x + w/2, y + h*0.69, title, ha="center", va="center",
                    fontsize=title_size, fontweight="bold", color=C_DARK)
            ax.text(x + w/2, y + h*0.29, body, ha="center", va="center",
                    fontsize=body_size, color="#333333", linespacing=1.22)
        else:
            ax.text(x + w/2, y + h/2, title, ha="center", va="center",
                    fontsize=title_size, fontweight="bold", color=C_DARK)

    def arrow(x1, y1, x2, y2, color=C_DARK, style="-|>", lw=1.1, ls="-"):
        a = FancyArrowPatch((x1, y1), (x2, y2), arrowstyle=style, mutation_scale=10,
                            color=color, linewidth=lw, linestyle=ls)
        ax.add_patch(a)

    ax.text(50, 47.0, "(a) PQ-DRIFT Unidirectional Rateless Key Establishment & Continuous Hybrid Ratchet",
            ha="center", va="center", fontsize=8.6, fontweight="bold", color=C_DARK)

    ed_bg = FancyBboxPatch((0.8, 21.2), 29.2, 23.6, boxstyle="round,pad=0.3,rounding_size=1.2",
                           facecolor="#F2F7FC", edgecolor=C_BLUE, linewidth=1.1, linestyle="--")
    ax.add_patch(ed_bg)
    ax.text(15.4, 43.5, "LoRaWAN Class A End Device", ha="center", va="center",
            fontsize=7.2, fontweight="bold", color=C_BLUE)

    box(1.9, 34.4, 27.0, 7.0, "#FFFFFF", C_BLUE,
        "1. Unidir. ML-KEM Encaps",
        r"$(ct, ss) \leftarrow \mathrm{Encaps}(pk_{\mathrm{NS}})$" + "\nHalves OTA volume (768 B / 1568 B)")
    box(1.9, 22.8, 27.0, 9.4, "#FFFFFF", C_GREEN,
        r"2. $\mathbb{F}_{2^8}$ S-RLNC + Anti-DCE MAC",
        r"$c_i = \sum_j g_{i,j} b_j$ (Sys. $i<K$, Coded $i\geq K$)" + "\n" +
        r"$\tau_i = \mathrm{HMAC}(K_e, e\parallel i\parallel c_i)[0..3]$ (4 B)")
    arrow(15.4, 34.1, 15.4, 32.5, C_BLUE)

    ch_bg = FancyBboxPatch((35.2, 21.2), 28.0, 23.6, boxstyle="round,pad=0.3,rounding_size=1.2",
                           facecolor="#FFF8F2", edgecolor=C_ORANGE, linewidth=1.1, linestyle="--")
    ax.add_patch(ch_bg)
    ax.text(49.2, 43.5, "EU868 Channel (1% DC) & GW", ha="center", va="center",
            fontsize=7.2, fontweight="bold", color=C_RED)

    box(36.3, 32.5, 25.8, 8.9, "#FFFFFF", C_RED,
        "Unslotted ALOHA + Capture",
        "3 g1 ch (868.1 / 868.3 / 868.5 MHz)\nZero per-fragment ARQ/ACKs\nNo collision-cascade feedback")
    box(36.3, 22.8, 25.8, 7.4, "#EBF7F2", C_GREEN,
        "Single 17 B RX1/RX2 Confirm",
        r"1 DL ACK per epoch ($28.7\times$–$68.2\times$" + "\nGW downlink capacity expansion)")

    ns_bg = FancyBboxPatch((68.2, 21.2), 31.0, 23.6, boxstyle="round,pad=0.3,rounding_size=1.2",
                           facecolor="#F6F2FA", edgecolor=C_PURPLE, linewidth=1.1, linestyle="--")
    ax.add_patch(ns_bg)
    ax.text(83.7, 43.5, "LoRaWAN Network Server (NS)", ha="center", va="center",
            fontsize=7.2, fontweight="bold", color="#7A3E70")

    box(69.3, 34.4, 28.8, 7.0, "#FFFFFF", C_RED,
        "3. O(1) Anti-DCE MAC Filter",
        r"Drop forged symbols ($p_{\mathrm{forge}}=2^{-32}$)" + "\nbefore Gaussian elimination")
    box(69.3, 22.8, 28.8, 9.4, "#FFFFFF", "#7A3E70",
        r"4. Rank-$K$ $\mathbb{F}_{2^8}$ Decode & Ratchet",
        r"$\mathrm{rank}(\mathbf{M})=K \Rightarrow ct \Rightarrow ss = \mathrm{Decaps}(sk_{\mathrm{NS}}, ct)$" + "\n" +
        r"$K_{e+1} = \mathrm{HKDF}(K_e, ss \parallel H(ct\parallel e\parallel pk_{\mathrm{NS}}))$")
    arrow(83.7, 34.1, 83.7, 32.5, "#7A3E70")

    arrow(30.3, 36.8, 34.9, 36.8, C_BLUE, lw=1.4)
    arrow(63.5, 36.8, 68.0, 36.8, C_BLUE, lw=1.4)
    ax.text(32.6, 38.4, "UL", ha="center", fontsize=6.6, color=C_BLUE, fontweight="bold")
    ax.text(65.7, 38.4, "UL", ha="center", fontsize=6.6, color=C_BLUE, fontweight="bold")

    arrow(68.0, 26.5, 63.5, 26.5, C_GREEN, lw=1.4)
    arrow(34.9, 26.5, 30.3, 26.5, C_GREEN, lw=1.4)
    ax.text(65.7, 28.1, "DL", ha="center", fontsize=6.6, color=C_GREEN, fontweight="bold")
    ax.text(32.6, 28.1, "DL", ha="center", fontsize=6.6, color=C_GREEN, fontweight="bold")

    ax.text(50, 18.6, "(b) Dual-Mode LoRaWAN Frame Architecture (Full 13 B MAC Framing; SF7 $M=222$ B / SF12 $M=51$ B)",
            ha="center", va="center", fontsize=8.4, fontweight="bold", color=C_DARK)

    def frame_row(y, label, segs):
        ax.text(0.8, y + 2.4, label, ha="left", va="center", fontsize=6.9, fontweight="bold", color=C_DARK)
        x = 21.8
        for w, fc, ec, txt in segs:
            r = FancyBboxPatch((x, y), w, 4.8, boxstyle="square,pad=0.0",
                               facecolor=fc, edgecolor=ec, linewidth=0.85)
            ax.add_patch(r)
            ax.text(x + w/2, y + 2.4, txt, ha="center", va="center", fontsize=6.1, color=C_DARK)
            x += w

    frame_row(11.0, "Mode A (Amortized)\n0.0 s Telem. Stall", [
        (12.2, "#E8E8E8", "#555555", "MHDR+FHDR\n+FPort (9 B)"),
        (14.0, "#D6EAF8", C_BLUE, "IoT Telemetry\n(16 B, unblocked)"),
        (11.2, "#FCE8D5", C_ORANGE, "Epoch(1B)+\nSymIdx(2B)"),
        (11.2, "#FADBD8", C_RED, "Anti-DCE MAC\n(4 B HMAC)"),
        (22.0, "#D5F5E3", C_GREEN, r"$\mathbb{F}_{2^8}$ RLNC Symbol $c_i$" + "\n(199 B SF7 / 28 B SF12)"),
        (6.6,  "#E8E8E8", "#555555", "MIC\n(4 B)"),
    ])

    frame_row(3.6, "Mode D (Dedicated)\nFastest Rekeying", [
        (12.2, "#E8E8E8", "#555555", "MHDR+FHDR\n+FPort (9 B)"),
        (14.4, "#FCE8D5", C_ORANGE, "Epoch(1B)+\nSymIdx(2B)"),
        (11.2, "#FADBD8", C_RED, "Anti-DCE MAC\n(4 B HMAC)"),
        (32.8, "#D5F5E3", C_GREEN, r"Dedicated $\mathbb{F}_{2^8}$ RLNC Symbol $c_i$" + "\n(215 B SF7 / 44 B SF12)"),
        (6.6,  "#E8E8E8", "#555555", "MIC\n(4 B)"),
    ])

    ax.text(50, 1.0, "Epoch Ratchet:  " +
            r"$K_0 \rightarrow K_1 \rightarrow K_2 \cdots$ " +
            "(Securely erase $K_e, ss, ct$ upon epoch $e{+}1$ confirm for PQ-FS & PQ-PCS)",
            ha="center", va="center", fontsize=7.1, color="#444444", style="italic")

    fig.tight_layout(pad=0.2)
    fig.savefig(f"{FIGS}/fig1_architecture.pdf", bbox_inches="tight", pad_inches=0.06)
    plt.close(fig)

# =============================================================================
# FIG 2: Theorem 1 — Multi-Device ALOHA Stability & Collision-Cascade Cliff
# =============================================================================
def make_fig2():
    aloha = defaultdict(list)
    with open(f"{DATA}/ns3_aloha_sweep.csv") as f:
        for r in csv.DictReader(f):
            if r["tag"] != "ALOHA_SUMMARY": continue
            key = (r["protocol"], int(r["sf"]), int(r["n_nodes"]), float(r["per"]))
            aloha[key].append((float(r["mean_s"]), float(r["ci95_s"])))

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(7.16, 2.90))

    def plot_panel(ax, sf, title, y_unit_div, y_label, n_max_plot):
        M = 222 if sf == 7 else 51
        t_pkt = lora_airtime(M + 13, sf)
        t_ack = 1.0 + lora_airtime(17, sf)
        K_D = math.ceil(768 / (M - 7))
        eps_D = sum((256 ** (-j)) / (1.0 - 256 ** (-j)) for j in range(1, K_D + 1))

        N_grid = np.linspace(80, n_max_plot, 200)
        per_styles = [
            (0.0,  C_BLUE,  "-",  "o", "PER = 0%"),
            (0.10, C_GREEN, "--", "s", "PER = 10%"),
            (0.20, C_RED,   "-.", "^", "PER = 20%"),
        ]

        for per, col, ls, mk, plab in per_styles:
            G = (N_grid * (1.0/600.0) * t_pkt) / 3.0
            p_s = (1.0 - per) * np.exp(-2.0 * G * (1.0 - 0.25))
            T_ana = 1.0 + ((K_D + eps_D) / p_s - 1.0) * (t_pkt / 0.01) + t_ack
            ax.plot(N_grid, T_ana / y_unit_div, color=col, linestyle=ls, linewidth=1.2,
                    label=f"PQ-DRIFT Thm. 1 ({plab})")

            Ns = [100, 250, 500, 1000, 2000] if sf == 7 else [100, 250, 500, 1000]
            xs, ys, errs = [], [], []
            for N in Ns:
                vals = aloha.get(("pq_drift_mode_d", sf, N, per), [])
                if vals:
                    xs.append(N)
                    ys.append(statistics.mean(v[0] for v in vals) / y_unit_div)
                    errs.append((statistics.mean(v[1] for v in vals) / math.sqrt(len(vals))) / y_unit_div)
            ax.errorbar(xs, ys, yerr=errs, fmt=mk, color=col, ecolor=col, elinewidth=0.9,
                        capsize=2.2, markersize=4.2, markerfacecolor="white", markeredgewidth=1.1,
                        zorder=5)

        Ns_schc = [100, 250, 500, 1000, 2000] if sf == 7 else [100, 250, 500]
        sx, sy, se = [], [], []
        for N in Ns_schc:
            vals = aloha.get(("schc_arq", sf, N, 0.10), [])
            if vals:
                sx.append(N)
                sy.append(statistics.mean(v[0] for v in vals) / y_unit_div)
                se.append((statistics.mean(v[1] for v in vals) / math.sqrt(len(vals))) / y_unit_div)
        ax.errorbar(sx, sy, yerr=se, fmt="D-", color=C_DARK, ecolor=C_DARK, elinewidth=0.9,
                    capsize=2.2, markersize=4.2, linewidth=1.3, zorder=6,
                    label="SCHC ARQ ns-3 (PER = 10%)")

        ax.set_yscale("log")
        ax.set_xlabel("Fleet Size $N$ (End Devices in Cell)")
        ax.set_ylabel(y_label)
        ax.set_title(title, fontweight="bold", pad=5)
        ax.grid(True, which="major", linestyle="--", alpha=0.35)
        ax.grid(True, which="minor", linestyle=":", alpha=0.18)

    plot_panel(ax1, 7, "(a) SF7 (DR5, 125 kHz) — ML-KEM-512", 60.0, "Expected Completion Time (min)", 2100)
    plot_panel(ax2, 12, "(b) SF12 (DR0, 125 kHz) — ML-KEM-512", 3600.0, "Expected Completion Time (h)", 1050)

    # Annotate exact G_{0,crit} collision-cascade threshold
    for ax, sf in ((ax1, 7), (ax2, 12)):
        M = 222 if sf == 7 else 51
        t_pkt = lora_airtime(M + 13, sf)
        G0_crit = 0.90 / (2.0 * math.e * 0.75)
        N_crit = G0_crit * 3.0 / ((1.0/600.0) * t_pkt)
        ax.axvline(N_crit, color=C_RED, linestyle=":", linewidth=1.1, alpha=0.85)
        if sf == 7:
            ax.set_ylim(1.2, 120)
            ax.text(N_crit - 50, 38, r"ARQ Cliff $G_{0,\mathrm{crit}}$" + f"\n(PER=10%, $N\\approx{int(N_crit)}$)",
                    fontsize=6.8, color=C_RED, fontweight="bold", ha="right", va="center",
                    bbox=dict(boxstyle="round,pad=0.22", fc="white", ec=C_RED, alpha=0.9, lw=0.6))
        else:
            ax.set_ylim(1.0, 55)
            ax.text(N_crit + 20, 41, r"ARQ Cliff $G_{0,\mathrm{crit}}$" + f"\n(PER=10%, $N\\approx{int(N_crit)}$)",
                    fontsize=6.8, color=C_RED, fontweight="bold", ha="left", va="center",
                    bbox=dict(boxstyle="round,pad=0.22", fc="white", ec=C_RED, alpha=0.9, lw=0.6))

    handles, labels = ax1.get_legend_handles_labels()
    mk_handle = plt.Line2D([], [], color=C_GRAY, marker="o", linestyle="None",
                           markerfacecolor="white", markeredgewidth=1.1, markersize=4.5,
                           label="Markers: ns-3.48 (95% CI)")
    handles.append(mk_handle)
    labels.append("Markers: ns-3.48 (95% CI)")
    fig.legend(handles, labels, loc="upper center", bbox_to_anchor=(0.5, 1.07),
               ncol=3, frameon=True, edgecolor="#CCCCCC", columnspacing=1.0, handlelength=2.0)

    fig.tight_layout(rect=[0, 0, 1, 0.91])
    fig.savefig(f"{FIGS}/fig2_aloha_stability.pdf", bbox_inches="tight", pad_inches=0.06)
    plt.close(fig)

# =============================================================================
# FIG 3: Empirical CDF of Completion Time (N=500, PER=10%, SF7 & SF12)
# =============================================================================
def make_fig3():
    samples = defaultdict(list)
    with open(f"{DATA}/ns3_cdf_n500_per10.csv") as f:
        for line in f:
            parts = line.strip().split(",")
            if parts[0] == "SAMPLE":
                proto, sf, dt = parts[1], int(parts[3]), float(parts[8])
                samples[(proto, sf)].append(dt)

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(7.16, 2.70))

    proto_cfg = [
        ("pq_drift_mode_d",   C_GREEN,  "-",  "PQ-DRIFT Mode D (Dedicated)"),
        ("baseline_blocking", C_BLUE,   "--", "Baseline Blocking (13 B MAC)"),
        ("schc_arq",          C_RED,    "-.", "SCHC ACK-on-Error (RFC 9011)"),
        ("pq_drift_mode_a",   C_PURPLE, ":",  r"PQ-DRIFT Mode A ($T_{\mathrm{tel}}=600$ s, 0.0 s stall)"),
    ]

    for ax, sf, div, xlabel, title in (
        (ax1, 7,  60.0,   "Handshake Completion Time (min)", "(a) SF7, $N=500$, PER = 10% (ML-KEM-512)"),
        (ax2, 12, 3600.0, "Handshake Completion Time (h)",   "(b) SF12, $N=500$, PER = 10% (ML-KEM-512)"),
    ):
        for proto, col, ls, lab in proto_cfg:
            arr = sorted(samples.get((proto, sf), []))
            if not arr:
                continue
            xs = np.array(arr) / div
            ys = np.arange(1, len(xs) + 1) / float(len(xs))
            ax.step(xs, ys, where="post", color=col, linestyle=ls, linewidth=1.5, label=lab)
            p95 = np.percentile(xs, 95)
            ax.plot([p95], [0.95], marker="o", color=col, markersize=3.8, zorder=5)

        ax.axhline(0.95, color=C_GRAY, linestyle=":", linewidth=0.7, alpha=0.6)
        ax.set_xlabel(xlabel)
        ax.set_ylabel("Empirical CDF $F(t)$")
        ax.set_title(title, fontweight="bold", pad=5)
        ax.set_ylim(0, 1.05)
        ax.grid(True, linestyle="--", alpha=0.35)
        if sf == 7:
            ax.set_xlim(0, 62)
            ax.annotate("Mode A background epoch\n(telemetry stall = 0.0 s)", xy=(41, 0.55), xytext=(17, 0.20),
                        fontsize=6.8, color="#7A3E70", fontweight="bold",
                        arrowprops=dict(arrowstyle="->", color="#7A3E70", lw=0.8),
                        bbox=dict(boxstyle="round,pad=0.22", fc="white", ec=C_PURPLE, lw=0.6))
        else:
            ax.set_xlim(0, 32)
            ax.text(29.5, 0.91, "95th pct", fontsize=6.6, color=C_GRAY, ha="right")

    handles, labels = ax1.get_legend_handles_labels()
    fig.legend(handles, labels, loc="upper center", bbox_to_anchor=(0.5, 1.06),
               ncol=2, frameon=True, edgecolor="#CCCCCC", columnspacing=1.2)
    fig.tight_layout(rect=[0, 0, 1, 0.90])
    fig.savefig(f"{FIGS}/fig3_cdf_latency.pdf", bbox_inches="tight", pad_inches=0.06)
    plt.close(fig)

# =============================================================================
# FIG 4: Theorem 2 — Stacked Energy Breakdown (SX1262 & SX1276, PER=10%)
# =============================================================================
def make_fig4():
    en = defaultdict(list)
    with open(f"{DATA}/ns3_energy_sweep.csv") as f:
        for r in csv.DictReader(f):
            if r["tag"] != "ENERGY": continue
            key = (r["radio"], r["scheme"], int(r["sf"]), r["mode"])
            en[key].append((float(r["tx_mj"]), float(r["rx_mj"]), float(r["sleep_mj"]),
                            float(r["mcu_mj"]), float(r["total_mj"])))

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(7.16, 2.95))

    def plot_sf(ax, sf, y_div, y_lab, title):
        groups = [
            ("SX1262\nKEM-512",  "SX1262", "ML-KEM-512"),
            ("SX1262\nKEM-1024", "SX1262", "ML-KEM-1024"),
            ("SX1276\nKEM-512",  "SX1276", "ML-KEM-512"),
            ("SX1276\nKEM-1024", "SX1276", "ML-KEM-1024"),
        ]
        x = np.arange(len(groups))
        w = 0.25

        for mode, offset, hatch in [
            ("baseline", -w, ""),
            ("mode_d",    0, "//"),
            ("mode_a",   +w, ".."),
        ]:
            tx_v, rx_v, sl_v, mcu_v, tot_v, base_v = [], [], [], [], [], []
            for _, radio, scheme in groups:
                b_rows = en[(radio, scheme, sf, "baseline")]
                base_tot = statistics.mean(v[4] for v in b_rows)
                base_v.append(base_tot)
                if mode == "mode_a":
                    p_rows = en[(radio, scheme, sf, "mode_a_piggy")]
                    t_rows = en[(radio, scheme, sf, "mode_a_telem_only")]
                    tx = max(0.0, statistics.mean(v[0] for v in p_rows) - statistics.mean(v[0] for v in t_rows))
                    rx = max(0.0, statistics.mean(v[1] for v in p_rows) - statistics.mean(v[1] for v in t_rows))
                    sl = max(0.0, statistics.mean(v[2] for v in p_rows) - statistics.mean(v[2] for v in t_rows))
                    mc = statistics.mean(v[3] for v in p_rows)
                else:
                    rows = en[(radio, scheme, sf, mode)]
                    tx = statistics.mean(v[0] for v in rows)
                    rx = statistics.mean(v[1] for v in rows)
                    sl = statistics.mean(v[2] for v in rows)
                    mc = statistics.mean(v[3] for v in rows)
                tx_v.append(tx / y_div)
                rx_v.append(rx / y_div)
                sl_v.append(sl / y_div)
                mcu_v.append(mc / y_div)
                tot_v.append((tx + rx + sl + mc) / y_div)

            tx_a, rx_a, sl_a, mc_a = map(np.array, (tx_v, rx_v, sl_v, mcu_v))
            ax.bar(x + offset, tx_a, w, color=C_BLUE, edgecolor=C_DARK, linewidth=0.5, hatch=hatch)
            ax.bar(x + offset, rx_a, w, bottom=tx_a, color=C_ORANGE, edgecolor=C_DARK, linewidth=0.5, hatch=hatch)
            ax.bar(x + offset, sl_a + mc_a, w, bottom=tx_a + rx_a, color=C_GREEN, edgecolor=C_DARK, linewidth=0.5, hatch=hatch)

            if mode == "mode_a":
                for i in range(len(groups)):
                    sav = (1.0 - (tot_v[i] * y_div) / base_v[i]) * 100.0
                    ax.text(x[i] + offset + 0.04, tot_v[i] + (0.025 * max(base_v) / y_div),
                            f"-{sav:.0f}%", ha="center", va="bottom", fontsize=6.1,
                            fontweight="bold", color=C_RED)

        ax.set_xticks(x)
        ax.set_xticklabels([g[0] for g in groups], fontsize=7.4)
        ax.set_ylabel(y_lab)
        ax.set_title(title, fontweight="bold", pad=5)
        ax.grid(True, axis="y", linestyle="--", alpha=0.35)

    plot_sf(ax1, 7,  1.0,    "Energy per Rekeying Epoch (mJ)", "(a) SF7 (PER = 10%, 3.3 V @ 14 dBm)")
    plot_sf(ax2, 12, 1000.0, "Energy per Rekeying Epoch (J)",  "(b) SF12 (PER = 10%, 3.3 V @ 14 dBm)")
    ax1.set_ylim(0, 1600)
    ax2.set_ylim(0, 40)

    leg_elems = [
        mpatches.Patch(facecolor=C_BLUE,   edgecolor=C_DARK, lw=0.5, label="TX RF"),
        mpatches.Patch(facecolor=C_ORANGE, edgecolor=C_DARK, lw=0.5, label="RX1/RX2 RF"),
        mpatches.Patch(facecolor=C_GREEN,  edgecolor=C_DARK, lw=0.5, label="Sleep + Cortex-M4 PQC (<0.5%)"),
        mpatches.Patch(facecolor="white",  edgecolor=C_DARK, lw=0.6, hatch="",   label="Left: Baseline"),
        mpatches.Patch(facecolor="white",  edgecolor=C_DARK, lw=0.6, hatch="//", label="Mid: Mode D"),
        mpatches.Patch(facecolor="white",  edgecolor=C_DARK, lw=0.6, hatch="..", label="Right: Mode A (Inc.)"),
    ]
    fig.legend(handles=leg_elems, loc="upper center", bbox_to_anchor=(0.5, 1.08),
               ncol=3, frameon=True, edgecolor="#CCCCCC", columnspacing=1.0, fontsize=8.2)
    fig.tight_layout(rect=[0.01, 0, 1, 0.89], w_pad=1.6)
    fig.subplots_adjust(wspace=0.35)
    fig.savefig(f"{FIGS}/fig4_energy_breakdown.pdf", bbox_inches="tight", pad_inches=0.08)
    plt.close(fig)

# =============================================================================
# FIG 5: Theorem 3 — Gateway Downlink Scalability (EU868 g1 1% & g3 10%)
# =============================================================================
def make_fig5():
    rows = {}
    with open(f"{DATA}/ns3_gateway_dl.csv") as f:
        for r in csv.DictReader(f):
            rows[(r["band"], r["scheme"], int(r["sf"]), r["protocol"])] = int(r["n_max_per_hour"])

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(7.16, 2.80))

    configs = [
        ("KEM-512\nSF7",  "ML-KEM-512",  7),
        ("KEM-1024\nSF7", "ML-KEM-1024", 7),
        ("KEM-512\nSF12", "ML-KEM-512",  12),
        ("KEM-1024\nSF12","ML-KEM-1024", 12),
    ]
    x = np.arange(len(configs))
    w = 0.34

    for ax, band, title in (
        (ax1, "EU868_g1_1pct",  "(a) EU868 g1 Sub-band (1% DC, 36 s/h)"),
        (ax2, "EU868_g3_10pct", "(b) EU868 g3 RX2 Sub-band (10% DC, 360 s/h)"),
    ):
        bidir = [rows[(band, sc, sf, "bidirectional")] for _, sc, sf in configs]
        drift = [rows[(band, sc, sf, "pq_drift")]      for _, sc, sf in configs]

        bidir_plot = [max(v, 0.55) for v in bidir]
        ax.bar(x - w/2, bidir_plot, w, color=C_RED,  edgecolor=C_DARK, lw=0.6, label="Bidirectional ML-KEM")
        ax.bar(x + w/2, drift,      w, color=C_BLUE, edgecolor=C_DARK, lw=0.6, label="PQ-DRIFT (17 B Confirm)")

        for i in range(len(configs)):
            if bidir[i] == 0:
                ax.text(x[i] - w/2, 0.72, "0\n(Infeas.)", ha="center", va="bottom",
                        fontsize=6.4, fontweight="bold", color=C_RED)
            else:
                ax.text(x[i] - w/2, bidir[i] * 1.18, f"{bidir[i]}", ha="center", va="bottom",
                        fontsize=6.8, color=C_RED, fontweight="bold")

            gain_str = f"{drift[i]}\n({drift[i]/bidir[i]:.1f}×)" if bidir[i] > 0 else f"{drift[i]}\n(Feasible)"
            ax.text(x[i] + w/2, drift[i] * 1.18, gain_str, ha="center", va="bottom",
                    fontsize=6.5, color=C_BLUE, fontweight="bold")

        ax.set_yscale("log")
        ax.set_ylim(0.4, 40000 if band == "EU868_g3_10pct" else 4200)
        ax.set_xticks(x)
        ax.set_xticklabels([c[0] for c in configs], fontsize=7.4)
        ax.set_ylabel(r"Max Devices / Gateway / Hour ($N_{\max}$)")
        ax.set_title(title, fontweight="bold", pad=5)
        ax.grid(True, axis="y", which="major", linestyle="--", alpha=0.35)

    handles, labels = ax1.get_legend_handles_labels()
    fig.legend(handles, labels, loc="upper center", bbox_to_anchor=(0.5, 1.05),
               ncol=2, frameon=True, edgecolor="#CCCCCC")
    fig.tight_layout(rect=[0.01, 0, 1, 0.91], w_pad=1.6)
    fig.subplots_adjust(wspace=0.32)
    fig.savefig(f"{FIGS}/fig5_gateway_downlink.pdf", bbox_inches="tight", pad_inches=0.08)
    plt.close(fig)

# =============================================================================
# FIG 6: (a) Multi-SF ADR Cell (N=1000) & (b) Adversarial DCE Spoofing Attack
# =============================================================================
def make_fig6():
    adr_samp = defaultdict(list)
    adr_dist = defaultdict(list)
    with open(f"{DATA}/ns3_adr_n1000.csv") as f:
        for line in f:
            p = line.strip().split(",")
            if p[0] == "ADR_SAMPLE":
                adr_samp[(p[1], int(p[4]))].append(float(p[5]))
            elif p[0] == "ADR_SFDIST":
                adr_dist[(p[1], int(p[4]))].append(int(p[5]))

    dce = defaultdict(list)
    with open(f"{DATA}/ns3_dce_spoof.csv") as f:
        for r in csv.DictReader(f):
            if r["tag"] != "DCE": continue
            dce[(r["scheme"], int(r["sf"]), int(r["spoof_per_hour"]))].append(
                (float(r["drift_success_pct"]), float(r["drift_wasted_s"]),
                 float(r["schc_success_pct"]), float(r["schc_wasted_s"]))
            )

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(7.16, 2.85))

    sfs = [7, 8, 9, 10, 11, 12]
    x = np.arange(len(sfs))
    w = 0.35
    m512 = [statistics.mean(adr_samp[("ML-KEM-512", sf)]) / 60.0 for sf in sfs]
    e512 = [(1.96 * statistics.stdev(adr_samp[("ML-KEM-512", sf)]) / math.sqrt(len(adr_samp[("ML-KEM-512", sf)]))) / 60.0 for sf in sfs]
    m1024 = [statistics.mean(adr_samp[("ML-KEM-1024", sf)]) / 60.0 for sf in sfs]
    e1024 = [(1.96 * statistics.stdev(adr_samp[("ML-KEM-1024", sf)]) / math.sqrt(len(adr_samp[("ML-KEM-1024", sf)]))) / 60.0 for sf in sfs]
    counts = [int(round(statistics.mean(adr_dist[("ML-KEM-512", sf)]))) for sf in sfs]

    ax1.bar(x - w/2, m512,  w, yerr=e512,  capsize=2.0, color=C_BLUE,   edgecolor=C_DARK, lw=0.6, label="ML-KEM-512 (ADR)")
    ax1.bar(x + w/2, m1024, w, yerr=e1024, capsize=2.0, color=C_ORANGE, edgecolor=C_DARK, lw=0.6, label="ML-KEM-1024 (ADR)")
    ax1.set_yscale("log")
    ax1.set_ylim(1.0, 1200)
    ax1.set_xticks(x)
    ax1.set_xticklabels([f"SF{sf}\n(n={c})" for sf, c in zip(sfs, counts)], fontsize=6.9)
    ax1.set_ylabel("Mean Completion Time (min)")
    ax1.set_title("(a) Multi-SF ADR Cell ($N=1000$, 7.5 km Disc)", fontweight="bold", pad=5)
    ax1.grid(True, axis="y", linestyle="--", alpha=0.35)
    ax1.legend(loc="upper left", frameon=True, edgecolor="#CCCCCC")

    rates = [0, 10, 25, 50, 100, 250, 500, 1000]
    rx_idx = np.arange(len(rates))
    drift_ok = [statistics.mean(v[0] for v in dce[("ML-KEM-512", 7, r)]) for r in rates]
    schc7_ok = [statistics.mean(v[2] for v in dce[("ML-KEM-512", 7, r)]) for r in rates]
    schc12_ok = [statistics.mean(v[2] for v in dce[("ML-KEM-512", 12, r)]) for r in rates]
    schc12_waste = [statistics.mean(v[3] for v in dce[("ML-KEM-512", 12, r)]) for r in rates]

    l1, = ax2.plot(rx_idx, drift_ok, "o-", color=C_GREEN, linewidth=1.6, markersize=4.5,
                   label="PQ-DRIFT 4 B MAC (SF7 & SF12)")
    l2, = ax2.plot(rx_idx, schc7_ok, "s--", color=C_BLUE, linewidth=1.4, markersize=4.2,
                   label="Unauth./Comp.-NwkSKey SCHC (SF7)")
    l3, = ax2.plot(rx_idx, schc12_ok, "^-.", color=C_RED, linewidth=1.4, markersize=4.2,
                   label="Unauth./Comp.-NwkSKey SCHC (SF12)")

    ax2_r = ax2.twinx()
    b_w = ax2_r.bar(rx_idx, schc12_waste, width=0.45, color=C_RED, alpha=0.16,
                    edgecolor=C_RED, linewidth=0.5, label="SCHC Wasted Airtime (SF12)")
    ax2_r.set_ylabel("Wasted Duty-Cycle Airtime (s)", color=C_RED, fontsize=7.8)
    ax2_r.tick_params(axis="y", labelcolor=C_RED)
    ax2_r.set_ylim(0, 115)

    ax2.set_xticks(rx_idx)
    ax2.set_xticklabels([str(r) for r in rates], fontsize=7.3)
    ax2.set_xlabel("Adversarial Spoofed Fragments / Hour")
    ax2.set_ylabel("Handshake Success Rate (%)")
    ax2.set_ylim(-5, 112)
    ax2.set_title("(b) Adversarial DCE Spoofing Resilience", fontweight="bold", pad=5)
    ax2.grid(True, axis="y", linestyle="--", alpha=0.35)

    lines = [l1, l2, l3, b_w]
    labs = [l.get_label() for l in lines]
    ax2.legend(lines, labs, loc="center right", fontsize=6.5, frameon=True,
               facecolor="white", framealpha=0.92, edgecolor="#CCCCCC")

    fig.tight_layout()
    fig.savefig(f"{FIGS}/fig6_adr_dce.pdf", bbox_inches="tight", pad_inches=0.06)
    plt.close(fig)

if __name__ == "__main__":
    make_fig1()
    make_fig2()
    make_fig3()
    make_fig4()
    make_fig5()
    make_fig6()
    print("Generated all 6 IEEE vector PDF figures successfully!")
