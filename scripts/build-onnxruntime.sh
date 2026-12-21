#!/usr/bin/env bash
# Build the pinned CPU runtime into an isolated SDK without a system install.
set -euo pipefail
cd "$(dirname "$0")/.."
source_dir=ThirdParty/onnxruntime
build_dir="$PWD/build-ort"
if [[ ! -f "$source_dir/build.sh" ]]; then
    git submodule update --init -- "$source_dir"
fi
python3 "$source_dir/tools/ci_build/build.py" --build_dir "$build_dir" --config Release \
    --build_shared_lib --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}" --skip_tests
cmake --install "$build_dir/Release" --config Release --prefix "$build_dir/sdk"
