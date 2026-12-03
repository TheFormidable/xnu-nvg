import ctypes as C
from pathlib import Path
from types import SimpleNamespace as S
import unittest
from unittest.mock import patch
from compiler_boundary import boundary_edges,describe,setup,report

def module(name,needed=(),exports=None,relocs=(),symbol=None,base=0):
    return S(path=Path(name),needed=list(needed),exports=exports or {},
             relocations=lambda:iter(relocs),
             symbol=lambda i:symbol,contains=lambda v,n,f=0:v==0x100,
             check=lambda *a:None,sha256="fixture",base=base)

class CompilerBoundaryTests(unittest.TestCase):
    def fixture(self,reloc=7,version=1):
        p=module("libnvidia-gpucomp.so.1",exports={"_fixture":[(0x100,1)]})
        c=module("libnvidia-glvkspirv.so.1",needed=[p.path.name],
                 relocs=[(0x200,reloc,1,0)],
                 symbol=("_fixture",1,2,0,0,0,0,version))
        return c,p
    def test_unique_direct_edge(self):
        c,p=self.fixture()
        edge=list(boundary_edges([c,p]))
        self.assertEqual(len(edge),1)
        self.assertEqual(describe(edge[0])["entry"],"0x100")
        c.needed=[]
        self.assertEqual(list(boundary_edges([c,p])),[])
    def test_version_and_ambiguity_refused(self):
        c,p=self.fixture(version=2)
        self.assertEqual(list(boundary_edges([c,p])),[])
        c,p=self.fixture()
        q=module("libnvidia-eglcore.so.1",exports=p.exports)
        c.needed.append(q.path.name)
        self.assertEqual(list(boundary_edges([c,p,q])),[])
    def test_data_relocations_not_instrumented(self):
        c,p=self.fixture(reloc=6)
        self.assertEqual(len(list(boundary_edges([c,p]))),1)
        out=[]
        self.assertIsNone(setup([c,p],lambda *a,**k:out.append(k)))
        self.assertEqual(out[0]["slots"],0)
    def test_runtime_target_must_match(self):
        c,p=self.fixture()
        slot=C.c_uint64(0)
        c.base=C.addressof(slot)-0x200
        p.base=0x100000
        with self.assertRaises(ValueError):
            setup([c,p],lambda *a,**k:None)
    def test_runtime_trace_report(self):
        c,p=self.fixture()
        p.base=0x100000
        slot=C.c_uint64(p.base+0x100)
        c.base=C.addressof(slot)-0x200
        emitted=[]
        fake=S(capacity=8,install=lambda slots:self.assertEqual(slots,[C.addressof(slot)]),
               snapshot=lambda:(1,[(0,1,c.base+0x100)]))
        with patch("import_trace.Trace",return_value=fake):
            state=setup([c,p],lambda event,**k:emitted.append((event,k)))
        report(state,[c,p],lambda event,**k:emitted.append((event,k)))
        self.assertEqual(emitted[1][1]["edges"][0]["calls"],1)
        self.assertEqual(emitted[2][1]["return_module"],c.path.name)
        self.assertEqual(slot.value,p.base+0x100)
