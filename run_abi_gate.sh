#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
case "$(uname -s)" in
 Darwin) ext=dylib;;
 Linux) ext=so;;
 *) echo "Unsupported host" >&2; exit 2;;
esac
bash native/build_tls_runtime.sh
bash native/build_abi_runtime.sh
bash native/tests/test_abi_runtime.sh
test -s "build/libnvg_abi.$ext"
python3 native_bind.py \
  --driver-dir vendor-local/620.70.06 \
  --inventory icd-report.json \
  --extra-inventory eglcore-report.json \
  --tls-runtime "build/libnvg_tls.$ext" \
  --abi-runtime "build/libnvg_abi.$ext" \
  --output full-bind-abi.json
python3 native_bind.py \
  --driver-dir vendor-local/620.70.06 \
  --inventory icd-report.json \
  --extra-inventory eglcore-report.json \
  --tls-runtime "build/libnvg_tls.$ext" \
  --abi-runtime "build/libnvg_abi.$ext" \
  --guest-fd \
  --output full-bind-guest.json
python3 native_bind.py \
  --driver-dir vendor-local/620.70.06 \
  --inventory icd-report.json \
  --extra-inventory eglcore-report.json \
  --tls-runtime "build/libnvg_tls.$ext" \
  --abi-runtime "build/libnvg_abi.$ext" \
  --guest-fd --worker-rw \
  --output full-bind-worker-rw.json
python3 -m unittest discover -s tests -v
python3 elf_exec_preflight.py --driver-dir vendor-local/620.70.06 --inventory icd-report.json --extra-inventory eglcore-report.json --output elf-exec-preflight.json
