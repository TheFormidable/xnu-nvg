import unittest
from types import SimpleNamespace as S
from pathlib import Path
from elf_first_exec import closure,protections,execution_order,strict_bindings,GLSI,EGL,CORE,COMP,VkApplicationInfo,VkInstanceCreateInfo,PROBE_MODE,SPIRV
from elf_first_exec import device_layout_gate, DEVICE_LAYOUTS, VkQueueFamilyProperties, VkPhysicalDeviceMemoryProperties, select_probe_queue, select_probe_memory
import ctypes as C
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
    def test_strict_full_closure(self):
        glsi=S(path=Path(GLSI),needed=['libc.so.6'])
        egl=S(path=Path(EGL),needed=[GLSI])
        comp=S(path=Path(COMP),needed=['libpthread.so.0'])
        core=S(path=Path(CORE),needed=[COMP,GLSI])
        images=[core,egl,comp,glsi]
        self.assertEqual(execution_order(images,'egl-negotiate',True),[GLSI,EGL,COMP,CORE])
        self.assertEqual(execution_order(images,PROBE_MODE,True),[GLSI,EGL,COMP,CORE])
        self.assertEqual(execution_order(images,'egl-negotiate'),[GLSI,EGL])
        with self.assertRaises(ValueError):execution_order(images,'glsi-init',True)
        with self.assertRaises(ValueError):execution_order([egl,glsi,core],'egl-negotiate',True)
        rows=[dict(path=GLSI,pending=[],host_bound=[1,2],weak_null=[1])]
        self.assertEqual(strict_bindings(rows),dict(host=2,weak=1,pending=0,guard_targets=0))
        rows[0]['pending']=[{'symbol':'missing'}]
        with self.assertRaises(ValueError):strict_bindings(rows)
    def test_protections(self):
        m=S(path=Path(GLSI),loads=[(0,PAGE,5,0,PAGE),(2*PAGE,3*PAGE,6,0,PAGE)],span=3*PAGE,phnum=0,tag=lambda k,d:d)
        self.assertEqual(protections(m),[(0,PAGE,mmap.PROT_READ|mmap.PROT_EXEC),(PAGE,PAGE,0),(2*PAGE,PAGE,mmap.PROT_READ|mmap.PROT_WRITE)])
        m.loads.append((PAGE//2,PAGE,6,0,PAGE//2))
        with self.assertRaises(ValueError):protections(m)

    def test_vulkan_instance_lp64_layout(self):
        self.assertEqual(C.sizeof(VkApplicationInfo),48)
        self.assertEqual(VkApplicationInfo.apiVersion.offset,44)
        self.assertEqual(C.sizeof(VkInstanceCreateInfo),64)
        self.assertEqual(VkInstanceCreateInfo.pApplicationInfo.offset,24)
        self.assertEqual(VkInstanceCreateInfo.ppEnabledExtensionNames.offset,56)

    def test_spirv_closure_is_opt_in(self):
        glsi=S(path=Path(GLSI),needed=['libc.so.6'])
        egl=S(path=Path(EGL),needed=[GLSI])
        comp=S(path=Path(COMP),needed=['libpthread.so.0'])
        core=S(path=Path(CORE),needed=[COMP,GLSI])
        spirv=S(path=Path(SPIRV),needed=[COMP])
        images=[core,egl,comp,glsi,spirv]
        self.assertEqual(execution_order(images,PROBE_MODE,True),[GLSI,EGL,COMP,CORE])
        self.assertEqual(execution_order(images,PROBE_MODE,True,True),[GLSI,EGL,COMP,CORE,SPIRV])
        with self.assertRaises(ValueError):execution_order(images[:-1],PROBE_MODE,True,True)
        with self.assertRaises(ValueError):execution_order(images,'egl-negotiate',True,True)
        with self.assertRaises(ValueError):execution_order(images,PROBE_MODE,False,True)
        spirv.needed.append('libunexpected.so')
        with self.assertRaises(ValueError):execution_order(images,PROBE_MODE,True,True)

    def test_vulkan_device_lp64_layouts(self):
        device_layout_gate()
        for typ,size in DEVICE_LAYOUTS:
            self.assertEqual(C.sizeof(typ),size)

    def test_device_queue_and_memory_selection(self):
        families=[VkQueueFamilyProperties(queueFlags=4,queueCount=1),
                  VkQueueFamilyProperties(queueFlags=1,queueCount=0),
                  VkQueueFamilyProperties(queueFlags=2,queueCount=1)]
        self.assertEqual(select_probe_queue(families),2)
        self.assertIsNone(select_probe_queue(families[:2]))
        props=VkPhysicalDeviceMemoryProperties(memoryTypeCount=3,memoryHeapCount=1)
        props.memoryHeaps[0].size=8192
        props.memoryTypes[0].propertyFlags=2
        props.memoryTypes[1].propertyFlags=6
        props.memoryTypes[1].heapIndex=1
        props.memoryTypes[2].propertyFlags=6
        self.assertEqual(select_probe_memory(props,7,4096),2)
        self.assertIsNone(select_probe_memory(props,3,4096))
        self.assertIsNone(select_probe_memory(props,7,16384))
        props.memoryTypeCount=33
        with self.assertRaises(ValueError):select_probe_memory(props,7,4096)
