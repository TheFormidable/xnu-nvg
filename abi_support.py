"""Exact-version allowlist for native ABI adapters, not a general glibc."""
import ctypes as C
from pathlib import Path
BASE='GLIBC_2.2.5'
WEAK_REVIEWED=set('pthread_once pthread_rwlock_rdlock pthread_rwlock_wrlock pthread_rwlock_unlock __pthread_key_create'.split())
WRAPPED={
    ('libdl.so.2','GLIBC_2.3.3','dladdr'):'nvg_dladdr',
    ('libc.so.6',BASE,'dl_iterate_phdr'):'nvg_dl_iterate_phdr',
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'rand srand'.split()},
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'localtime localtime_r strftime'.split()},
    **{('libc.so.6','GLIBC_2.3',n):'nvg_'+n for n in '__strftime_l __wcsftime_l'.split()},
    **{('libc.so.6',BASE,n):'nvg_'+n for n in '__newlocale __duplocale __freelocale __strtod_l __strtof_l wcstoul __strcoll_l __wcscoll_l __strxfrm_l __wcsxfrm_l __towlower_l __towupper_l __wctype_l __iswctype_l __nl_langinfo_l mbrtowc wcrtomb mbsnrtowcs mbsrtowcs wcsnrtombs iconv_open iconv iconv_close'.split()},
    **{('libc.so.6','GLIBC_2.3',n):'nvg_'+n for n in '__uselocale strtold_l'.split()},
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'sysconf get_nprocs getenv uname gethostname getlogin_r getrlimit getrusage getpwuid_r getpwnam_r'.split()},
    ('libc.so.6','GLIBC_2.6','__sched_cpucount'):'nvg___sched_cpucount',
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'unlink remove mkdir symlink chmod chown chdir access readlink getcwd dirname flock mkstemp'.split()},
    ('libc.so.6','GLIBC_2.3','realpath'):'nvg_realpath',
    ('libc.so.6','GLIBC_2.4','faccessat'):'nvg_faccessat',
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'dgettext bind_textdomain_codeset fnmatch sched_get_priority_min sched_get_priority_max sched_getscheduler strcasecmp strncasecmp strcoll strtok tolower toupper isalpha isalnum isdigit isspace isxdigit isprint islower isupper iswalpha iswdigit btowc wctob __ctype_get_mb_cur_max strerror strerror_r strsignal sched_yield usleep clock'.split()},
    ('libpthread.so.0',BASE,'nanosleep'):'nvg_nanosleep',
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in 'sem_init sem_destroy sem_post sem_wait sem_trywait sem_timedwait sem_getvalue'.split()},
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'sigemptyset sigfillset sigaddset sigdelset sigismember sigprocmask'.split()},
    ('libpthread.so.0',BASE,'pthread_sigmask'):'nvg_pthread_sigmask',
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'dup pipe ftruncate ftruncate64 mmap mmap64 munmap mprotect mlock munlock madvise posix_madvise'.split()},
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in 'read write close lseek lseek64 fcntl'.split()},
    **{('libdl.so.2',BASE,n):'nvg_'+n for n in 'dlopen dlsym dlvsym dlclose dlerror'.split()},
    ('libc.so.6',BASE,'__cxa_atexit'):'nvg___cxa_atexit',
    ('libc.so.6',BASE,'__cxa_finalize'):'nvg___cxa_finalize',
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'fopen fopen64 fdopen fclose fread fwrite ferror feof fflush fgets fileno ftell ftello ftello64 fseek fseeko fseeko64 rewind putc getc _IO_putc _IO_getc fputc fputs puts putchar ungetc putwc getwc ungetwc printf fprintf vfprintf snprintf vsnprintf sprintf vsprintf sscanf'.split()},
    **{('libc.so.6','GLIBC_2.7',n):'nvg_'+n for n in '__isoc99_sscanf __isoc99_fscanf'.split()},
    **{('libc.so.6',BASE,n):'nvg_'+n for n in '__xstat __xstat64 __fxstat __fxstat64 __lxstat __lxstat64 opendir readdir closedir dirfd scandir scandir64 alphasort alphasort64'.split()},
    **{('libm.so.6',BASE,n):'nvg_'+n for n in 'acos asin atan cos cosh erf exp exp2 log log10 log1p log2 sin sinh sqrt tan tanh acosf cosf expf log2f logf sinf sqrtf tanf atan2 fmod pow fmodf powf ceil fabs floor logb round trunc ceilf floorf truncf finite fmax frexp ldexp modf sincos sincosf feclearexcept fetestexcept'.split()},
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'strtol strtoul strtoll strtoull strtod strtof strdup time'.split()},
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in 'pthread_once pthread_self pthread_create pthread_join pthread_detach pthread_key_create pthread_key_delete pthread_setspecific pthread_getspecific pthread_attr_init pthread_attr_destroy pthread_attr_setstacksize'.split()},
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in 'pthread_condattr_init pthread_condattr_destroy pthread_rwlock_init pthread_rwlock_destroy pthread_rwlock_rdlock pthread_rwlock_wrlock pthread_rwlock_unlock'.split()},
    **{('libpthread.so.0','GLIBC_2.3.2',n):'nvg_'+n for n in 'pthread_cond_init pthread_cond_destroy pthread_cond_wait pthread_cond_timedwait pthread_cond_signal pthread_cond_broadcast'.split()},
    ('libpthread.so.0','GLIBC_2.3.3','pthread_condattr_setclock'):'nvg_pthread_condattr_setclock',
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in 'pthread_mutex_init pthread_mutex_destroy pthread_mutex_lock pthread_mutex_trylock pthread_mutex_unlock pthread_mutexattr_init pthread_mutexattr_destroy pthread_mutexattr_settype'.split()},
    ('libpthread.so.0','GLIBC_2.4','pthread_mutexattr_setprotocol'):'nvg_pthread_mutexattr_setprotocol',
    **{('libc.so.6',BASE,n):'nvg_'+n for n in
       'malloc calloc realloc free malloc_usable_size posix_memalign gettimeofday'.split()},
    ('libpthread.so.0',BASE,'__pthread_key_create'):'nvg_pthread_key_create',
    ('libc.so.6',BASE,'__errno_location'):'nvg_errno_location',
    ('libpthread.so.0',BASE,'__errno_location'):'nvg_errno_location',
    ('librt.so.1',BASE,'clock_gettime'):'nvg_clock_gettime',
    ('libc.so.6',BASE,'clock_gettime'):'nvg_clock_gettime',
}
# Stateless functions or functions whose entire object layout is identical on LP64 x86-64.
# No FILE, pthread objects, flags, descriptors, arbitrary syscalls, or variadic calls.
DIRECT_ABI=set('getpid getuid geteuid getgid getegid getpagesize stpcpy strncat strnlen strpbrk strtok_r qsort bsearch wcslen wcsncmp wcscmp wmemcpy wmemmove wmemset wmemchr'.split())
# All previously bound descriptor producers/consumers switch as a single profile.
# No fallback to native descriptor entry points for migrated names.
_GUEST_NAMES={
    **{n:'nvg_guest_'+n for n in 'read write close lseek ftruncate mmap munmap fopen fdopen fclose fileno opendir closedir dirfd socket socketpair send recv shutdown poll select bind connect listen accept setsockopt sendmsg recvmsg dup2 pipe2 printf puts putchar fflush writev flock mkstemp faccessat'.split()},
    **{n:'nvg_guest_'+target for n,target in {
        'open':'open_abi','open64':'open_abi','openat':'openat_abi','openat64':'openat_abi',
        'dup':'dup_abi','pipe':'pipe_abi','fcntl':'fcntl_abi','fcntl64':'fcntl_abi',
        'lseek64':'lseek','ftruncate64':'ftruncate','mmap64':'mmap',
        'fopen64':'fopen','__fxstat':'fxstat','__fxstat64':'fxstat'
    }.items()}
}
GUEST_WRAPPED={key:_GUEST_NAMES.get(key[2],value) for key,value in WRAPPED.items()}
# Historic x86-64 glibc public ABI versions, restricted to exact tuples.
for name in 'open open64 read write close dup dup2 pipe fcntl lseek lseek64 ftruncate ftruncate64 mmap mmap64 poll select socket socketpair send recv shutdown bind connect listen accept setsockopt sendmsg recvmsg'.split():
    GUEST_WRAPPED[('libc.so.6',BASE,name)]=_GUEST_NAMES[name]
for name in 'open open64 read write close fcntl lseek lseek64 poll select socket socketpair send recv shutdown bind connect listen accept setsockopt sendmsg recvmsg'.split():
    GUEST_WRAPPED[('libpthread.so.0',BASE,name)]=_GUEST_NAMES[name]
for provider in ('libc.so.6','libpthread.so.0'):
    for name in ('openat','openat64'):
        GUEST_WRAPPED[(provider,'GLIBC_2.4',name)]=_GUEST_NAMES[name]
GUEST_WRAPPED[('libc.so.6',BASE,'ioctl')]='nvg_guest_ioctl_abi'
GUEST_WRAPPED[('libc.so.6',BASE,'isatty')]='nvg_guest_isatty'
GUEST_WRAPPED[('libc.so.6','GLIBC_2.4','ppoll')]='nvg_guest_ppoll'
GUEST_WRAPPED[('libc.so.6',BASE,'writev')]=_GUEST_NAMES['writev']
GUEST_WRAPPED[('libc.so.6','GLIBC_2.9','pipe2')]=_GUEST_NAMES['pipe2']
GUEST_WRAPPED[('libc.so.6','GLIBC_2.28','fcntl64')]=_GUEST_NAMES['fcntl64']
# Only a dedicated disposable worker may select these non-returning calls.
# This profile is deliberately not selectable through native_bind.py.
WORKER_WRAPPED={
    ('libpthread.so.0',BASE,'fork'):'nvg_worker_fork',
    ('libc.so.6',BASE,'gnu_get_libc_version'):'nvg_worker_gnu_get_libc_version',
    ('libc.so.6',BASE,'execv'):'nvg_worker_execv',
    ('libc.so.6',BASE,'execve'):'nvg_worker_execve',
    ('libc.so.6',BASE,'mallinfo'):'nvg_worker_mallinfo',
    ('libc.so.6',BASE,'lockf'):'nvg_worker_lockf',
    ('libc.so.6',BASE,'memalign'):'nvg_memalign',
    ('libc.so.6','GLIBC_2.17','clock_gettime'):'nvg_clock_gettime',
    ('libc.so.6',BASE,'backtrace'):'nvg_worker_backtrace',
    ('libc.so.6','GLIBC_2.3.4','sched_getaffinity'):'nvg_worker_sched_getaffinity',
    ('libpthread.so.0','GLIBC_2.12','pthread_setname_np'):'nvg_worker_pthread_setname_np',
    ('libpthread.so.0','GLIBC_2.3.4','pthread_setaffinity_np'):'nvg_worker_pthread_setaffinity_np',
    ('libpthread.so.0',BASE,'pthread_getcpuclockid'):'nvg_worker_pthread_getcpuclockid',
    ('libpthread.so.0',BASE,'pthread_exit'):'nvg_worker_pthread_exit',
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in
       'pthread_equal pthread_attr_getstacksize pthread_attr_getdetachstate pthread_attr_setdetachstate pthread_mutexattr_gettype pthread_mutexattr_getpshared pthread_mutexattr_setpshared pthread_condattr_getpshared pthread_condattr_setpshared pthread_rwlock_tryrdlock pthread_rwlock_trywrlock'.split()},
    ('libpthread.so.0','GLIBC_2.4','pthread_mutexattr_getprotocol'):'nvg_pthread_mutexattr_getprotocol',
    ('libpthread.so.0','GLIBC_2.3.3','pthread_condattr_getclock'):'nvg_pthread_condattr_getclock',
    ('libc.so.6',BASE,'syscall'):'nvg_worker_syscall',
    ('libpthread.so.0',BASE,'sigaction'):'nvg_worker_sigaction',
    ('libc.so.6',BASE,'signal'):'nvg_worker_signal',
    ('libc.so.6',BASE,'kill'):'nvg_worker_kill',
    ('libdl.so.2','GLIBC_2.3.3','dladdr1'):'nvg_dladdr1',
    ('libc.so.6',BASE,'statfs'):'nvg_statfs',
    ('libc.so.6',BASE,'statfs64'):'nvg_statfs64',
    ('libc.so.6','GLIBC_2.10','fallocate64'):'nvg_worker_fallocate64',
    ('libc.so.6',BASE,'posix_fallocate'):'nvg_worker_posix_fallocate',
    **{('libc.so.6',BASE,n):'nvg_worker_'+n for n in 'posix_spawn posix_spawn_file_actions_init posix_spawn_file_actions_destroy posix_spawn_file_actions_adddup2 posix_spawn_file_actions_addopen'.split()},
    ('libc.so.6',BASE,'_setjmp'):'nvg_worker_setjmp',
    ('libpthread.so.0',BASE,'longjmp'):'nvg_worker_longjmp',
    ('libc.so.6',BASE,'__xmknod'):'nvg_worker_xmknod',
    ('libc.so.6',BASE,'alarm'):'nvg_worker_alarm',
    ('libpthread.so.0',BASE,'raise'):'nvg_worker_raise',
    ('libc.so.6',BASE,'setsid'):'nvg_worker_setsid',
    ('libpthread.so.0',BASE,'waitpid'):'nvg_worker_waitpid',
    ('libpthread.so.0',BASE,'wait'):'nvg_worker_wait',
    ('libc.so.6',BASE,'wait4'):'nvg_worker_wait4',
    ('libc.so.6',BASE,'setrlimit'):'nvg_worker_setrlimit',
    ('libc.so.6',BASE,'exit'):'nvg_worker_exit',
    ('libc.so.6',BASE,'_exit'):'nvg_worker__exit',
    ('libc.so.6',BASE,'abort'):'nvg_worker_abort',
}
class ABI:
    def __init__(self,path,guest_fd=False,isolated_worker=False):
        if isolated_worker and not guest_fd:
            raise ValueError('worker termination requires guest descriptor profile')
        self.lib=C.CDLL(str(Path(path).resolve(strict=True)))
        self.guest_fd=bool(guest_fd)
        self.wrapped=GUEST_WRAPPED if self.guest_fd else WRAPPED
        if isolated_worker:self.wrapped={**self.wrapped,**WORKER_WRAPPED}
        self.functions={key:getattr(self.lib,name) for key,name in self.wrapped.items()}
    def resolve_data(self,name,provider,version,size,binding=1):
        if binding!=1 or provider!='libc.so.6' or version!=BASE or size not in (0,8) or name not in ('stdin','stdout','stderr'):
            return None,'unresolved'
        slot=self.lib.nvg_guest_stdio_slot if self.guest_fd else self.lib.nvg_stdio_slot
        slot.argtypes=[C.c_uint];slot.restype=C.c_void_p
        return slot(('stdin','stdout','stderr').index(name)),'linux_abi:guest_stdio_pointer_slot' if self.guest_fd else 'linux_abi:stdio_pointer_slot'
    def resolve(self,name,provider,version,host,binding=1):
        if binding!=1 and not (binding==2 and version==BASE and ((provider=='libpthread.so.0' and name in WEAK_REVIEWED) or (provider=='libc.so.6' and name=='__cxa_finalize'))):return None,'unresolved'
        f=self.functions.get((provider,version,name))
        if f is not None:return C.cast(f,C.c_void_p).value,'linux_abi:'+self.wrapped[(provider,version,name)]
        if provider=='libc.so.6' and version==BASE and name in DIRECT_ABI:
            f=getattr(host,name,None)
            if f is not None:return C.cast(f,C.c_void_p).value,'host_libc_reviewed'
        return None,'unresolved'
# Stage 146: the extra imports of the optional libcuda.so.1 module (inproc_manifest.py --optional).
# Bound only by the optional manifest, never by the base closure or its ABI providers. Each target
# is native/optional_bridge.c (or a sibling bridge) with Linux semantics or a real Linux error.
OPTIONAL_WRAPPED={
    ('libc.so.6',BASE,'__assert_fail'):'nvg___assert_fail',
    # Stage 149 NGX probe (static libstdc++): secure_getenv is getenv unless the process is set-id
    ('libc.so.6','GLIBC_2.17','secure_getenv'):'nvg_secure_getenv',
    ('libc.so.6',BASE,'__getdelim'):'nvg___getdelim',
    ('libc.so.6','GLIBC_2.3.2','__register_atfork'):'nvg___register_atfork',
    ('libc.so.6','GLIBC_2.9','dup3'):'nvg_guest_dup3',
    ('libc.so.6','GLIBC_2.7','eventfd'):'nvg_optional_eventfd',
    ('libc.so.6',BASE,'execle'):'nvg_optional_execle',
    ('libc.so.6',BASE,'execvp'):'nvg_optional_execvp',
    ('libc.so.6',BASE,'fchmod'):'nvg_guest_fchmod',
    ('libc.so.6',BASE,'fscanf'):'nvg_fscanf',
    ('libc.so.6',BASE,'getopt_long'):'nvg_getopt_long',
    ('libc.so.6',BASE,'getsockopt'):'nvg_guest_getsockopt',
    ('libc.so.6',BASE,'mkfifo'):'nvg_mkfifo',
    ('libc.so.6',BASE,'mremap'):'nvg_optional_mremap',
    ('libc.so.6','GLIBC_2.3.3','nftw'):'nvg_optional_nftw',
    ('libc.so.6',BASE,'rename'):'nvg_rename',
    ('libc.so.6',BASE,'rmdir'):'nvg_rmdir',
    ('libc.so.6',BASE,'setenv'):'nvg_setenv',
    ('libc.so.6',BASE,'unsetenv'):'nvg_unsetenv',
    ('libc.so.6',BASE,'sysinfo'):'nvg_sysinfo',
    ('libc.so.6','GLIBC_2.8','timerfd_create'):'nvg_optional_timerfd_create',
    ('libc.so.6','GLIBC_2.8','timerfd_settime'):'nvg_optional_timerfd_settime',
    ('libdl.so.2',BASE,'dladdr'):'nvg_dladdr',
    ('libdl.so.2','GLIBC_2.3.4','dlmopen'):'nvg_dlmopen',
    ('libm.so.6',BASE,'lround'):'nvg_lround',
    ('libpthread.so.0',BASE,'msync'):'nvg_msync',
    ('libpthread.so.0',BASE,'pthread_attr_setstack'):'nvg_pthread_attr_setstack',
    ('libpthread.so.0',BASE,'pthread_kill'):'nvg_pthread_kill',
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in
       'pthread_rwlockattr_init pthread_rwlockattr_destroy pthread_rwlockattr_setpshared pthread_spin_init pthread_spin_destroy pthread_spin_lock pthread_spin_trylock pthread_spin_unlock'.split()},
    # libnvidia-ptxjitcompiler (id 34) links pthread and setjmp names against libc.so.6 (glibc >= 2.34 layout):
    # the same reviewed bridges as their libpthread.so.0 twins.
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'pthread_mutex_init pthread_mutex_destroy pthread_mutex_lock pthread_mutex_unlock'.split()},
    **{('libc.so.6','GLIBC_2.3.2',n):'nvg_'+n for n in 'pthread_cond_init pthread_cond_destroy pthread_cond_wait pthread_cond_signal pthread_cond_broadcast'.split()},
    ('libc.so.6',BASE,'longjmp'):'nvg_worker_longjmp',
    ('libc.so.6',BASE,'fgetc'):'nvg_getc',
    ('libc.so.6',BASE,'rand_r'):'nvg_rand_r',
    ('libm.so.6',BASE,'fegetenv'):'nvg_fegetenv',
    ('libm.so.6',BASE,'fesetenv'):'nvg_fesetenv',
    ('librt.so.1',BASE,'shm_open'):'nvg_optional_shm_open',
    ('librt.so.1',BASE,'shm_unlink'):'nvg_optional_shm_unlink',
    # Stage 149: libnvidia-ngx (NGX core, id 35) and libnvidia-ngx-dlss 310.9.16 (DLSS snippet, id 36).
    ('libc.so.6',BASE,'__strdup'):'nvg_strdup',
    ('libc.so.6',BASE,'nanosleep'):'nvg_nanosleep',
    ('libc.so.6',BASE,'pthread_self'):'nvg_pthread_self',
    ('libc.so.6',BASE,'gmtime'):'nvg_gmtime',
    ('libc.so.6',BASE,'gettext'):'nvg_gettext',
    ('libc.so.6',BASE,'vsscanf'):'nvg_vsscanf',
    ('libc.so.6',BASE,'vswprintf'):'nvg_vswprintf',
    ('libc.so.6',BASE,'wcsdup'):'nvg_wcsdup',
    ('libc.so.6',BASE,'wcsncasecmp'):'nvg_wcsncasecmp',
    ('libc.so.6',BASE,'mbstowcs'):'nvg_mbstowcs',
    ('libc.so.6',BASE,'wcsrtombs'):'nvg_wcsrtombs',
    ('libc.so.6','GLIBC_2.3','newlocale'):'nvg___newlocale',
    ('libc.so.6','GLIBC_2.3','uselocale'):'nvg___uselocale',
    ('libc.so.6','GLIBC_2.3','freelocale'):'nvg___freelocale',
    ('libc.so.6','GLIBC_2.3','__ctype_b_loc'):'nvg___ctype_b_loc',
    ('libc.so.6','GLIBC_2.3','__ctype_tolower_loc'):'nvg___ctype_tolower_loc',
    ('libc.so.6','GLIBC_2.3.4','__xpg_strerror_r'):'nvg___xpg_strerror_r',
    ('libm.so.6',BASE,'fminf'):'nvg_fminf',
    ('libm.so.6',BASE,'roundf'):'nvg_roundf',
    # libnvrtc (CUDA run-time compiler, id 44)
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in 'pthread_attr_setschedpolicy pthread_attr_setinheritsched pthread_attr_setschedparam'.split()},
    **{('libc.so.6',BASE,n):'nvg_'+n for n in 'iscntrl ispunct'.split()},
    **{('libc.so.6',BASE,n):'nvg_optional_'+n for n in 'system perror ctime'.split()},
    ('libpthread.so.0',BASE,'system'):'nvg_optional_system',   # old libpthread exported the cancellation-point wrappers too
    # cuBLAS (libcublas.so.12 and libcublasLt.so.12, ids 46 and 47)
    ('libm.so.6','GLIBC_2.27','log2f'):'nvg_log2f',
    ('libm.so.6',BASE,'fmaf'):'nvg_fmaf',
    ('libgcc_s.so.1','GCC_3.0','__udivti3'):'nvg___udivti3',
    ('libc.so.6','GLIBC_2.18','__cxa_thread_atexit_impl'):'nvg___cxa_thread_atexit_impl',
    ('libc.so.6','GLIBC_2.4','__realpath_chk'):'nvg___realpath_chk',
    ('libc.so.6',BASE,'tzset'):'nvg_optional_tzset',
    # libnvfatbin (id 49)
    **{('libc.so.6',BASE,n):'nvg_optional_'+n for n in 'setlocale bindtextdomain setvbuf'.split()},
    # libcudart (CUDA runtime, id 43)
    **{('libpthread.so.0',BASE,n):'nvg_'+n for n in 'pthread_rwlock_timedrdlock pthread_rwlock_timedwrlock'.split()},
    # libnvoptix (OptiX, id 42): cache-file calls, calendar and thread priority
    ('libm.so.6',BASE,'fmaxf'):'nvg_fmaxf',
    ('libc.so.6',BASE,'mktime'):'nvg_mktime',
    ('libc.so.6',BASE,'difftime'):'nvg_difftime',
    ('libpthread.so.0',BASE,'fsync'):'nvg_guest_fsync',
    ('libc.so.6',BASE,'fchown'):'nvg_guest_fchown',
    **{('libc.so.6',BASE,n):'nvg_optional_'+n for n in 'shmctl setpriority utimes getpriority'.split()},
    # NVIDIA's ICD loader (libOpenCL.so.1): glibc's pre-2.17 name of secure_getenv
    ('libc.so.6',BASE,'__secure_getenv'):'nvg_secure_getenv',
    # refused with ENOSYS (native/optional_bridge.c): no fork, SysV shm, terminal, signal handlers or network
    **{('libc.so.6',BASE,n):'nvg_optional_'+n for n in
       'fork shmget shmat shmdt sigaction raise tcgetattr tcsetattr getaddrinfo getnameinfo gethostbyname freeaddrinfo '
       'gai_strerror getpeername getsockname sendto recvfrom'.split()},
    # Stage 149: libnvidia-ml (NVML, id 37), which NGX core requires for the GPU architecture.
    ('libc.so.6','GLIBC_2.4','__fxstatat'):'nvg___fxstatat',
    ('libc.so.6','GLIBC_2.4','readlinkat'):'nvg_readlinkat',
    ('libc.so.6','GLIBC_2.4','fdopendir'):'nvg_optional_fdopendir',
    ('libc.so.6',BASE,'rewinddir'):'nvg_rewinddir',
    ('libc.so.6','GLIBC_2.7','__sched_cpualloc'):'nvg___sched_cpualloc',
    ('libc.so.6','GLIBC_2.7','__sched_cpufree'):'nvg___sched_cpufree',
    ('libc.so.6','GLIBC_2.4','__stack_chk_fail'):'nvg___stack_chk_fail',
    ('libc.so.6',BASE,'__strtok_r'):'nvg___strtok_r',
    ('libc.so.6',BASE,'asprintf'):'nvg_asprintf',
    ('libc.so.6',BASE,'atof'):'nvg_atof',
    ('libc.so.6',BASE,'htonl'):'nvg_htonl',
    ('libc.so.6',BASE,'ntohl'):'nvg_ntohl',
    ('libm.so.6',BASE,'modff'):'nvg_modff',
    ('libc.so.6',BASE,'sleep'):'nvg_sleep',
    ('libc.so.6',BASE,'syslog'):'nvg_syslog',
    ('libc.so.6',BASE,'timegm'):'nvg_timegm',
    ('libc.so.6',BASE,'warnx'):'nvg_warnx',
    **{('libpthread.so.0',BASE,n):t for n,t in (('pread','nvg_pread'),('pread64','nvg_pread'),('pwrite','nvg_pwrite'),('pwrite64','nvg_pwrite'))},
    ('libc.so.6','GLIBC_2.6','sched_getcpu'):'nvg_optional_sched_getcpu',
    ('libc.so.6','GLIBC_2.3.4','sched_setaffinity'):'nvg_optional_sched_setaffinity',
    ('libpthread.so.0','GLIBC_2.3.4','pthread_setaffinity_np'):'nvg_optional_pthread_setaffinity_np',
    ('libpthread.so.0','GLIBC_2.3.4','pthread_getaffinity_np'):'nvg_optional_pthread_getaffinity_np',
    **{('libc.so.6',BASE,n):'nvg_optional_'+n for n in 'iopl setmntent getmntent_r endmntent'.split()},
    ('libpthread.so.0',BASE,'vfork'):'nvg_optional_vfork',
}
# Names an optional module resolves at run time with dlvsym(RTLD_DEFAULT, name, version) rather than through
# a relocation (libcuda 0x3ba050: eventfd, pipe2, accept4, sched_getcpu, bind, pthread_*affinity_np). Only
# those with a real bridge are listed; they are exported under the optional module's id when it is
# published (manifest V lines), so the base closure's namespace never changes before that dlopen.
# Stage 149: accept4 for libcuda's SEQPACKET servers (cuda-uvmfd, guest_events.c framed SOCK_SEQPACKET).
OPTIONAL_WRAPPED[('libc.so.6','GLIBC_2.10','accept4')]='nvg_guest_accept4'
# The rest of the CUDA toolkit (cuFFT .. cuDNN, ids 51-78) and the libstdc++ they use.
OPTIONAL_WRAPPED.update({('libm.so.6',v,n):'nvg_'+t for v,n,t in (
    ('GLIBC_2.27','expf','expf'),('GLIBC_2.27','logf','logf'),('GLIBC_2.27','exp2f','exp2f'),('GLIBC_2.27','powf','powf'),
    (BASE,'expm1f','expm1f'),(BASE,'log1pf','log1pf'),(BASE,'fmin','fmin'),(BASE,'fabsf','fabsf'),(BASE,'frexpf','frexpf'),
    (BASE,'frexpl','frexpl'),(BASE,'fegetround','fegetround'),(BASE,'fesetround','fesetround'))})
OPTIONAL_WRAPPED.update({('libc.so.6',BASE,n):'nvg_'+n for n in '__isnan strtold tmpfile link truncate'.split()})
OPTIONAL_WRAPPED.update({('libc.so.6',BASE,n):'nvg_optional_'+n for n in 'freopen __sysv_signal statvfs sendfile'.split()})
OPTIONAL_WRAPPED.update({('libc.so.6',BASE,'freopen64'):'nvg_optional_freopen',('libc.so.6',BASE,'nl_langinfo'):'nvg_nl_langinfo',
    ('libc.so.6','GLIBC_2.4','unlinkat'):'nvg_optional_unlinkat',('libc.so.6','GLIBC_2.4','fchmodat'):'nvg_optional_fchmodat',
    ('libc.so.6','GLIBC_2.6','utimensat'):'nvg_optional_utimensat'})
# NVVM (id 94, the OpenCL compiler).
OPTIONAL_WRAPPED.update({('libc.so.6',BASE,n):'nvg_'+n for n in 'asctime getpwnam getsid'.split()})
# CUPTI (id 82).
OPTIONAL_WRAPPED.update({('libc.so.6',BASE,n):'nvg_'+n for n in 'aligned_alloc basename fdatasync getpwuid wcstombs'.split()})
OPTIONAL_WRAPPED.update({('libc.so.6',BASE,'readdir64'):'nvg_readdir',('libc.so.6',BASE,'truncate64'):'nvg_truncate',
    ('libc.so.6',BASE,'posix_fadvise64'):'nvg_posix_fadvise',('libc.so.6',BASE,'fstatfs64'):'nvg_optional_fstatfs',
    ('libc.so.6',BASE,'statvfs64'):'nvg_optional_statvfs',('libc.so.6','GLIBC_2.3','sendfile64'):'nvg_optional_sendfile',
    ('libc.so.6','GLIBC_2.16','aligned_alloc'):'nvg_aligned_alloc',('libc.so.6','GLIBC_2.4','__fxstatat64'):'nvg___fxstatat',
    ('libc.so.6','GLIBC_2.25','getentropy'):'nvg_getentropy',('libc.so.6','GLIBC_2.25','getrandom'):'nvg_getrandom'})
OPTIONAL_RUNTIME_LOOKUP={'libcuda':[('libc.so.6','GLIBC_2.7','eventfd'),('libc.so.6','GLIBC_2.10','accept4')]}
# NVIDIA's OpenCL ICD carries the same code and resolves the same two the same way (without them clCreateContext: -9999).
OPTIONAL_RUNTIME_LOOKUP['libnvidia-opencl']=OPTIONAL_RUNTIME_LOOKUP['libcuda']
# Data objects (R_X86_64_GLOB_DAT to an OBJECT): the address of the bridge's own variable.
# libgcc_s unwinder ABI for optional modules with their own static C++ runtime (rtcore): forwarded to the host
# unwinder (native/unwind_bridge.c), which finds the module's frames once the loader registers its eh_frame.
OPTIONAL_WRAPPED.update({('libgcc_s.so.1',v,n):'nvg_'+n for v,names in {
    'GCC_3.0':'_Unwind_DeleteException _Unwind_GetDataRelBase _Unwind_GetLanguageSpecificData _Unwind_GetRegionStart '
              '_Unwind_GetTextRelBase _Unwind_RaiseException _Unwind_Resume _Unwind_SetGR _Unwind_SetIP',
    'GCC_3.3':'_Unwind_Resume_or_Rethrow','GCC_3.4':'__popcountdi2','GCC_4.2.0':'_Unwind_GetIPInfo'}.items() for n in names.split()})
# Weak imports an optional module may bind to the reviewed strong wrapper (rtcore: weak pthread_self).
OPTIONAL_WEAK=set('pthread_self pthread_mutex_lock pthread_mutex_unlock pthread_setaffinity_np pthread_getaffinity_np pthread_cond_wait pthread_cond_broadcast pthread_join'.split())
# libstdc++ 13 also names these weakly (gthr weak symbols).
OPTIONAL_WEAK|=set('sched_yield pthread_cond_destroy pthread_cond_signal pthread_cond_timedwait pthread_key_create pthread_key_delete pthread_getspecific pthread_setspecific pthread_once pthread_create pthread_detach pthread_rwlock_rdlock pthread_rwlock_wrlock pthread_rwlock_unlock __pthread_key_create pthread_mutex_trylock pthread_mutex_init pthread_mutex_destroy'.split())
# Stage 149 (DLSS-D snippets): quick_exit runs only at_quick_exit handlers, which no guest can register here (at_quick_exit
# is not offered), then _exit without flushing stdio: exactly nvg_worker__exit.
OPTIONAL_WRAPPED[('libc.so.6','GLIBC_2.10','quick_exit')]='nvg_worker__exit'
# libnvidia-api (NvAPI): reentrant gmtime with glibc's struct tm.
OPTIONAL_WRAPPED[('libc.so.6',BASE,'gmtime_r')]='nvg_gmtime_r'
# Unversioned weak references from a static libstdc++ (NGX core): __gthread_active_p() tests
# __pthread_key_create, so binding it to NULL would silently turn every C++ mutex into a no-op.
# They bind to the same reviewed bridges as the versioned names.
OPTIONAL_WEAK_UNVERSIONED={'__pthread_key_create':'nvg_pthread_key_create','pthread_once':'nvg_pthread_once',
                           'getentropy':'nvg_getentropy'}
# libstdc++ and libgcc_s (conda-forge, built against glibc 2.17) name the pthread functions weakly and unversioned.
OPTIONAL_WEAK_UNVERSIONED.update({n:'nvg_'+n for n in 'pthread_key_delete pthread_getspecific pthread_setspecific pthread_key_create pthread_create pthread_join pthread_detach pthread_rwlock_rdlock pthread_rwlock_wrlock pthread_rwlock_unlock'.split()})
OPTIONAL_DATA={('libc.so.6',BASE,'optarg'):'nvg_optarg',('libc.so.6',BASE,'optind'):'nvg_optind',
               ('libc.so.6',BASE,'program_invocation_name'):'nvg_program_invocation_name'}
# Stateless string functions with identical LP64 behaviour in the pinned C locale.
OPTIONAL_DIRECT=set('strcspn strcasestr strspn wcsncpy wcsncat wmemcmp strsep atoi ffs sched_yield'.split())
