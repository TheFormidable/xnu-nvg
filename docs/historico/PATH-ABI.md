# Stage 25: ordinary paths and guest descriptor-aware filesystem operations

Physical stage 24: internal=258017; legacy host=537 pending=209; guest host=576 pending=170. 18 native fixtures and 25 Python tests passed, six skipped. NVRM control probe passed.

Fifteen exact libc interfaces: unlink/remove/mkdir/symlink/chmod/chown/chdir/access/readlink/getcwd/dirname/flock/mkstemp, realpath GLIBC_2.3, faccessat GLIBC_2.4. Guest profile redirects faccessat, flock and mkstemp to the guest fd namespace. Native errno translated, Linux AT flags explicit. realpath allocated output uses the same host allocator; non-null caller buffer assumes Linux PATH_MAX 4096. Guest temporary files roll back on import failure. flock uses open-file-description locks and temporary duplicate pins. lockf code is not bound because POSIX process-associated record locks can be released by closing any duplicate. No device-node creation, synthetic NVIDIA paths, statfs or allocation support yet.

Ordinary pathname semantics refer to the host filesystem, not a sandbox or virtual Linux filesystem. chdir affects the process; guest execution will require isolation. Linux/Darwin permissions, ACLs and filesystem-specific behavior may differ. No new GPU commands or vendor execution. reference-driver untouched. Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
