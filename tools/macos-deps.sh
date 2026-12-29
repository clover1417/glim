#!/usr/bin/env bash
# Use the same Qt and OCR builds on both CPUs. Homebrew dropped Intel bottles.
set -euo pipefail
case $(uname -m) in
    arm64) platform=osx-arm64; digest=9288bb5412a65b1f71ee0651292750fe53c91bd49561707a5d4d164d6afdeb6f ;;
    x86_64) platform=osx-64; digest=535116f6c9ef426f43ca9500615954951fc6f0664f98d43f0d20bc02d6ee8acf ;;
    *) echo "No macOS runtime for $(uname -m)" >&2; exit 1 ;;
esac
prefix=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
export MAMBA_ROOT_PREFIX="$prefix.cache"
mkdir -p "$MAMBA_ROOT_PREFIX"
cd "$MAMBA_ROOT_PREFIX"
curl -fsSL "https://conda.anaconda.org/conda-forge/$platform/micromamba-2.10.0-1.tar.bz2" -o micromamba.tar.bz2
echo "$digest  micromamba.tar.bz2" | shasum -a 256 -c -
tar -xjf micromamba.tar.bz2 bin/micromamba
# The default archive build also links LZO. Glim does not need that codec.
bin/micromamba create -y --no-rc -p "$prefix" -c conda-forge \
    qt6-main=6.11.3 tesseract=5.5.6 librsvg=2.62.4 'libarchive=*=lgpl_*'
