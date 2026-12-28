#!/usr/bin/env bash
# Run the three PQ-DRIFT ProVerif models and print a Table II style summary.
# Usage: ./proverif/run_proverif.sh        (optionally PROVERIF=/path/to/proverif)
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PV="${PROVERIF:-proverif}"
if ! command -v "$PV" >/dev/null 2>&1; then
  echo "error: ProVerif not found (looked for '$PV'). Install ProVerif 2.05 or set PROVERIF=." >&2
  exit 1
fi
OUT="$HERE/results"
mkdir -p "$OUT"
LOG="$OUT/proverif_run.log"
: > "$LOG"
echo "ProVerif: $("$PV" -help 2>&1 | head -1)"

now_ms() { echo $(( $(date +%s%N) / 1000000 )); }

declare -A MS
for m in pq_drift pq_drift_fs pq_drift_pcs; do
  s=$(now_ms)
  "$PV" "$HERE/$m.pv" > "$OUT/$m.out" 2>&1 || { echo "error: proverif failed on $m.pv" >&2; cat "$OUT/$m.out" >&2; exit 1; }
  e=$(now_ms)
  MS[$m]=$((e - s))
  { echo "=== $m.pv (${MS[$m]} ms) ==="; cat "$OUT/$m.out"; echo; } >> "$LOG"
done

# Security queries are the RESULT lines that are not reachability checks ("not event(...)").
sec_true=0; sec_total=0; reach_false=0; reach_total=0
for m in pq_drift pq_drift_fs pq_drift_pcs; do
  while IFS= read -r line; do
    q="${line#RESULT }"; q="${q% is *}"; verdict="${line##* is }"; verdict="${verdict%.}"
    if [[ "$q" == "not event("* ]]; then
      reach_total=$((reach_total + 1))
      [[ "$verdict" == "false" ]] && reach_false=$((reach_false + 1))
    else
      sec_total=$((sec_total + 1))
      [[ "$verdict" == "true" ]] && sec_true=$((sec_true + 1))
    fi
  done < <(grep '^RESULT ' "$OUT/$m.out" || true)
done

total_ms=$(( MS[pq_drift] + MS[pq_drift_fs] + MS[pq_drift_pcs] ))

echo
echo "Table II - ProVerif machine-checked verification (unbounded sessions)"
printf '%-14s %-62s %-7s %8s\n' "Property" "ProVerif query (model file)" "Result" "Time"
printf '%s\n' "------------------------------------------------------------------------------------------------"
row() { printf '%-14s %-62s %-7s %8s\n' "$1" "$2" "$3" "$4"; }
res() { grep -F "RESULT $1 is " "$OUT/$2.out" | sed 's/.* is //; s/\.$//' | head -1; }
cap() { local v; v=$(res "$1" "$2"); echo "${v^}"; }
row "Key Secrecy"    "secret K_next (pq_drift.pv)"                         "$(cap 'secret K_next_1,K_next' pq_drift)" "${MS[pq_drift]} ms"
row "Payload Sec."   "not attacker(secret_payload_next) (pq_drift.pv)"     "$(cap 'not attacker(secret_payload_next[])' pq_drift)" ""
row "Mode-A Sec."    "not attacker(secret_telem_modeA) (pq_drift.pv)"      "$(cap 'not attacker(secret_telem_modeA[])' pq_drift)" ""
row "Key Confirm"    "inj-event(ED_Accepts_Epoch)==>inj-event(NS_Commits)" "$(cap 'inj-event(ED_Accepts_Epoch(e_2,k)) ==> inj-event(NS_Commits_Epoch(e_2,k))' pq_drift)" ""
row "Anti-DCE"       "event(NS_Accepts_Symbol)==>event(ED_Sends_Symbol)"   "$(cap 'event(NS_Accepts_Symbol(e_2,idx,sym)) ==> event(ED_Sends_Symbol(e_2,idx,sym))' pq_drift)" ""
row "Mode-A Auth"    "event(NS_Accepts_Telemetry)==>event(ED_Sends_Telem)" "$(cap 'event(NS_Accepts_Telemetry(e_2,t)) ==> event(ED_Sends_Telemetry(e_2,t))' pq_drift)" ""
row "Grace Re-emit"  "event(NS_Reemits_KeyConfirm)==>event(NS_Commits)"    "$(cap 'event(NS_Reemits_KeyConfirm(e_2,k)) ==> event(NS_Commits_Epoch(e_2,k))' pq_drift)" ""
row "Safe Erasure"   "event(NS_Erases_PrevEpoch)==>event(ED_Accepts)"      "$(cap 'event(NS_Erases_PrevEpoch(e_2,k)) ==> event(ED_Accepts_Epoch(e_2,k))' pq_drift)" ""
row "PQ-FS"          "not attacker_p1(secret_past_payload) (pq_drift_fs.pv)"  "$(cap 'not attacker_p1(secret_past_payload[])' pq_drift_fs)" "${MS[pq_drift_fs]} ms"
row "PQ-PCS"         "not attacker_p1(secret_future_payload) (pq_drift_pcs.pv)" "$(cap 'not attacker_p1(secret_future_payload[])' pq_drift_pcs)" "${MS[pq_drift_pcs]} ms"
row "Non-Vacuity"    "not event(.) ($reach_total reachability checks)"     "$reach_false/$reach_total False" "(incl.)"
printf '%s\n' "------------------------------------------------------------------------------------------------"
echo "Security queries proved true : $sec_true/$sec_total"
echo "Reachability checks false    : $reach_false/$reach_total  (honest traces reach every state, so no proof is vacuous)"
echo "Total wall-clock time        : ${total_ms} ms  (paper reports 462 ms on the reference machine; timings vary by host)"
echo "Full output                  : $LOG"

if [[ "$sec_true" -eq 10 && "$sec_total" -eq 10 && "$reach_false" -eq 10 && "$reach_total" -eq 10 ]]; then
  echo "PASS: 10/10 security queries true and 10/10 reachability checks false."
  exit 0
fi
echo "FAIL: unexpected query outcomes." >&2
exit 1
