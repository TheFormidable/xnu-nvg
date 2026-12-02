import unittest
import tempfile
from pathlib import Path
from nvprovk import parse,index,inventory
from linuxabi import decode
import shutil,subprocess,sys,struct
class Test(unittest.TestCase):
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
