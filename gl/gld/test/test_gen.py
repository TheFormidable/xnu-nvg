# SPDX-License-Identifier: GPL-3.0-only
"""Host test of gen_dispatch.py: parsing, the map, and the refusals on headers that are not the expected shape."""
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
GEN = HERE.parent / "gen_dispatch.py"
FIX = HERE / "fixture"


def run(headers, out, *extra):
    return subprocess.run([sys.executable, "-I", str(GEN), "--headers", str(headers), "--out", str(out), *extra],
                          capture_output=True, text=True)


class T(unittest.TestCase):
    def test_fixture_map(self):
        with tempfile.TemporaryDirectory() as o:
            r = run(FIX, o, "--include", '"fixture_types.h"')
            self.assertEqual(r.returncode, 0, r.stdout)
            self.assertIn("members 16, reached by a GL name 13 (4 of them only by a header prototype or a suffix-less twin), no name reaches 3", r.stdout)
            m = json.loads((pathlib.Path(o) / "dispatch-map.json").read_text())
            self.assertEqual(m["unserved"], ["apple_only", "is_query_ARB", "twin"])   # twin: glTwinARB and glTwinEXT, ambiguous
            by = {x["member"]: x for x in m["map"]}
            self.assertEqual(by["tex_a"]["gl_names"], ["glTexA", "glTexAEXT"])
            self.assertEqual((by["bind_vertex_array"]["gl_names"], by["bind_vertex_array"]["how"]), (["glBindVertexArray"], "prototype"))
            self.assertEqual(by["bind_buffer_ARB"]["gl_names"], ["glBindBuffer"])   # the member without its _ARB, name free
            self.assertEqual(by["is_query_ARB"]["gl_names"], [])                     # glIsQuery is is_query's: not shared
            self.assertEqual(by["gen_samplers"]["gl_names"], ["glGenSamplers"])
            self.assertEqual(by["finish_fence"]["gl_names"], ["glFinishFenceAPPLE"])   # vendor suffix dropped from the GL name
            self.assertEqual(by["is_texture"]["params"], [["GLuint", "arg0"]])
            self.assertEqual(by["multi_a"]["params"], [["GLenum", "target"], ["const GLfloat *", "m"]])
            self.assertEqual(by["get_string"]["ret"], "const GLubyte *")

    def test_refuses_member_without_context(self):
        with tempfile.TemporaryDirectory() as d, tempfile.TemporaryDirectory() as o:
            (pathlib.Path(d) / "gliDispatch.h").write_text("typedef struct GLIFunctionDispatchRec { void (*x)(GLenum e); } GLIFunctionDispatch;")
            (pathlib.Path(d) / "CGLMacro.h").write_text("")
            r = run(d, o)
            self.assertEqual(r.returncode, 1)
            self.assertIn("does not take GLIContext first", r.stdout)

    def test_refuses_macro_naming_unknown_member(self):
        with tempfile.TemporaryDirectory() as d, tempfile.TemporaryDirectory() as o:
            (pathlib.Path(d) / "gliDispatch.h").write_text("typedef struct GLIFunctionDispatchRec { void (*x)(GLIContext c); } GLIFunctionDispatch;")
            (pathlib.Path(d) / "CGLMacro.h").write_text("#define glY() (cgl_ctx->disp.nope)(cgl_ctx->rend)\n")
            self.assertEqual(run(d, o).returncode, 1)

    def test_refuses_empty_and_duplicates(self):
        with tempfile.TemporaryDirectory() as d, tempfile.TemporaryDirectory() as o:
            h = pathlib.Path(d)
            (h / "CGLMacro.h").write_text("")
            (h / "gliDispatch.h").write_text("typedef struct GLIFunctionDispatchRec { } GLIFunctionDispatch;")
            self.assertEqual(run(d, o).returncode, 1)
            (h / "gliDispatch.h").write_text("typedef struct GLIFunctionDispatchRec { void (*x)(GLIContext c); void (*x)(GLIContext c); } GLIFunctionDispatch;")
            self.assertEqual(run(d, o).returncode, 1)


if __name__ == "__main__":
    unittest.main()
