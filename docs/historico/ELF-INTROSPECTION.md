# Stage 30: ELF image introspection

Physical stage 29.1: internal 258017, legacy 623/123, guest 662/84; 23 native fixtures, 31 Python passes, six skipped. Physical NVRM caps 0x7.

Adds exact dladdr (libdl GLIBC_2.3.3) and dl_iterate_phdr (libc GLIBC_2.2.5). Expected two additional bindings from earlier inventory: guest 664/82, legacy 625/121. Image parser preserves original program header bytes and validated export sizes; registry registers actual load biases, mapping spans and bounded copied ELF headers. dladdr matches PT_LOAD bytes only, identifies known export ranges or exact zero-size symbols, and returns no symbol for unknown addresses within a module. Header callbacks run outside lock and can reenter lookup. Callback size deliberately reports only the historic 32-byte prefix; modern TLS/adds/subs fields not supplied. No host dyld image disclosure. Header pointers refer to stable metadata copies, not original mapped header addresses. Reset requires quiescence; no dynamic unload. The RW gate verifies header bytes and real PT_LOAD address queries for every image. Vendor execution remains disabled.

Weak unresolved imports remain unresolved pending exact use/relocation review; no blanket nulling or dummy callbacks. No NVRM changes or reference-driver modifications. Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
