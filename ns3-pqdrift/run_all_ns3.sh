#!/usr/bin/env bash
set -euo pipefail
# Regenerate the ns-3.48 datasets used by Figures 2-6.
# Run ./ns3-pqdrift/setup.sh first. Output goes to analysis/data/ (override with DATA=...).
# Set KEEP_REFERENCE=1 to write into analysis/data_regenerated/ and keep the reference CSVs.
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$HERE")"
DEPS="${PQDRIFT_DEPS:-$HERE/.deps}"
BIN="${PQDRIFT_BIN:-$(ls "$DEPS"/ns-3.48/build/scratch/pq-drift/ns3*-pq-drift-iotj-sim-* 2>/dev/null | head -1)}"
if [ -z "$BIN" ] || [ ! -x "$BIN" ]; then
  echo "error: simulator binary not found. Run ./ns3-pqdrift/setup.sh first." >&2
  exit 1
fi
if [ "${KEEP_REFERENCE:-0}" = "1" ]; then
  DATA="${DATA:-$ROOT/analysis/data_regenerated}"
else
  DATA="${DATA:-$ROOT/analysis/data}"
fi
mkdir -p "$DATA"
export LD_LIBRARY_PATH="$DEPS/liboqs-install/lib:${LD_LIBRARY_PATH:-}"

echo "[1/6] Running Gateway Downlink Capacity (EU868 g1 & g3)..."
$BIN --experiment=gateway_dl > "$DATA/ns3_gateway_dl.csv"

echo "[2/6] Running Energy Breakdown (SX1262 & SX1276, 5 seeds)..."
{
  echo "tag,radio,scheme,sf,mode,per,seed,tx_sent,tx_mj,rx_mj,sleep_mj,mcu_mj,total_mj,ns3_total_mj,tx_sec,rx_sec"
  for radio in SX1262 SX1276; do
    for scheme in ML-KEM-512 ML-KEM-1024; do
      for sf in 7 12; do
        for mode in baseline mode_d mode_a_piggy mode_a_telem_only; do
          for seed in 1 2 3 4 5; do
            echo "$BIN --experiment=energy --radio=$radio --scheme=$scheme --sf=$sf --mode=$mode --per=0.10 --seed=$seed"
          done
        done
      done
    done
  done | xargs -P 6 -I {} bash -c '{}'
} > "$DATA/ns3_energy_sweep.csv"

echo "[3/6] Running DCE Adversarial Spoofing Sweep (3 seeds x 200 trials)..."
{
  echo "tag,scheme,sf,spoof_per_hour,seed,drift_success_pct,drift_wasted_s,schc_success_pct,schc_wasted_s,spoof_checked,spoof_rejected"
  for scheme in ML-KEM-512 ML-KEM-1024; do
    for sf in 7 12; do
      for rate in 0 10 25 50 100 250 500 1000; do
        for seed in 1 2 3; do
          echo "$BIN --experiment=dce --scheme=$scheme --sf=$sf --spoofPerHour=$rate --seed=$seed"
        done
      done
    done
  done | xargs -P 6 -I {} bash -c '{}'
} > "$DATA/ns3_dce_spoof.csv"

echo "[4/6] Running Multi-SF ADR Cell (N=1000, 7.5 km disc, 3 seeds)..."
{
  for scheme in ML-KEM-512 ML-KEM-1024; do
    for seed in 1 2 3; do
      echo "$BIN --experiment=adr --scheme=$scheme --nNodes=1000 --per=0.10 --seed=$seed"
    done
  done | xargs -P 6 -I {} bash -c '{}'
} > "$DATA/ns3_adr_n1000.csv"

echo "[5/6] Running CDF Samples (N=500, PER=10%, SF7 & SF12, 5 seeds x 20 probes)..."
{
  for proto in baseline_blocking schc_arq pq_drift_mode_d pq_drift_mode_a; do
    for sf in 7 12; do
      for seed in 1 2 3 4 5; do
        echo "$BIN --experiment=aloha --protocol=$proto --scheme=ML-KEM-512 --sf=$sf --nNodes=500 --nProbes=20 --per=0.10 --seed=$seed --printSamples=true"
      done
    done
  done | xargs -P 6 -I {} bash -c '{}'
} > "$DATA/ns3_cdf_n500_per10.csv"

echo "[6/6] Running Multi-Device ALOHA Stability Sweep (N=100..2000, SF7 & SF12, PER=0/10/20%, 3 seeds x 15 probes)..."
{
  echo "tag,protocol,scheme,sf,n_nodes,per,seed,completed,total_probes,kem_verified,mean_s,std_s,ci95_s,avg_tx"
  for proto in pq_drift_mode_d schc_arq; do
    for sf in 7 12; do
      for N in 100 250 500 1000 2000; do
        for per in 0.0 0.10 0.20; do
          for seed in 1 2 3; do
            echo "$BIN --experiment=aloha --protocol=$proto --scheme=ML-KEM-512 --sf=$sf --nNodes=$N --nProbes=15 --per=$per --seed=$seed"
          done
        done
      done
    done
  done | xargs -P 6 -I {} bash -c '{}'
} > "$DATA/ns3_aloha_sweep.csv"

echo "[bench] liboqs + GF(256) S-RLNC micro-benchmark..."
if [ -x "$HERE/bench_mlkem_rlnc" ]; then
  "$HERE/bench_mlkem_rlnc" > "$DATA/liboqs_rlnc_bench.csv"
fi

echo "=== ALL NS-3.48 DATASETS COMPLETE (written to $DATA) ==="
wc -l "$DATA"/*.csv
