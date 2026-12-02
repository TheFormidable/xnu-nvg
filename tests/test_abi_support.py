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
