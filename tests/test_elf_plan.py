import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from elf_plan import Image,build_plan
class PlanTest(unittest.TestCase):
    def test_invalid_elf(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'bad.so';p.write_bytes(b'not ELF')
            with self.assertRaises(ValueError): Image(p,0x100000000)
    @unittest.skipUnless(__import__('sys').platform.startswith('linux') and shutil.which('cc'),'Linux ELF toolchain required')
    def test_relocate_without_execution(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d);src=p/'fixture.c';lib=p/'fixture.so'
            src.write_text('extern int host_missing(void); static int x=3; static int * volatile v=&x; __attribute__((constructor)) static void init(void){__builtin_trap();} int fixture(void){return *v+host_missing();}')
            subprocess.run(['cc','-shared','-fPIC','-o',str(lib),str(src)],check=True)
            report={'elf':{'stage':'STATIC_ONLY','libraries':[{'path':lib.name,'sha256':hashlib.sha256(lib.read_bytes()).hexdigest()}]}}
            plan=build_plan(p,report)
            self.assertGreater(plan['total_applied'],0)
            self.assertTrue(any(x['symbol']=='host_missing' for x in plan['images'][0]['pending']))
            self.assertFalse(plan['constructors_executed'])
            report['elf']['libraries'][0]['sha256']='0'*64
            with self.assertRaisesRegex(ValueError,'hash differs'):build_plan(p,report)
