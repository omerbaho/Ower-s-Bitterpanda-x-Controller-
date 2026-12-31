#!/bin/sh
# Makes src/hub/kbm_builtin_gen.[ch] out of data/ and tools/, both from PS5 Control Hub.
set -e
cd "$(dirname "$0")"
mkdir -p src && cp ../src/hub/kbm_keys.c src/
python3 tools/gen_builtin.py
cp src/kbm_builtin_gen.[ch] ../src/hub/
rm -rf src data/BUILTIN_REPORT.txt data/PROFILES*.md
