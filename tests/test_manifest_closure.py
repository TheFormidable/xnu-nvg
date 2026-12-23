import unittest
from pathlib import Path
from types import SimpleNamespace as S
from inproc_manifest import closure,execution_order,GLSI,EGL,CORE,COMP,SPIRV
class ClosureTests(unittest.TestCase):
    def test_order(self):
        def m(name,*needed):return S(path=Path(name),needed=list(needed))
        images=[m(CORE,COMP,GLSI),m(EGL,GLSI,'libdl.so.2'),m(SPIRV),m(COMP,'libpthread.so.0'),m(GLSI,'libc.so.6')]
        self.assertEqual(execution_order(images),[GLSI,EGL,COMP,CORE,SPIRV])
        with self.assertRaises(ValueError):closure(images[1:2],EGL)
        images[4].needed=[EGL]
        with self.assertRaises(ValueError):closure(images,EGL)
