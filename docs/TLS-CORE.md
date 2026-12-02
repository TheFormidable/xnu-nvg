# Core and GPUComp milestone

Owner's physical report: 10142 internal relocations, 22 host address bindings, 215 pending, no executable mappings. Core inventory adds libnvidia-eglcore (33,248,816 bytes) and libnvidia-gpucomp (129,762,832 bytes), both with PT_TLS and five R_X86_64_DTPMOD64 entries each. GPUComp exports nvGetCompilerInterface; core imports it. This is not a published standalone compiler API. Four unique DSOs, 258763 relocations total as reported by readelf. No observed runtime dlopen calls.

This revision accepts bounded PT_TLS templates and models module IDs and local TLS relocations in both offline and native RW passes. Unsupported symbol scope is pending, not guessed. No __tls_get_addr implementation is wired, no per-thread TLS storage is allocated by the loader, and IDs are local to the report. No constructor or vendor code executes. Core missing ICD exports is expected.

```sh
python3 native_bind.py --driver-dir vendor-local/620.70.06 --inventory icd-report.json --extra-inventory eglcore-report.json --output full-bind.json
python3 -m unittest discover -s tests -v
```

Next: implement the dynamic TLS runtime and test independent thread storage on synthetic ELF fixtures before enabling vendor execution; map remaining libc and pthread ABI; validate dependency scopes, weak/versioned bindings and memory protections. The merged inventory is explicitly supplied, not an observed dynamic loading trace.
