# Native execution fixture and real TLS templates

The owner's four-DSO RW test reported 258017 internal relocations, 50 native addresses, and 696 pending. The separate TLS C fixture passed on macOS. 11 Python tests passed, six Linux-specific tests skipped.

This revision adds a deliberately fixed synthetic ELF executable test. It constructs its own tiny ELF64 image, resolves two TLS relocations and one import to the project C runtime, maps code RX and data RW, then calls the fixture and checks results on two threads. It accepts no vendor path. If the OS denies RX mapping, stop; do not change SIP or AMFI.

The optional --tls-runtime argument to native_bind registers actual relocated TLS templates, checks per-thread storage and binds only the exact ld-linux-x86-64.so.2 / GLIBC_2.3 __tls_get_addr imports to the runtime address. Vendor mappings remain RW/NX. Other bindings remain pending. A successful report does not authorize vendor execution.

```sh
bash native/build_tls_runtime.sh
python3 elf_exec_fixture.py
python3 native_bind.py --driver-dir vendor-local/620.70.06 --inventory icd-report.json --extra-inventory eglcore-report.json --tls-runtime build/libnvg_tls.dylib --output full-bind-tls.json
```

The C runtime registry is process-lifetime and frozen after registration. Separate CLI processes must be used for each fixture and report. This is not a generic dynamic linker; no TLS static model, vendor constructors, direct system calls, dlopen, or GPU access are enabled.
