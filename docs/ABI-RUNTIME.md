# ABI runtime gate 1

Owner's Intel macOS test: fixed ELF execution fixture passed; 258017 internal relocations, 52 native bindings, 694 pending. EGLCore TLS 56 bytes / alignment 16, GPUComp 160 bytes / alignment 8, both tested with independent thread templates. No NVIDIA constructors or GPU commands executed.

Add opt-in native allocator family, Linux thread-local errno, Linux x86-64 timespec/timeval conversion, clocks 0..3, and an exact provider/version allowlist of narrow string/identity functions. Unknown clock IDs and legacy timezone output are rejected. Other libc functions must not be mixed with this errno model without review; no compatibility claim for direct Linux syscalls. No general pthread, device, FILE, signal, locale or dynamic-loader support. Native RW vendor mappings remain nonexecutable.

Run on macOS:
```sh
bash native/build_abi_runtime.sh
bash native/test_abi_runtime.sh
python3 native_bind.py --driver-dir vendor-local/620.70.06 --inventory icd-report.json --extra-inventory eglcore-report.json --tls-runtime build/libnvg_tls.dylib --abi-runtime build/libnvg_abi.dylib --output full-bind-abi.json
python3 -m unittest discover -s tests -v
```
The standalone test calls native wrappers, not NVIDIA code. Runtime address resolution is not proof of vendor compatibility.
