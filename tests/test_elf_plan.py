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

    @unittest.skipUnless(__import__('sys').platform.startswith('linux') and shutil.which('cc'),'Linux ELF toolchain required')
    def test_tls_local_dynamic(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d);src=p/'tls.c';lib=p/'tls.so'
            src.write_text('static __thread int value=7; int fixture(void){return ++value;}')
            subprocess.run(['cc','-shared','-fPIC','-ftls-model=local-dynamic','-o',str(lib),str(src)],check=True)
            report={'elf':{'stage':'STATIC_ONLY','libraries':[{'path':lib.name,'sha256':hashlib.sha256(lib.read_bytes()).hexdigest()}]}}
            x=build_plan(p,report)['images'][0]
            self.assertFalse(x['tls']['runtime_ready'])
            self.assertEqual(x['tls']['module_id'],1)
            self.assertGreaterEqual(x['tls']['memsz'],4)
            self.assertTrue(any(t['type']==16 and t['value']==1 for t in x['tls_relocations']))
            self.assertTrue(any(t['symbol']=='__tls_get_addr' for t in x['pending']))
    def test_inventory_merge(self):
        from elf_plan import combine_inventories
        x={'elf':{'stage':'STATIC_ONLY','libraries':[{'path':'a.so','sha256':'a'}]}}
        y={'elf':{'stage':'STATIC_ONLY','libraries':[{'path':'a.so','sha256':'a'},{'path':'b.so','sha256':'b'}]}}
        self.assertEqual(len(combine_inventories(x,[y])['elf']['libraries']),2)
        y['elf']['libraries'][0]['sha256']='bad'
        with self.assertRaisesRegex(ValueError,'conflicting'):combine_inventories(x,[y])
