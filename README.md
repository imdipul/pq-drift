# PQ-DRIFT

**Duty-Cycle-Amortized Rateless Post-Quantum Key Establishment for Multi-Device LoRaWAN**

Reproducibility package for the IEEE Internet of Things Journal manuscript by Dipul Poudel
(School of Computer Science and Engineering, University of Sunderland, U.K.).
It extends the IEEE Networking Letters anchor paper
*Beyond Idealized Fragmentation: Duty-Cycle-Limited Completion Time of Post-Quantum Handshakes over LoRaWAN*
(DOI [10.1109/LNET.2026.3745920](https://doi.org/10.1109/LNET.2026.3745920)).

Repository: <https://github.com/imdipul/pq-drift>

## What is inside

```
                         +---------------------------+
                         |   End device (ED)         |
                         |  ML-KEM encaps -> ct      |
                         |  S-RLNC over GF(2^8)      |
                         |  7 B header + 4 B MAC tag |
                         +-------------+-------------+
                                       |
              Mode A: piggyback on telemetry uplinks (0.0 s stall)
              Mode D: dedicated duty-cycle-paced burst
                                       |
                                       v
        EU868 uplink, C = 3 channels, 1% duty cycle (g1)
                                       |
                                       v
                         +---------------------------+
                         |  Gateway (half-duplex)    |
                         |  RX2 downlink in g3 (10%) |
                         +-------------+-------------+
                                       |
                                       v
                         +---------------------------+
                         |  Network/Join Server      |
                         |  anti-DCE tag filter      |
                         |  GF(2^8) Gaussian elim.   |
                         |  ML-KEM decaps + ratchet  |
                         |  17 B KeyConfirm_NS       |
                         |  prev_epoch grace cache   |
                         +---------------------------+
```

```
.
|-- proverif/                 ProVerif 2.05 models and runner
|   |-- pq_drift.pv           secrecy, confirmation, anti-DCE, grace window, erasure
|   |-- pq_drift_fs.pv        post-quantum forward secrecy
|   |-- pq_drift_pcs.pv       post-compromise security
|   |-- run_proverif.sh       runs all three and prints the Table II summary
|   |-- proverif_results.log  reference output
|   `-- table_proverif.tex    Table II as printed in the paper
|-- ns3-pqdrift/              ns-3.48 + signetlabdei/lorawan + liboqs simulator
|   |-- pq-drift-iotj-sim.cc  S-RLNC codec, Mode A, Mode D, SCHC ARQ, blocking baseline, anti-DCE
|   |-- bench_mlkem_rlnc.c    standalone liboqs + GF(2^8) S-RLNC benchmark
|   |-- setup.sh              fetches and builds the pinned dependencies
|   |-- run_all_ns3.sh        regenerates the CSV datasets
|   `-- Dockerfile            Ubuntu 24.04 image with ProVerif, ns-3, lorawan, liboqs, Python
|-- analysis/
|   |-- verify_theorems.py    Theorems 1-3 and the Networking Letters baseline points
|   |-- generate_figures.py   Figures 1-6 from data/*.csv
|   |-- summarize_results.py  tabular summaries of the datasets
|   |-- requirements.txt
|   `-- data/                 seven reference CSV datasets
|-- figures/                  generated vector PDFs
|-- LICENSE                   MIT
`-- CITATION.cff
```

## Quick start (under 10 minutes for proofs, analysis, and figures)

```bash
git clone https://github.com/imdipul/pq-drift.git
cd pq-drift

# 1. Formal verification (ProVerif 2.05): 10/10 queries true, 10/10 reachability checks false
./proverif/run_proverif.sh

# 2. Analytical checks of Theorems 1-3
python3 -m pip install -r analysis/requirements.txt
python3 analysis/verify_theorems.py

# 3. Regenerate Figures 1-6 from the reference CSVs
python3 analysis/generate_figures.py
```

### Full ns-3.48 simulation (optional, longer)

```bash
# Ubuntu packages: build-essential cmake ninja-build git libssl-dev pkg-config
./ns3-pqdrift/setup.sh                 # pins ns-3.48 d2add90, lorawan 723a88a, liboqs 3868cd0
KEEP_REFERENCE=1 ./ns3-pqdrift/run_all_ns3.sh   # writes analysis/data_regenerated/
```

### Docker

```bash
docker build -f ns3-pqdrift/Dockerfile -t pq-drift .
docker run --rm pq-drift
```

The image runs the ProVerif checks, the theorem checks, figure generation, and the ns-3 sweeps
(written to `analysis/data_regenerated/`).

## Theorem / figure to script mapping

| Paper item | Script | Input | Output |
|---|---|---|---|
| Fig. 1 architecture | `analysis/generate_figures.py` | none (schematic) | `figures/fig1_architecture.pdf` |
| Theorem 1, Fig. 2 ALOHA stability | `analysis/verify_theorems.py`, `analysis/generate_figures.py` | `analysis/data/ns3_aloha_sweep.csv` | `figures/fig2_aloha_stability.pdf` |
| Fig. 3 completion-time CDF | `analysis/generate_figures.py` | `analysis/data/ns3_cdf_n500_per10.csv` | `figures/fig3_cdf_latency.pdf` |
| Theorem 2, Fig. 4 energy | `analysis/verify_theorems.py`, `analysis/generate_figures.py` | `analysis/data/ns3_energy_sweep.csv` | `figures/fig4_energy_breakdown.pdf` |
| Theorem 3, Fig. 5 gateway downlink | `analysis/verify_theorems.py`, `analysis/generate_figures.py` | `analysis/data/ns3_gateway_dl.csv` | `figures/fig5_gateway_downlink.pdf` |
| Fig. 6 ADR cell and anti-DCE | `analysis/generate_figures.py` | `analysis/data/ns3_adr_n1000.csv`, `analysis/data/ns3_dce_spoof.csv` | `figures/fig6_adr_dce.pdf` |
| Theorem 4, Table II ProVerif | `proverif/run_proverif.sh` | `proverif/*.pv` | Table II summary |
| liboqs + S-RLNC benchmark (200/200 bit-exact) | `ns3-pqdrift/bench_mlkem_rlnc.c` | none | `analysis/data/liboqs_rlnc_bench.csv` |
| Dataset regeneration | `ns3-pqdrift/run_all_ns3.sh` | simulator | `analysis/data/*.csv` |

## Pinned versions

| Component | Version / commit |
|---|---|
| ProVerif | 2.05 |
| ns-3 | 3.48, `d2add90b452d600cfb4859baed8e9ea633519447` |
| signetlabdei/lorawan | `723a88a694610c8d3ddc923383cd645a798814f1` |
| liboqs | `3868cd056eb4735cdf7ba5ecaf7176f8a56eb9b7` |

ProVerif wall-clock times depend on the host. The paper reports 462 ms in total.

## Citation

```bibtex
@article{poudel2026pqdrift,
  author  = {Dipul Poudel},
  title   = {{PQ-DRIFT}: Duty-Cycle-Amortized Rateless Post-Quantum Key Establishment for Multi-Device {LoRaWAN}},
  journal = {IEEE Internet of Things Journal},
  year    = {2026},
  note    = {Code: \url{https://github.com/imdipul/pq-drift}}
}

@article{poudel2026lnet,
  author  = {Dipul Poudel},
  title   = {Beyond Idealized Fragmentation: Duty-Cycle-Limited Completion Time of Post-Quantum Handshakes over {LoRaWAN}},
  journal = {IEEE Networking Letters},
  year    = {2026},
  doi     = {10.1109/LNET.2026.3745920}
}
```

## License

MIT License. See [LICENSE](LICENSE).
