import hashlib
import pathlib
import shutil
import subprocess
import tempfile
import unittest
import sys
import platform
from native_bind import native_bind,group,weak_null_allowed
class NativeBindTest(unittest.TestCase):
    def test_weak_null_policy(self):
        for name in ('_ITM_deregisterTMCloneTable','_ITM_registerTMCloneTable','__gmon_start__'):
            self.assertTrue(weak_null_allowed(name,2,0,0,None,None,6,0))
            self.assertFalse(weak_null_allowed(name,1,0,0,None,None,6,0))
            self.assertFalse(weak_null_allowed(name,2,0,1,None,None,6,0))
            self.assertFalse(weak_null_allowed(name,2,0,0,'libc.so.6','GLIBC_2.2.5',6,0))
            self.assertFalse(weak_null_allowed(name,2,0,0,None,None,7,0))
            self.assertFalse(weak_null_allowed(name,2,0,0,None,None,6,1))
        self.assertFalse(weak_null_allowed('__morestack',2,0,0,None,None,6,0))
        for name in ('ZSTD_trace_compress_begin','ZSTD_trace_compress_end','ZSTD_trace_decompress_begin','ZSTD_trace_decompress_end'):
            self.assertTrue(weak_null_allowed(name,2,0,0,None,None,6,0))
            self.assertFalse(weak_null_allowed(name,1,0,0,None,None,6,0))
            self.assertFalse(weak_null_allowed(name,2,0,0,None,None,7,0))
    def test_categories(self):
        self.assertEqual(group('ioctl',1),'device_fd_memory')
        self.assertEqual(group('pthread_mutex_init',1),'pthread_layout_and_sync')
        self.assertEqual(group('dlopen',1),'dynamic_linker')
        self.assertEqual(group('__gmon_start__',2),'weak_optional_unresolved')
    @unittest.skipUnless(sys.platform.startswith('linux') and shutil.which('cc') and platform.machine()=='x86_64','Linux x86-64 ELF toolchain required')
    def test_native_real_libc_address(self):
        with tempfile.TemporaryDirectory() as d:
            root=pathlib.Path(d);c=root/'fixture.c';lib=root/'fixture.so'
            c.write_text('#include <string.h>\n#include <stdlib.h>\nstatic int x=3; static int *volatile p=&x; __attribute__((constructor)) static void never(void){__builtin_trap();} size_t fixture(const char *s){return strlen(s)+*p+(malloc(4)!=0);}')
            subprocess.run(['cc','-shared','-fPIC','-fno-builtin','-o',str(lib),str(c)],check=True)
            report={'elf':{'stage':'STATIC_ONLY','libraries':[{'path':lib.name,'sha256':hashlib.sha256(lib.read_bytes()).hexdigest()}]}}
            x=native_bind(root,report)
            self.assertGreater(x['total_internal'],0)
            self.assertTrue(any(b['symbol']=='strlen' for b in x['images'][0]['host_bound']))
            self.assertTrue(any(b['symbol']=='malloc' for b in x['images'][0]['pending']))
            self.assertFalse(x['constructors_executed'])
            self.assertFalse(x['driver_execution'])

    @unittest.skipUnless(sys.platform.startswith('linux') and shutil.which('cc') and platform.machine()=='x86_64','Linux x86-64 ELF toolchain required')
    def test_tls_mapping(self):
        with tempfile.TemporaryDirectory() as d:
            root=pathlib.Path(d);c=root/'tls.c';lib=root/'tls.so'
            c.write_text('static __thread int x=9; int fixture(void){return ++x;}')
            subprocess.run(['cc','-shared','-fPIC','-ftls-model=local-dynamic','-o',str(lib),str(c)],check=True)
            report={'elf':{'stage':'STATIC_ONLY','libraries':[{'path':lib.name,'sha256':hashlib.sha256(lib.read_bytes()).hexdigest()}]}}
            x=native_bind(root,report)
            self.assertTrue(any(t['type']==16 for t in x['images'][0]['tls_relocations']))
            self.assertTrue(any(t['symbol']=='__tls_get_addr' and t['category']=='tls_runtime_or_scope' for t in x['images'][0]['pending']))
            self.assertFalse(x['driver_execution'])
