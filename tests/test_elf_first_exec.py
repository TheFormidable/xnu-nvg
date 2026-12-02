import unittest
from types import SimpleNamespace as S
from pathlib import Path
from elf_first_exec import closure,protections,GLSI,EGL
from elf_plan import PAGE
import mmap
class FirstExecTests(unittest.TestCase):
    def test_closure(self):
        glsi=S(path=Path(GLSI),needed=['libc.so.6'])
        egl=S(path=Path(EGL),needed=[GLSI,'libdl.so.2'])
        self.assertEqual(closure([egl,glsi],EGL),[GLSI,EGL])
        self.assertEqual(closure([egl,glsi],GLSI),[GLSI])
        with self.assertRaises(ValueError):closure([egl],EGL)
        glsi.needed=[EGL]
        with self.assertRaises(ValueError):closure([egl,glsi],EGL)
    def test_protections(self):
        m=S(path=Path(GLSI),loads=[(0,PAGE,5,0,PAGE),(2*PAGE,3*PAGE,6,0,PAGE)],span=3*PAGE,phnum=0,tag=lambda k,d:d)
        self.assertEqual(protections(m),[(0,PAGE,mmap.PROT_READ|mmap.PROT_EXEC),(PAGE,PAGE,0),(2*PAGE,PAGE,mmap.PROT_READ|mmap.PROT_WRITE)])
        m.loads.append((PAGE//2,PAGE,6,0,PAGE//2))
        with self.assertRaises(ValueError):protections(m)
