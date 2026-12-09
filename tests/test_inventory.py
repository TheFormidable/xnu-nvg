import unittest
import tempfile
from pathlib import Path
from nvprovk import parse,index,inventory,index_x64,select_icd,classify_dependency
from linuxabi import decode
import shutil,subprocess,sys,struct
class Test(unittest.TestCase):
    def test_guest_runtime_dependencies_are_not_missing_macho_libraries(self):
        for name in ('libpthread.so.0','librt.so.1','libc.so.6','libdl.so.2','libm.so.6'):
            self.assertEqual(classify_dependency(name,set()),'guest_abi')
        self.assertEqual(classify_dependency('ld-linux-x86-64.so.2',set()),'guest_loader')
        self.assertEqual(classify_dependency('libunknown.so',set()),'external_or_missing')
        self.assertEqual(classify_dependency('libfixture.so',{Path('/tmp/libfixture.so')}),'local')
        self.assertEqual(classify_dependency('libfixture.so',{Path('/tmp/a'),Path('/tmp/b')}),'ambiguous')
    def test_parse(self):
        x=parse("""Type: DYN (Shared object file)
Machine: Advanced Micro Devices X86-64
0x1 (NEEDED) Shared library: [libc.so.6]
Symbol table '.dynsym' contains 2 entries:
  1: 0000000000000000 0 FUNC GLOBAL DEFAULT UND ioctl@GLIBC_2.2.5
Relocation section '.rela.dyn':
  0000 0000 R_X86_64_TPOFF64 0
""")
        self.assertEqual(x['needed'],['libc.so.6']);self.assertEqual(x['device_imports'],['ioctl']);self.assertEqual(x['unsupported_relocations'],['R_X86_64_TPOFF64']);self.assertTrue(x['is_x86_64'])
    def test_symlink(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d).resolve();(p/'escape.so').symlink_to('/etc/passwd');self.assertNotIn('escape.so',index(p))
    def test_envelope(self):
        word=(3<<30)|(16<<16)|(ord('F')<<8)|0x29
        self.assertEqual(decode(word,bytes(16)).command,0x29)
        for bad in (word^0x100,word^(1<<30),word^(1<<16)):
            with self.assertRaises(ValueError):decode(bad,bytes(16))
        with self.assertRaises(ValueError):decode((word&~255)|211,struct.pack('<IIQ',211,16,1))
        with self.assertRaises(ValueError):decode((word&~255)|211,struct.pack('<IIQ',0x29,16,1))
    @unittest.skipUnless(sys.platform.startswith('linux') and shutil.which('cc') and shutil.which('readelf'),'Linux ELF toolchain required')
    def test_fixture(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d).resolve();(p/'dep.c').write_text('int dep(void){return 7;}');(p/'icd.c').write_text('extern int dep(void); int vk_icdGetInstanceProcAddr(void){return dep();} int vk_icdNegotiateLoaderICDInterfaceVersion(void){return 0;}')
            subprocess.run(['cc','-shared','-fPIC','-Wl,-soname,libfixture.so','-o',str(p/'libfixture.so'),str(p/'dep.c')],check=True)
            subprocess.run(['cc','-shared','-fPIC','-o',str(p/'libEGL_nvidia.so'),str(p/'icd.c'),'-L'+str(p),'-lfixture'],check=True)
            x=inventory(p,p/'libEGL_nvidia.so','readelf');self.assertEqual(len(x['libraries']),2);self.assertTrue(all(x['icd_exports'].values()));self.assertFalse(x['gpu_execution'])

    def test_architecture_filter(self):
        def elf(cls,machine):
            b=bytearray(64)
            b[:7]=b'\x7fELF'+bytes([cls,1,1])
            struct.pack_into('<HHI',b,16,3,machine,1)
            struct.pack_into('<H',b,52,64)
            return bytes(b)
        with tempfile.TemporaryDirectory() as d:
            p=Path(d).resolve()
            (p/'32').mkdir()
            (p/'64').mkdir()
            name='libEGL_nvidia.so.620.70.06'
            (p/'32'/name).write_bytes(elf(1,3))
            good=p/'64'/name
            good.write_bytes(elf(2,62))
            (p/'64'/'libEGL_nvidia.so.0').symlink_to(name)
            self.assertEqual(index_x64(p)[name],{good})
            self.assertEqual(select_icd(p),good)
            (p/'libEGL_nvidia.so.1').write_bytes(elf(2,62))
            with self.assertRaisesRegex(RuntimeError,'candidates:'): select_icd(p)
    @unittest.skipUnless(sys.platform.startswith('linux') and shutil.which('cc') and shutil.which('readelf'),'Linux ELF toolchain required')
    def test_missing_soname_symlink(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d).resolve()
            (p/'dep.c').write_text('int dep(void){return 7;}')
            (p/'icd.c').write_text('extern int dep(void); int vk_icdGetInstanceProcAddr(void){return dep();} int vk_icdNegotiateLoaderICDInterfaceVersion(void){return 0;}')
            subprocess.run(['cc','-shared','-fPIC','-Wl,-soname,libfixture.so.1','-o',str(p/'libfixture.so.1.2'),str(p/'dep.c')],check=True)
            subprocess.run(['cc','-shared','-fPIC','-o',str(p/'libEGL_nvidia.so'),str(p/'icd.c'),str(p/'libfixture.so.1.2')],check=True)
            x=inventory(p,p/'libEGL_nvidia.so','readelf')
            self.assertEqual(len(x['libraries']),2)
            self.assertTrue(any(e['needed']=='libfixture.so.1' and e['state']=='local' for e in x['dependencies']))
