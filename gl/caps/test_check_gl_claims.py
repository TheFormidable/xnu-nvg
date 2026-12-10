# SPDX-License-Identifier: Apache-2.0
"""Host test of check_gl_claims.py: the verdicts follow the data, a missing item is refuted, an unread one stays unmeasured."""
import copy
import json
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check_gl_claims as C  # noqa: E402

REQ = json.loads((C.HERE / "gl-requirements.json").read_text())


def lv(res, gl):
    return next(x for x in res["levels"] if x["gl"] == gl)


class T(unittest.TestCase):
    def setUp(self):
        self.D = C.load_data()

    def test_real_data_refutes_nothing_and_claims_nothing(self):
        r = C.evaluate(REQ, self.D)
        self.assertEqual(r["claims_on"], [])
        self.assertEqual(r["max_candidate"], "4.6")
        self.assertIsNone(r["max_data_ok"])  # limits and some feature structs were never read
        self.assertTrue(all(x["state"] == "pending" and x["evidence"] is None for x in r["levels"]))
        self.assertIn("limit:maxViewports>=16", lv(r, "4.1")["unmeasured"])

    def test_every_requirement_kind_parses(self):
        for level in REQ["levels"]:
            for q in level["requires"]:
                self.assertIn(C.ev(q, self.D), ("yes", "no", "unmeasured"), q)

    def test_missing_extension_refutes_that_level_and_all_above(self):
        D = copy.deepcopy(self.D)
        D["ext"].discard("VK_EXT_transform_feedback")
        r = C.evaluate(REQ, D)
        self.assertEqual(lv(r, "3.0")["level"], "unmet")
        self.assertEqual(lv(r, "2.1")["with_lower_levels"], "pending")
        self.assertEqual(lv(r, "4.6")["with_lower_levels"], "unmet")
        self.assertEqual(r["max_candidate"], "2.1")

    def test_core_feature_off_refutes(self):
        D = copy.deepcopy(self.D)
        D["core_on"].discard("geometryShader")
        D["core_off"].add("geometryShader")
        self.assertEqual(lv(C.evaluate(REQ, D), "3.2")["level"], "unmet")

    def test_format_bit_missing_refutes(self):
        D = copy.deepcopy(self.D)
        D["fmt"]["VK_FORMAT_D32_SFLOAT"][1] &= ~C.FEAT_BITS["DEPTH_STENCIL_ATTACHMENT"]
        self.assertIn("fmt:VK_FORMAT_D32_SFLOAT:optimal:DEPTH_STENCIL_ATTACHMENT,SAMPLED_IMAGE", lv(C.evaluate(REQ, D), "3.0")["no"])

    def test_old_api_does_not_promote_extensions(self):
        D = copy.deepcopy(self.D)
        D["api"] = (1, 0)
        D["ext"].discard("VK_KHR_maintenance1")
        self.assertIn("ext:VK_KHR_maintenance1|core1.1", lv(C.evaluate(REQ, D), "2.1")["no"])

    def test_unread_feature_struct_is_unmeasured_not_yes(self):
        self.assertEqual(C.ev("sfeat:VkPhysicalDeviceTransformFeedbackFeaturesEXT.transformFeedback", self.D), "unmeasured")
        self.assertEqual(C.ev("limit:maxViewports>=16", self.D), "unmeasured")

    def test_shipped_claims_are_current(self):
        r = C.evaluate(REQ, self.D)
        self.assertEqual(json.loads(C.OUT.read_text()), r)


if __name__ == "__main__":
    unittest.main()
