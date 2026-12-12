# Native binding milestone

Physical report from the owner: 10,142 simulated relocations applied out of 10,379; 237 pending entries, 167 unique symbols (163 strong and four weak). EGL: 7,887 applied / 104 pending; GLSI: 2,255 / 133. Both DT_INIT present, no init array entries, no constructors executed. Runtime string hints include libnvidia-eglcore.so.620.70.06 and libcuda.so.1; GLSI includes X11/XCB hints. They are not observed runtime calls.

native_bind.py allocates real anonymous RW memory, relocates internal pointers using actual base addresses, parses GNU version requirements and maps a deliberately small pure-C allowlist from libc to the native process. It verifies mapped bytes and releases every mapping. No executable vendor mapping, no constructor, no kernel call. Unresolved weak symbols remain unresolved. Host address binding is not evidence of successful runtime calls.

Run:
```sh
python3 native_bind.py --driver-dir vendor-local/620.70.06 --inventory icd-report.json --output native-bind.json
python3 nvprovk.py --driver-dir vendor-local/620.70.06 --icd libnvidia-eglcore.so.620.70.06 --output eglcore-report.json
```
The second command inventories the hinted core library separately; missing ICD entry points there are expected (it is not the EGL ICD). The first report provides exact GNU version/provider pairs and ABI categories. Next: native ABI shims for pthread objects, Linux errno, filesystem and device descriptors; full dynamic closure; executable fixture gate before attempting vendor code. No unsupported functions return fake success.
