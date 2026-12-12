import ctypes
import unittest
import sys
from pathlib import Path
from abi_support import ABI
class ABI_Test(unittest.TestCase):
    def test_exact_provider_and_version(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        self.assertTrue(a.resolve('malloc','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertTrue(a.resolve('pthread_mutex_lock','libpthread.so.0','GLIBC_2.2.5',h)[0])
        self.assertTrue(a.resolve('pthread_mutexattr_setprotocol','libpthread.so.0','GLIBC_2.4',h)[0])
        for sym,lib,ver in [('malloc','libpthread.so.0','GLIBC_2.2.5'),('malloc','libc.so.6','GLIBC_9.9'),('ioctl','libc.so.6','GLIBC_2.2.5'),('syscall','libc.so.6','GLIBC_2.2.5'),('pthread_mutex_lock','libpthread.so.0','GLIBC_2.3.2')]:
            self.assertIsNone(a.resolve(sym,lib,ver,h)[0])

    def test_cond_rw_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        for n,v in [('pthread_cond_wait','GLIBC_2.3.2'),('pthread_condattr_setclock','GLIBC_2.3.3'),('pthread_rwlock_rdlock','GLIBC_2.2.5')]:
            self.assertTrue(a.resolve(n,'libpthread.so.0',v,h)[0])
            self.assertIsNone(a.resolve(n,'libpthread.so.0','GLIBC_9.9',h)[0])

    def test_thread_weak_policy(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        for name in ('pthread_once','pthread_rwlock_rdlock','pthread_rwlock_wrlock','pthread_rwlock_unlock'):
            self.assertTrue(a.resolve(name,'libpthread.so.0','GLIBC_2.2.5',h,binding=2)[0])
        self.assertTrue(a.resolve('pthread_create','libpthread.so.0','GLIBC_2.2.5',h)[0])
        self.assertEqual(a.resolve('__pthread_key_create','libpthread.so.0','GLIBC_2.2.5',h,binding=2)[0],a.resolve('pthread_key_create','libpthread.so.0','GLIBC_2.2.5',h)[0])
        self.assertIsNone(a.resolve('__pthread_key_create','libc.so.6','GLIBC_2.2.5',h,binding=2)[0])
        for name in ('pthread_create','pthread_sigmask','__cxa_finalize'):
            self.assertIsNone(a.resolve(name,'libpthread.so.0','GLIBC_2.2.5',h,binding=2)[0])
        self.assertIsNone(a.resolve('pthread_once','libpthread.so.0','GLIBC_9.9',h,binding=2)[0])

    def test_numeric_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        for n,lib in [('sincos','libm.so.6'),('sqrt','libm.so.6'),('strtol','libc.so.6'),('strdup','libc.so.6')]:
            self.assertTrue(a.resolve(n,lib,'GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve(n,lib,'GLIBC_9.9',h)[0])
        self.assertIsNone(a.resolve('sqrt','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertTrue(a.resolve('__strtod_l','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertIsNone(a.resolve('__strtod_l','libc.so.6','GLIBC_9.9',h)[0])
        self.assertIsNone(a.resolve('__strtod_l','libm.so.6','GLIBC_2.2.5',h)[0])

    def test_fs_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        for n in ('__xstat','__fxstat64','__lxstat64','readdir','scandir64','alphasort64'):
            self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_9.9',h)[0])
        self.assertIsNone(a.resolve('__xmknod','libc.so.6','GLIBC_2.2.5',h)[0])

    def test_stdio_versions_and_data(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        for name in ('stdin','stdout','stderr'):
            addr,backend=a.resolve_data(name,'libc.so.6','GLIBC_2.2.5',8)
            self.assertTrue(addr and ctypes.c_void_p.from_address(addr).value)
            self.assertEqual(backend,'linux_abi:stdio_pointer_slot')
            self.assertIsNone(a.resolve_data(name,'libc.so.6','GLIBC_9.9',8)[0])
            self.assertIsNone(a.resolve_data(name,'libc.so.6','GLIBC_2.2.5',16)[0])
            self.assertIsNone(a.resolve(name,'libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertTrue(a.resolve('__isoc99_sscanf','libc.so.6','GLIBC_2.7',h)[0])
        self.assertIsNone(a.resolve('__isoc99_sscanf','libc.so.6','GLIBC_2.2.5',h)[0])

    def test_link_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        for name in ('dlopen','dlsym','dlvsym','dlclose','dlerror'):
            self.assertTrue(a.resolve(name,'libdl.so.2','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve(name,'libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertTrue(a.resolve('__cxa_finalize','libc.so.6','GLIBC_2.2.5',h,binding=2)[0])
        self.assertIsNone(a.resolve('dladdr1','libdl.so.2','GLIBC_2.3.3',h)[0])

    def test_fd_vm_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p);h=ctypes.CDLL(None)
        for n,lib in [('fcntl','libpthread.so.0'),('read','libpthread.so.0'),('mmap64','libc.so.6'),('mprotect','libc.so.6')]:
            self.assertTrue(a.resolve(n,lib,'GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve(n,lib,'GLIBC_9.9',h)[0])
        for n in ('ioctl','syscall','openat','openat64'):
            self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])

    def test_guest_profile_atomic_routing(self):
        from abi_support import WRAPPED,GUEST_WRAPPED,_GUEST_NAMES
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p,guest_fd=True);legacy=ABI(p);h=ctypes.CDLL(None)
        for key,old in WRAPPED.items():
            provider,version,name=key
            if name in _GUEST_NAMES:
                addr,backend=a.resolve(name,provider,version,h)
                self.assertEqual(backend,'linux_abi:'+_GUEST_NAMES[name])
                self.assertNotEqual(addr,legacy.resolve(name,provider,version,h)[0])
            else:self.assertEqual(GUEST_WRAPPED[key],old)
        for name,provider,version in [('open','libc.so.6','GLIBC_2.2.5'),('openat64','libc.so.6','GLIBC_2.4'),('recvmsg','libpthread.so.0','GLIBC_2.2.5')]:
            self.assertTrue(a.resolve(name,provider,version,h)[0])
            self.assertIsNone(a.resolve(name,provider,'GLIBC_9.9',h)[0])
        for name in ('syscall','openat64'):
            self.assertIsNone(a.resolve(name,'libc.so.6','GLIBC_2.2.5',h)[0])

    def test_guest_profile_resolved_calls(self):
        import tempfile
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p,guest_fd=True);h=ctypes.CDLL(None)
        I=ctypes.c_int; P=ctypes.c_void_p; S=ctypes.c_size_t; L=ctypes.c_int64
        def fn(name,restype,*args):
            addr,backend=a.resolve(name,'libc.so.6','GLIBC_2.2.5',h)
            self.assertTrue(addr and backend.startswith('linux_abi:nvg_guest_'))
            return ctypes.CFUNCTYPE(restype,*args)(addr)
        op=fn('open',I,ctypes.c_char_p,I,ctypes.c_uint)
        isatty=fn('isatty',I,I)
        a.lib.nvg_errno_location.restype=ctypes.POINTER(I)
        guest_errno=a.lib.nvg_errno_location()
        self.assertIsNone(ABI(p).resolve('isatty','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertIsNone(a.resolve('isatty','libc.so.6','GLIBC_9.9',h)[0])
        self.assertEqual(isatty(-1),0)
        self.assertEqual(guest_errno[0],9)
        close=fn('close',I,I);write=fn('write',L,I,P,S)
        seek=fn('lseek',L,I,L,I);read=fn('read',L,I,P,S)
        fdopen=fn('fdopen',P,I,ctypes.c_char_p);fileno=fn('fileno',I,P);fclose=fn('fclose',I,P)
        with tempfile.TemporaryDirectory() as root:
            fd=op(str(Path(root)/'fixture').encode(),2|0x40|0x80,0o600)
            self.assertGreaterEqual(fd,3)
            try:
                self.assertEqual(isatty(fd),0)
                self.assertEqual(guest_errno[0],25)
                data=ctypes.create_string_buffer(b'hello')
                self.assertEqual(write(fd,data,5),5)
                self.assertEqual(seek(fd,0,0),0)
                out=ctypes.create_string_buffer(6)
                self.assertEqual(read(fd,out,5),5)
                self.assertEqual(out.value,b'hello')
                f=fdopen(fd,b'r+')
                self.assertTrue(f)
                self.assertEqual(fileno(f),fd)
                self.assertEqual(close(fd),-1)
                self.assertEqual(fclose(f),0)
                fd=-1
            finally:
                if fd>=0:close(fd)
        self.assertEqual(a.lib.nvg_guest_empty(),1)

    def test_guest_stdio_slots_and_writev(self):
        import tempfile
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p,guest_fd=True);legacy=ABI(p);h=ctypes.CDLL(None)
        I=ctypes.c_int;P=ctypes.c_void_p;S=ctypes.c_size_t
        def fn(name,result,*args):
            addr,backend=a.resolve(name,'libc.so.6','GLIBC_2.2.5',h)
            self.assertTrue(addr and backend.startswith('linux_abi:nvg_guest_'))
            return ctypes.CFUNCTYPE(result,*args)(addr)
        init=a.lib.nvg_guest_stdio_init;init.argtypes=[I]*3;init.restype=I
        shutdown=a.lib.nvg_guest_stdio_shutdown;shutdown.argtypes=[];shutdown.restype=I
        fileno=fn('fileno',I,P);close=fn('close',I,I);flush=fn('fflush',I,P)
        puts=fn('puts',I,ctypes.c_char_p);putchar=fn('putchar',I,I)
        printf=fn('printf',I,ctypes.c_char_p)
        class IOV(ctypes.Structure):
            _fields_=[('base',P),('length',S)]
        writev=fn('writev',ctypes.c_ssize_t,I,ctypes.POINTER(IOV),I)
        with tempfile.TemporaryFile() as inp,tempfile.TemporaryFile() as out,tempfile.TemporaryFile() as err:
            self.assertEqual(init(inp.fileno(),-1,err.fileno()),-1)
            self.assertEqual(a.lib.nvg_guest_empty(),1)
            self.assertEqual(init(inp.fileno(),out.fileno(),err.fileno()),0)
            slots=[]
            try:
                for i,name in enumerate(('stdin','stdout','stderr')):
                    addr,backend=a.resolve_data(name,'libc.so.6','GLIBC_2.2.5',8)
                    self.assertEqual(backend,'linux_abi:guest_stdio_pointer_slot')
                    self.assertNotEqual(addr,legacy.resolve_data(name,'libc.so.6','GLIBC_2.2.5',8)[0])
                    slots.append(ctypes.c_void_p.from_address(addr))
                    self.assertEqual(fileno(slots[-1].value),i)
                    self.assertEqual(close(i),-1)
                self.assertEqual(puts(b'guest'),0)
                self.assertEqual(putchar(ord('!')),ord('!'))
                self.assertEqual(printf(b'ok'),2)
                self.assertEqual(flush(None),0)
                b1=ctypes.create_string_buffer(b'one');b2=ctypes.create_string_buffer(b'two')
                v=(IOV*2)(IOV(ctypes.addressof(b1),3),IOV(ctypes.addressof(b2),3))
                self.assertEqual(writev(2,v,2),6)
                self.assertEqual(writev(2,v,1025),-1)
                self.assertEqual(writev(999,v,2),-1)
                out.seek(0);err.seek(0)
                self.assertEqual(out.read(),b'guest\n!ok')
                self.assertEqual(err.read(),b'onetwo')
            finally:self.assertEqual(shutdown(),0)
            self.assertTrue(all(s.value is None for s in slots))
            self.assertEqual(a.lib.nvg_guest_empty(),1)
            out.write(b'host remains open')

    def test_signal_ppoll_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p,guest_fd=True);legacy=ABI(p);h=ctypes.CDLL(None)
        for n,provider in [('sigfillset','libc.so.6'),('sigprocmask','libc.so.6'),('pthread_sigmask','libpthread.so.0')]:
            self.assertTrue(a.resolve(n,provider,'GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve(n,provider,'GLIBC_9.9',h)[0])
        self.assertTrue(a.resolve('ppoll','libc.so.6','GLIBC_2.4',h)[0])
        self.assertIsNone(a.resolve('ppoll','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertIsNone(legacy.resolve('ppoll','libc.so.6','GLIBC_2.4',h)[0])
        self.assertIsNone(a.resolve('sigaction','libpthread.so.0','GLIBC_2.2.5',h)[0])

    def test_semaphore_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            for n in 'sem_init sem_destroy sem_post sem_wait sem_trywait sem_timedwait sem_getvalue'.split():
                self.assertTrue(a.resolve(n,'libpthread.so.0','GLIBC_2.2.5',h)[0])
                self.assertIsNone(a.resolve(n,'libpthread.so.0','GLIBC_9.9',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve('sem_open','libpthread.so.0','GLIBC_2.2.5',h)[0])

    def test_text_time_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            for n in 'strcasecmp strcoll iswalpha strerror_r __ctype_get_mb_cur_max clock'.split():
                self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_9.9',h)[0])
            self.assertTrue(a.resolve('nanosleep','libpthread.so.0','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve('__xpg_strerror_r','libc.so.6','GLIBC_2.3.4',h)[0])
            self.assertTrue(a.resolve('__newlocale','libc.so.6','GLIBC_2.2.5',h)[0])

    def test_path_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None);legacy=ABI(p);guest=ABI(p,guest_fd=True)
        for name,version in [('faccessat','GLIBC_2.4'),('flock','GLIBC_2.2.5'),('mkstemp','GLIBC_2.2.5')]:
            self.assertEqual(guest.resolve(name,'libc.so.6',version,h)[1],'linux_abi:nvg_guest_'+name)
            self.assertNotEqual(guest.resolve(name,'libc.so.6',version,h)[0],legacy.resolve(name,'libc.so.6',version,h)[0])
        self.assertTrue(guest.resolve('realpath','libc.so.6','GLIBC_2.3',h)[0])
        self.assertIsNone(guest.resolve('realpath','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertIsNone(guest.resolve('__xmknod','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertIsNone(guest.resolve('lockf','libc.so.6','GLIBC_2.2.5',h)[0])

    def test_system_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            for n in 'sysconf get_nprocs getenv uname gethostname getlogin_r getrlimit getrusage getpwuid_r getpwnam_r'.split():
                self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_9.9',h)[0])
            self.assertTrue(a.resolve('__sched_cpucount','libc.so.6','GLIBC_2.6',h)[0])
            for n in ('setrlimit','gnu_get_libc_version','sched_getaffinity'):
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve('sched_getaffinity','libc.so.6','GLIBC_2.3.4',h)[0])

    def test_locale_iconv_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            for n in '__newlocale __duplocale __freelocale __strtod_l __strtof_l wcstoul __strcoll_l __wcscoll_l __strxfrm_l __wcsxfrm_l __towlower_l __towupper_l __wctype_l __iswctype_l __nl_langinfo_l mbrtowc wcrtomb mbsnrtowcs mbsrtowcs wcsnrtombs iconv_open iconv iconv_close'.split():
                self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_9.9',h)[0])
            for n in ('__uselocale','strtold_l'):
                self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.3',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])

    def test_calendar_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            for n in ('localtime','localtime_r','strftime'):
                self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_9.9',h)[0])
            for n in ('__strftime_l','__wcsftime_l'):
                self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.3',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])

    def test_worker_termination_policy(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        with self.assertRaises(ValueError):ABI(p,isolated_worker=True)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            for n in ('exit','_exit','abort','fork','execv','execve','posix_spawn','waitpid'):
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
            for n in ('rand','srand'):
                self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
                self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_9.9',h)[0])
        a=ABI(p,guest_fd=True,isolated_worker=True)
        for n in ('exit','_exit','abort','execv','execve','gnu_get_libc_version'):
            self.assertTrue(a.resolve(n,'libc.so.6','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve(n,'libc.so.6','GLIBC_9.9',h)[0])

    def test_final_worker_fork_scope(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            self.assertIsNone(a.resolve('reference','libpthread.so.0','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve('gnu_get_libc_version','libc.so.6','GLIBC_2.2.5',h)[0])
        a=ABI(p,guest_fd=True,isolated_worker=True)
        self.assertTrue(a.resolve('reference','libpthread.so.0','GLIBC_2.2.5',h)[0])
        self.assertIsNone(a.resolve('reference','libpthread.so.0','GLIBC_9.9',h)[0])
        self.assertIsNone(a.resolve('reference','libc.so.6','GLIBC_2.2.5',h)[0])

    def test_worker_termination_subprocess(self):
        import subprocess,signal,tempfile
        root=Path(__file__).resolve().parents[1]
        p=root/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        script=r"""
import atexit,ctypes as C,os,resource,sys,tempfile,signal
from abi_support import ABI
resource.setrlimit(resource.RLIMIT_CORE,(0,0))
a=ABI(sys.argv[1],guest_fd=True,isolated_worker=True)
h=C.CDLL(None)
source=tempfile.TemporaryFile()
init=a.lib.nvg_guest_stdio_init
init.argtypes=[C.c_int]*3;init.restype=C.c_int
output_fd=int(sys.argv[3])
assert init(source.fileno(),output_fd,2)==0
CB=C.CFUNCTYPE(None,C.c_void_p)
@CB
def destructor(_):
    os.write(1,b'guest destructor\n')
d=a.lib.nvg___cxa_atexit
d.argtypes=[CB,C.c_void_p,C.c_void_p];d.restype=C.c_int
assert d(destructor,None,None)==0
atexit.register(lambda:os.write(1,b'host atexit\n'))
puts=a.lib.nvg_guest_puts;puts.argtypes=[C.c_char_p];puts.restype=C.c_int
assert puts(b'guest buffered')==0
# Check buffering before termination, rather than assume the host default.
assert os.fstat(output_fd).st_size==0
name=sys.argv[2]
address,_=a.resolve(name,'libc.so.6','GLIBC_2.2.5',h)
assert address
if name=='abort':
    # The guest bridge must still terminate when inherited SIGABRT is ignored
    # and blocked. No guest signal handlers are implemented at present.
    signal.signal(signal.SIGABRT,signal.SIG_IGN)
    signal.pthread_sigmask(signal.SIG_BLOCK,{signal.SIGABRT})
    C.CFUNCTYPE(None)(address)()
else:C.CFUNCTYPE(None,C.c_int)(address)(37)
raise AssertionError('termination returned')
"""
        for name,status,callbacks,buffered in (
            ('exit',37,b'guest destructor\n',b'guest buffered\n'),
            ('_exit',37,b'',b''),
            ('abort',-signal.SIGABRT,b'',b''),
        ):
            with self.subTest(termination=name),tempfile.TemporaryFile() as output:
                fd=output.fileno()
                proc=subprocess.run([sys.executable,'-c',script,str(p),name,str(fd)],cwd=root,
                                    capture_output=True,pass_fds=(fd,),timeout=15)
                self.assertEqual(proc.returncode,status,proc.stderr)
                self.assertEqual(proc.stdout,callbacks)
                output.seek(0)
                self.assertEqual(output.read(),buffered)

    def test_elf_introspection_versions(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None)
        for guest in (False,True):
            a=ABI(p,guest_fd=guest)
            self.assertTrue(a.resolve('dladdr','libdl.so.2','GLIBC_2.3.3',h)[0])
            self.assertTrue(a.resolve('dl_iterate_phdr','libc.so.6','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve('dladdr','libdl.so.2','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve('dl_iterate_phdr','libdl.so.2','GLIBC_2.2.5',h)[0])
            self.assertIsNone(a.resolve('__gmon_start__',None,None,h,binding=2)[0])

    def test_nvrm_backend_lifecycle(self):
        import os
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        a=ABI(p,guest_fd=True);lib=a.lib;h=ctypes.CDLL(None)
        class Stats(ctypes.Structure):
            _fields_=[(n,ctypes.c_uint64) for n in
                      'opened closed caps_ok open_failed close_failed caps_failed last_io_status'.split()]
        stat=lib.nvg_nvrm_stats;stat.argtypes=[ctypes.POINTER(Stats)];stat.restype=ctypes.c_int
        s=Stats();self.assertEqual(stat(ctypes.byref(s)),0)
        self.assertEqual(s.opened,0)
        for name in ('nvrm_start','nvrm_stop','nvrm_stats','syscall'):
            self.assertIsNone(a.resolve(name,'libc.so.6','GLIBC_2.2.5',h)[0])
        if sys.platform!='darwin':
            self.assertEqual(lib.nvg_nvrm_start(),95)
            self.assertEqual(lib.nvg_nvrm_stop(),95)
        elif os.geteuid()==0:
            self.assertEqual(lib.nvg_nvrm_start(),13)
        else:
            self.assertEqual(lib.nvg_nvrm_start(),0)
            try:
                self.assertEqual(lib.nvg_nvrm_start(),16)
                self.assertEqual(stat(ctypes.byref(s)),0)
                self.assertEqual((s.opened,s.closed,s.caps_ok),(0,0,0))
            finally:self.assertEqual(lib.nvg_nvrm_stop(),0)
            self.assertEqual(lib.nvg_nvrm_stop(),22)
        self.assertEqual(lib.nvg_guest_empty(),1)

    def test_rm_version_ioctl_binding(self):
        p=Path(__file__).resolve().parents[1]/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
        if not p.is_file():self.skipTest('build ABI runtime first')
        h=ctypes.CDLL(None);a=ABI(p,guest_fd=True)
        address,backend=a.resolve('ioctl','libc.so.6','GLIBC_2.2.5',h)
        self.assertTrue(address)
        self.assertEqual(backend,'linux_abi:nvg_guest_ioctl_abi')
        self.assertIsNone(ABI(p).resolve('ioctl','libc.so.6','GLIBC_2.2.5',h)[0])
        self.assertIsNone(a.resolve('ioctl','libpthread.so.0','GLIBC_2.2.5',h)[0])
        self.assertIsNone(a.resolve('ioctl','libc.so.6','GLIBC_9.9',h)[0])
        class Version(ctypes.Structure):
            _fields_=[('cmd',ctypes.c_uint32),('reply',ctypes.c_uint32),('version',ctypes.c_char*64)]
        fn=ctypes.CFUNCTYPE(ctypes.c_int,ctypes.c_int,ctypes.c_ulong,ctypes.POINTER(Version))(address)
        v=Version(50,0,b'')
        self.assertEqual(fn(-1,0xc04846d2,ctypes.byref(v)),-1)
        e=a.lib.nvg_errno_location;e.restype=ctypes.POINTER(ctypes.c_int)
        self.assertEqual(e().contents.value,9)
        self.assertEqual(fn(-1,0xc04846d3,ctypes.byref(v)),-1)
        self.assertEqual(e().contents.value,25)
        self.assertEqual(v.reply,0)
