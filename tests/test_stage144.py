import struct,tempfile,unittest,zlib
from pathlib import Path
import spirv_asm,vk_graphics

class SpirvTests(unittest.TestCase):
    def test_modules_validate(self):
        v=spirv_asm.vertex_triangle(vk_graphics.TRI,[(1.,0.,0.,1.)]*3)
        f=spirv_asm.fragment_passthrough()
        for blob in (v,f):
            self.assertTrue(spirv_asm.validate(blob))
            w=struct.unpack('<5I',blob[:20])
            self.assertEqual((w[0],w[1],w[4]),(spirv_asm.MAGIC,spirv_asm.VERSION_1_0,0))
    def test_rejects_corruption(self):
        blob=bytearray(spirv_asm.fragment_passthrough())
        with self.assertRaises(ValueError):spirv_asm.validate(bytes(blob[:-4]))
        bad=bytearray(blob);bad[0]^=1
        with self.assertRaises(ValueError):spirv_asm.validate(bytes(bad))
    def test_undefined_id_rejected(self):
        m=spirv_asm.Module();spirv_asm._common(m)
        m.entry('Fragment','%main','main','%missing')
        m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%e');m.code('Return');m.code('FunctionEnd')
        with self.assertRaises(ValueError):m.assemble()
    def test_triangle_needs_three(self):
        with self.assertRaises(ValueError):spirv_asm.vertex_triangle(vk_graphics.TRI[:2],[(1,1,1,1)]*2)

class GraphicsHostTests(unittest.TestCase):
    def test_layouts(self):
        vk_graphics.layout_gate()
    def test_oracle_solid_and_interpolated(self):
        e=vk_graphics.expected_pixels(64,64,vk_graphics.TRI,[(1.,0.,0.,1.)]*3,(0.,0.,1.,1.))
        self.assertIn((255,0,0,255),e.values());self.assertIn((0,0,255,255),e.values())
        self.assertEqual(e[(32,40)],(255,0,0,255));self.assertEqual(e[(1,1)],(0,0,255,255))
        i=vk_graphics.expected_pixels(64,64,vk_graphics.TRI,[(1.,0.,0.,1.),(0.,1.,0.,1.),(0.,0.,1.,1.)],(0.,0.,0.,1.))
        r,g,b,a=i[(32,40)];self.assertEqual(a,255);self.assertAlmostEqual(r+g+b,255,delta=2)
    def test_png(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'x.png';vk_graphics.write_png(p,2,1,bytes([255,0,0,255,0,255,0,255]))
            data=p.read_bytes();self.assertEqual(data[:8],b'\x89PNG\r\n\x1a\n')
            n=struct.unpack('>I',data[33:37])[0];raw=zlib.decompress(data[41:41+n])
            self.assertEqual(raw,b'\0'+bytes([255,0,0,255,0,255,0,255]))

class Stage144LaterTests(unittest.TestCase):
    def test_pbr_shaders_validate(self):
        for blob in (spirv_asm.vertex_pbr(),spirv_asm.fragment_pbr(),spirv_asm.compute_scale_add()):
            self.assertTrue(spirv_asm.validate(blob))
    def test_pbr_oracle(self):
        e=vk_graphics.pbr_oracle(vk_graphics.perspective(0.9,1,0.5,20.),64,64)
        self.assertEqual(e[(0,0)],(0,0,0,255))
        lit=[v for v in e.values() if v!=(0,0,0,255)]
        self.assertTrue(lit and all(0<=c<=255 for v in lit for c in v))
        q=vk_graphics.pbr_quads()
        self.assertEqual(len(q),6);self.assertEqual({x['metal'] for x in q},{0.,1.})
        for x in q:self.assertAlmostEqual(sum(c*c for c in x['normal']),1.,places=9)
    def test_vk13_layouts(self):
        for t in (vk_graphics.TimelineSubmitInfo,vk_graphics.RenderingInfo,vk_graphics.RenderingAttachmentInfo):
            self.assertIn(t,vk_graphics.LAYOUTS)

if __name__=='__main__':unittest.main()
