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
        self.assertIsNone(a.resolve('__strtod_l','libc.so.6','GLIBC_2.2.5',h)[0])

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
        for name in ('ioctl','syscall','openat64'):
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
        close=fn('close',I,I);write=fn('write',L,I,P,S)
        seek=fn('lseek',L,I,L,I);read=fn('read',L,I,P,S)
        fdopen=fn('fdopen',P,I,ctypes.c_char_p);fileno=fn('fileno',I,P);fclose=fn('fclose',I,P)
        with tempfile.TemporaryDirectory() as root:
            fd=op(str(Path(root)/'fixture').encode(),2|0x40|0x80,0o600)
            self.assertGreaterEqual(fd,3)
            try:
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
