#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../build
case "$(uname -s)" in
 Darwin)
   [[ $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
   compiler=(xcrun --sdk macosx clang -arch x86_64)
   # the id build_inproc.sh used to set afterwards: built alone (build-independent.sh test), the dylib kept the
   # temporary file's name and make_bundle.sh refused it (NVGB_BAD ... ../build/libnvg_abi.dylib.tmp.<pid>)
   opts=(-dynamiclib -install_name @loader_path/libnvg_abi.dylib)
   iconv_lib=(-liconv)
   nvrm_lib=(-DNVG_UVM_IOKIT -framework IOKit -framework CoreFoundation)
   out=../build/libnvg_abi.dylib
   ;;
 Linux)
   compiler=(cc)
   opts=(-shared -fPIC)
   iconv_lib=()
   nvrm_lib=()
   out=../build/libnvg_abi.so
   ;;
 *) echo "Unsupported host" >&2; exit 2;;
esac
tmp="$out.tmp.$$"
trap 'rm -f "$tmp"' EXIT
echo "Building ABI runtime: $out"
"${compiler[@]}" --version
"${compiler[@]}" -std=c11 -O2 -fno-builtin -fno-fast-math -frounding-math -ftrapping-math -Wall -Wextra -Werror "${opts[@]}" -pthread linux_runtime.c pthread_bridge.c thread_bridge.c numeric_bridge.c fs_bridge.c stdio_bridge.c link_bridge.c fd_vm_bridge.c vfd.c guest_fd.c uvm_fd.c fs_guard.c guest_consumers.c guest_events.c guest_entry.c signal_bridge.c sem_bridge.c text_time_bridge.c path_bridge.c system_bridge.c locale_bridge.c random_bridge.c process_bridge.c jump_bridge.c spawn_bridge.c syscall_bridge.c fault_bridge.c pending_guard.c backtrace_bridge.c fork_bridge.c fork_exec_bridge.c optional_bridge.c unwind_bridge.c nvrm_backend.c rmt_xnvg.c rmt_table.c -lm "${iconv_lib[@]}" "${nvrm_lib[@]}" -o "$tmp"
test -s "$tmp"
if [ "$(printenv NVG_BUILD_ONLY || echo 0)" != 1 ]; then
python3 - "$tmp" <<'PY'
import ctypes
import sys
from pathlib import Path
lib = ctypes.CDLL(str(Path(sys.argv[1]).resolve()))
for name in ('malloc','calloc','realloc','free','malloc_usable_size','posix_memalign','errno_location','clock_gettime','gettimeofday','pthread_mutex_init','pthread_mutex_lock','pthread_mutex_unlock','pthread_mutex_trylock','pthread_mutex_destroy','pthread_mutexattr_init','pthread_mutexattr_destroy','pthread_mutexattr_settype','pthread_mutexattr_setprotocol','pthread_condattr_init','pthread_condattr_destroy','pthread_rwlock_init','pthread_rwlock_destroy','pthread_rwlock_rdlock','pthread_rwlock_wrlock','pthread_rwlock_unlock','pthread_cond_init','pthread_cond_destroy','pthread_cond_wait','pthread_cond_timedwait','pthread_cond_signal','pthread_cond_broadcast','pthread_condattr_setclock','pthread_once','pthread_self','pthread_create','pthread_join','pthread_detach','pthread_key_create','pthread_key_delete','pthread_setspecific','pthread_getspecific','pthread_attr_init','pthread_attr_destroy','pthread_attr_setstacksize','acos','asin','atan','cos','cosh','erf','exp','exp2','log','log10','log1p','log2','sin','sinh','sqrt','tan','tanh','acosf','cosf','expf','log2f','logf','sinf','sqrtf','tanf','atan2','fmod','pow','fmodf','powf','ceil','fabs','floor','logb','round','trunc','ceilf','floorf','truncf','finite','fmax','frexp','ldexp','modf','sincos','sincosf','feclearexcept','fetestexcept','strtol','strtoul','strtoll','strtoull','strtod','strtof','strdup','time','__xstat','__xstat64','__fxstat','__fxstat64','__lxstat','__lxstat64','opendir','readdir','closedir','dirfd','scandir','scandir64','alphasort','alphasort64','fopen','fopen64','fdopen','fclose','fread','fwrite','ferror','feof','fflush','fgets','fileno','ftell','ftello','ftello64','fseek','fseeko','fseeko64','rewind','putc','getc','_IO_putc','_IO_getc','fputc','fputs','puts','putchar','ungetc','putwc','getwc','ungetwc','printf','fprintf','vfprintf','snprintf','vsnprintf','sprintf','vsprintf','sscanf','__isoc99_sscanf','__isoc99_fscanf','stdio_slot','dlopen','dlsym','dlvsym','dlclose','dlerror','__cxa_atexit','__cxa_finalize','link_register','link_export','link_freeze','link_reset','dup','pipe','ftruncate','ftruncate64','mmap','mmap64','munmap','mprotect','mlock','munlock','madvise','posix_madvise','read','write','close','lseek','lseek64','fcntl'):
    getattr(lib,'nvg_'+name)
from sys import path
path.insert(0,'..')
from abi_support import ABI
ABI(sys.argv[1],guest_fd=True)
ABI(sys.argv[1],guest_fd=True,isolated_worker=True)
ABI(sys.argv[1])
for name in ('guest_stdio_init','guest_stdio_shutdown','guest_stdio_slot'):
    getattr(lib,'nvg_'+name)
for name in ('nvrm_start','nvrm_stop','nvrm_stats'):
    getattr(lib,'nvg_'+name)
for name in ('_Unwind_RaiseException','_Unwind_Resume','_Unwind_Resume_or_Rethrow','_Unwind_DeleteException','_Unwind_GetLanguageSpecificData','_Unwind_GetRegionStart','_Unwind_GetIPInfo','_Unwind_SetGR','_Unwind_SetIP','_Unwind_GetDataRelBase','_Unwind_GetTextRelBase','__popcountdi2','unwind_register_image'):
    getattr(lib,'nvg_'+name)
print("ABI_RUNTIME_LOAD PASS: required native exports and guest profile")
PY
else
  echo "ABI_RUNTIME_LOAD SKIPPED: NVG_BUILD_ONLY=1 (compile-only phase)"
fi
mv -f "$tmp" "$out"
# Stage 149: the child of a guest fork that only execs (fork_exec_bridge.c), found next to the ABI runtime.
"${compiler[@]}" -std=c11 -O2 -Wall -Wextra -Werror nvg_exec_child.c -o ../build/nvg-exec-child
echo "ABI_RUNTIME_BUILD PASS: $(cd ../build && pwd)/$(basename "$out")"
