#!/usr/bin/env python3
import os
import csv, math, statistics
from collections import defaultdict

DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")

print("=== 1. ALOHA SWEEP SUMMARY (ns-3.48 vs Theorem 1 Analytical) ===")
aloha = defaultdict(list)
with open(f"{DATA}/ns3_aloha_sweep.csv") as f:
    for r in csv.DictReader(f):
        if r["tag"] != "ALOHA_SUMMARY": continue
        key = (r["protocol"], int(r["sf"]), int(r["n_nodes"]), float(r["per"]))
        aloha[key].append((float(r["mean_s"]), float(r["ci95_s"]), int(r["completed"]), int(r["total_probes"]), int(r["kem_verified"]), float(r["avg_tx"])))

def lora_airtime(pl, sf):
    t_sym = (2**sf) / 125e3
    de = 1 if sf >= 11 else 0
    num = 8*pl - 4*sf + 28 + 16
    den = 4*(sf - 2*de)
    n_pl = 8 + max(math.ceil(num/den)*5, 0)
    return (8 + 4.25)*t_sym + n_pl*t_sym

for (proto, sf, N, per), vals in sorted(aloha.items()):
    mean_s = statistics.mean(v[0] for v in vals)
    ci95 = statistics.mean(v[1] for v in vals) / math.sqrt(len(vals))
    comp = sum(v[2] for v in vals)
    tot = sum(v[3] for v in vals)
    ver = sum(v[4] for v in vals)
    tx = statistics.mean(v[5] for v in vals)
    print(f"{proto:16s} SF{sf:2d} N={N:4d} PER={per:.2f} | ns3={mean_s:9.2f} +/- {ci95:7.2f}s | comp={comp:2d}/{tot:2d} ver={ver:2d} tx={tx:6.1f}")

print("\n=== 2. ENERGY SWEEP SUMMARY (SX1262 & SX1276, PER=10%, 5 seeds) ===")
en = defaultdict(list)
with open(f"{DATA}/ns3_energy_sweep.csv") as f:
    for r in csv.DictReader(f):
        if r["tag"] != "ENERGY": continue
        key = (r["radio"], r["scheme"], int(r["sf"]), r["mode"])
        en[key].append((float(r["tx_mj"]), float(r["rx_mj"]), float(r["sleep_mj"]), float(r["mcu_mj"]), float(r["total_mj"]), float(r["ns3_total_mj"])))

for radio in ("SX1262", "SX1276"):
    for scheme in ("ML-KEM-512", "ML-KEM-1024"):
        for sf in (7, 12):
            base = statistics.mean(v[4] for v in en[(radio, scheme, sf, "baseline")])
            md   = statistics.mean(v[4] for v in en[(radio, scheme, sf, "mode_d")])
            ma_p = statistics.mean(v[4] for v in en[(radio, scheme, sf, "mode_a_piggy")])
            ma_t = statistics.mean(v[4] for v in en[(radio, scheme, sf, "mode_a_telem_only")])
            ma_inc = ma_p - ma_t
            print(f"{radio} {scheme:11s} SF{sf:2d} | Base={base:8.1f}mJ | ModeD={md:8.1f}mJ (-{(1-md/base)*100:4.1f}%) | ModeA_inc={ma_inc:7.1f}mJ (-{(1-ma_inc/base)*100:4.1f}%)")

print("\n=== 3. ADR N=1000 CELL SUMMARY (7.5 km disc) ===")
adr_dist = defaultdict(list)
adr_samp = defaultdict(list)
with open(f"{DATA}/ns3_adr_n1000.csv") as f:
    for line in f:
        parts = line.strip().split(",")
        if parts[0] == "ADR_SFDIST":
            adr_dist[(parts[1], int(parts[4]))].append(int(parts[5]))
        elif parts[0] == "ADR_SAMPLE":
            adr_samp[(parts[1], int(parts[4]))].append(float(parts[5]))

for scheme in ("ML-KEM-512", "ML-KEM-1024"):
    print(f"Scheme: {scheme}")
    for sf in range(7, 13):
        cnt = statistics.mean(adr_dist[(scheme, sf)]) if adr_dist[(scheme, sf)] else 0
        s = adr_samp[(scheme, sf)]
        m = statistics.mean(s) if s else 0
        print(f"  SF{sf:2d}: avg_nodes={cnt:5.1f} | samples={len(s):2d} | mean_T={m:8.1f}s")

print("\n=== 4. DCE ADVERSARIAL SPOOFING SUMMARY (ML-KEM-512) ===")
dce = defaultdict(list)
with open(f"{DATA}/ns3_dce_spoof.csv") as f:
    for r in csv.DictReader(f):
        if r["tag"] != "DCE": continue
        dce[(r["scheme"], int(r["sf"]), int(r["spoof_per_hour"]))].append((float(r["drift_success_pct"]), float(r["drift_wasted_s"]), float(r["schc_success_pct"]), float(r["schc_wasted_s"]), int(r["spoof_checked"]), int(r["spoof_rejected"])))

for sf in (7, 12):
    for rate in (0, 10, 25, 50, 100, 250, 500, 1000):
        vals = dce[("ML-KEM-512", sf, rate)]
        ds = statistics.mean(v[0] for v in vals)
        ss = statistics.mean(v[2] for v in vals)
        sw = statistics.mean(v[3] for v in vals)
        chk = sum(v[4] for v in vals)
        rej = sum(v[5] for v in vals)
        print(f"SF{sf:2d} spoof={rate:4d}/h | DRIFT={ds:5.1f}% (rej {rej}/{chk}) | Unauth-SCHC={ss:5.1f}% (wasted={sw:6.2f}s)")
