# PQ-DRIFT reproducibility image: ProVerif 2.05, ns-3.48, signetlabdei/lorawan, liboqs, Python.
# Build from the repository root:
#   docker build -f ns3-pqdrift/Dockerfile -t pq-drift .
# Run everything:
#   docker run --rm pq-drift
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build git ca-certificates curl pkg-config \
      libssl-dev libgmp-dev libgtk-3-dev graphviz \
      opam m4 \
      python3 python3-numpy python3-scipy python3-matplotlib \
      time \
    && rm -rf /var/lib/apt/lists/*

# ProVerif 2.05 (opam package proverif 2.05)
RUN opam init --disable-sandboxing --bare -y \
    && opam switch create pv ocaml-base-compiler.4.14.2 -y \
    && opam install -y proverif.2.05 \
    && ln -s "$(opam var bin)/proverif" /usr/local/bin/proverif

WORKDIR /pq-drift
COPY . /pq-drift
RUN chmod +x proverif/run_proverif.sh ns3-pqdrift/setup.sh ns3-pqdrift/run_all_ns3.sh \
    && ./ns3-pqdrift/setup.sh

CMD ["bash", "-lc", "./proverif/run_proverif.sh && python3 analysis/verify_theorems.py && python3 analysis/generate_figures.py && KEEP_REFERENCE=1 ./ns3-pqdrift/run_all_ns3.sh"]
