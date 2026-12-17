"""SEL-005: selectors of Apple's render-encoder SPI that Apple's OpenGL renderer (GL on Metal) sends to NVGMetal's
render command encoder. A missing one is an unrecognized selector in the GL app. Static check of the frontal source;
what the GPU does with it is a K1 matter."""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
RENDER = ROOT / "metal" / "frontal" / "NVGMTLRender.m"


def encoder_body():
    src = RENDER.read_text()
    start = src.index("@implementation NVGMTLRenderCommandEncoder")
    return src[start:src.index("\n@end", start)]


class GlEncoderSpi(unittest.TestCase):
    def test_line_width(self):
        # glLineWidth: width 1 is what Metal draws; any other is accepted and logged once, never an exception
        body = encoder_body()
        self.assertRegex(body, r"-\s*\(void\)\s*setLineWidth:\s*\(float\)")
        m = re.search(r"-\s*\(void\)\s*setLineWidth:\s*\(float\)\s*(\w+)\s*\{(.*?)\n\}", body, re.S)
        self.assertIsNotNone(m)
        self.assertIn("NVGMTLLog", m.group(2))
        self.assertNotIn("refuse", m.group(2))


if __name__ == "__main__":
    unittest.main()
