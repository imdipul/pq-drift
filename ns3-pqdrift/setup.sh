#!/usr/bin/env bash
# Build the pinned PQ-DRIFT simulation stack:
#   ns-3.48                 d2add90b452d600cfb4859baed8e9ea633519447
#   signetlabdei/lorawan    723a88a694610c8d3ddc923383cd645a798814f1
#   liboqs                  3868cd056eb4735cdf7ba5ecaf7176f8a56eb9b7
#
# Usage: ./ns3-pqdrift/setup.sh
# Dependencies are installed under ns3-pqdrift/.deps (override with PQDRIFT_DEPS=/path).
# System packages needed (Ubuntu 22.04/24.04):
#   build-essential cmake ninja-build git python3 libssl-dev pkg-config
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEPS="${PQDRIFT_DEPS:-$HERE/.deps}"
NS3_COMMIT=d2add90b452d600cfb4859baed8e9ea633519447
LORAWAN_COMMIT=723a88a694610c8d3ddc923383cd645a798814f1
LIBOQS_COMMIT=3868cd056eb4735cdf7ba5ecaf7176f8a56eb9b7
JOBS="${JOBS:-$(nproc)}"

mkdir -p "$DEPS"

fetch() {  # url dir commit
  if [ ! -d "$2/.git" ]; then
    git clone --quiet "$1" "$2"
  fi
  git -C "$2" fetch --quiet origin "$3" || true
  git -C "$2" checkout --quiet "$3"
  echo "  $2 @ $(git -C "$2" rev-parse --short HEAD)"
}

echo "[1/5] Fetching pinned sources..."
fetch https://github.com/nsnam/ns-3-dev-git.git "$DEPS/ns-3.48" "$NS3_COMMIT"
fetch https://github.com/signetlabdei/lorawan.git "$DEPS/lorawan" "$LORAWAN_COMMIT"
fetch https://github.com/open-quantum-safe/liboqs.git "$DEPS/liboqs" "$LIBOQS_COMMIT"

echo "[2/5] Building liboqs..."
cmake -S "$DEPS/liboqs" -B "$DEPS/liboqs/build" -GNinja \
  -DCMAKE_BUILD_TYPE=Release -DOQS_DIST_BUILD=ON \
  -DCMAKE_INSTALL_PREFIX="$DEPS/liboqs-install" >/dev/null
cmake --build "$DEPS/liboqs/build" -j "$JOBS" >/dev/null
cmake --install "$DEPS/liboqs/build" >/dev/null

echo "[3/5] Installing the lorawan module and the PQ-DRIFT simulator..."
rm -rf "$DEPS/ns-3.48/src/lorawan"
mkdir -p "$DEPS/ns-3.48/src/lorawan"
(cd "$DEPS/lorawan" && git archive HEAD) | tar -x -C "$DEPS/ns-3.48/src/lorawan"
mkdir -p "$DEPS/ns-3.48/scratch/pq-drift"
cp "$HERE/pq-drift-iotj-sim.cc" "$DEPS/ns-3.48/scratch/pq-drift/"
cat > "$DEPS/ns-3.48/scratch/pq-drift/CMakeLists.txt" <<CMAKE
build_exec(
  EXECNAME pq-drift-iotj-sim
  EXECNAME_PREFIX scratch_pq-drift_
  SOURCE_FILES pq-drift-iotj-sim.cc
  LIBRARIES_TO_LINK \${ns3-libs} \${ns3-contrib-libs} $DEPS/liboqs-install/lib/liboqs.so crypto
  EXECUTABLE_DIRECTORY_PATH \${CMAKE_OUTPUT_DIRECTORY}/scratch/pq-drift/
)
target_include_directories(scratch_pq-drift_pq-drift-iotj-sim PRIVATE $DEPS/liboqs-install/include)
set_target_properties(scratch_pq-drift_pq-drift-iotj-sim PROPERTIES
  BUILD_RPATH "$DEPS/liboqs-install/lib"
)
CMAKE

echo "[4/5] Configuring and building ns-3.48 (release)..."
(cd "$DEPS/ns-3.48" && ./ns3 configure --build-profile=optimized --disable-examples --disable-tests >/dev/null && ./ns3 build -j "$JOBS" >/dev/null)

echo "[5/5] Building the standalone liboqs + GF(256) S-RLNC benchmark..."
gcc -O2 -o "$HERE/bench_mlkem_rlnc" "$HERE/bench_mlkem_rlnc.c" \
  -I"$DEPS/liboqs-install/include" -L"$DEPS/liboqs-install/lib" -loqs -lcrypto \
  -Wl,-rpath,"$DEPS/liboqs-install/lib"

BIN="$(ls "$DEPS"/ns-3.48/build/scratch/pq-drift/ns3*-pq-drift-iotj-sim-* 2>/dev/null | head -1)"
echo
echo "Setup complete."
echo "  simulator : ${BIN:-not found}"
echo "  next      : ./ns3-pqdrift/run_all_ns3.sh"
