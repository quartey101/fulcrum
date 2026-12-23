#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
if [[ ! -x build/release/fulcrum_exchange ]]; then
    cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DFULCRUM_BUILD_TESTS=OFF -DFULCRUM_BUILD_BENCHMARKS=OFF
fi
cmake --build build/release --parallel 4 --target fulcrum_exchange fulcrum fulcrum_validate
python3 tools/research.py --evidence examples/evidence
echo "Select Connect live in Vantage. Press Control-C here to end the session."
exec python3 -B vantage/serve.py --port 0 --open
