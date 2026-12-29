#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check that NVGMetal's frontal announces nothing invented (package P6, run by test_pkg_caps.sh and the CI).

  python3 -I metal/caps/check_frontal_caps.py      one line per capability selector; exit 1 on a violation

Reads every @implementation of NVGMTLDevice (the class and its categories) in metal/frontal/*.m and, for each
capability selector (supports*, is*Supported, are*Supported, *Support, maxBufferLength):
  - it is defined once in the frontal (a category that redefines a method makes Objective-C pick one silently);
  - the P6 selectors answer through nvg_caps_* (metal/core/nvg_caps.h: the claim table AND the driver);
  - any other answers NO, or through nvg_caps_*, or is in REVIEWED below with the reason its YES is not invented.
A new YES needs a claim in nvgmetal-caps.json with a GPU run, not an entry here."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FRONTAL = ROOT / 'frontal'

P6 = {'supportsFamily:', 'argumentBuffersSupport', 'readWriteTextureSupport', 'supportsTextureSampleCount:',
      'supportsBCTextureCompression', 'maxBufferLength', 'supportsSampleCount:'}

# answers that are not claims of the table: derived from what nvg_device_create requires or measures, reviewed here
REVIEWED = {
    'supportsInt64': 'nvg_device_create refuses a device without shaderInt64: every NVGMetal device has it',
    'supportsPrimitiveMotionBlur': 'follows supportsRaytracing (the claim); motion is emulated in the shader and checked on '
                                   'the card (tools/nvgmetal_motion, 57/57 on the RTX 5050, 341af22a)',
    'supportsVertexAmplificationCount:': 'YES only for count 1, which is drawing without amplification',
    'supportsCounterSampling:': 'package Sync: dispatch, blit and draw boundaries (render: nvg_render_break, host test '
                                'test_render t_break) only when nvg_sync_clock reports driver timestamps; the GPU probe '
                                '(tools/nvgmetal_sync) is still pending',
}

# required methods of Metal's MTLDeviceSPI (NVGMTLDevice conforms to it: MTLAddDevice asserts it) that Metal's base
# classes do not answer (census archived on the Mac; former local lab path unavailable, macOS 25G342): the frontal must define
# each, or a caller that trusts the conformance crashes with an unrecognized selector
SPI_REQUIRED = {'singleFPConfig', 'halfFPConfig', 'doubleFPConfig', 'metalAssertionsEnabled', 'setMetalAssertionsEnabled:',
                'supportsSampleCount:', 'newIndirectCommandBufferWithDescriptor:maxCount:options:',
                'newIndirectComputeCommandEncoderWithBuffer:', 'newIndirectRenderCommandEncoderWithBuffer:',
                'newVisibleFunctionTableWithDescriptor:',
                # not required, but MTLIOAccelDevice's inherited version calls newVisibleFunctionTableWithDescriptor:
                'newIntersectionFunctionTableWithDescriptor:'}

CAPABILITY = re.compile(r'^(supports\w*|is\w*Supported|are\w*Supported|\w+Support|maxBufferLength)$')
METHOD = re.compile(r'^-\s*\(([^)]*)\)\s*(\w+)((?::\s*\([^)]*\)\s*\w+)?(?:\s+\w+:\s*\([^)]*\)\s*\w+)*)', re.M)


def selector(name, rest):
    parts = re.findall(r'(\w+)?:\s*\(', name + rest)
    if not parts:
        return name
    return ''.join(p + ':' for p in parts)


def body_at(text, i):
    j = text.index('{', i)
    depth = 0
    for k in range(j, len(text)):
        depth += text[k] == '{'
        depth -= text[k] == '}'
        if depth == 0:
            return text[j + 1:k]
    raise ValueError('unbalanced braces')


def device_blocks(text):
    for m in re.finditer(r'@implementation\s+NVGMTLDevice\b[^\n]*\n', text):
        end = text.index('@end', m.end())
        yield text[m.end():end]


def strip_comments(s):
    s = re.sub(r'/\*.*?\*/', '', s, flags=re.S)
    return re.sub(r'//[^\n]*', '', s)


def main():
    seen = {}
    defined = set()
    errors = 0
    for f in sorted(FRONTAL.glob('*.m')):
        for block in device_blocks(strip_comments(f.read_text())):
            for m in METHOD.finditer(block):
                sel = selector(m.group(2), m.group(3))
                defined.add(sel)
                base = sel.split(':')[0]
                if not CAPABILITY.match(base):
                    continue
                body = ' '.join(body_at(block, m.end()).split())
                problems = []
                if sel in seen:
                    problems.append(f'also defined in {seen[sel]}')
                seen.setdefault(sel, f.name)
                via_caps = 'nvg_caps_' in body
                if sel in P6:
                    if not via_caps:
                        problems.append('a P6 selector must answer through nvg_caps_*')
                    if f.name != 'NVGMTLCaps.m':
                        problems.append('P6 selectors live in NVGMTLCaps.m')
                elif not (via_caps or re.fullmatch(r'(\(void\)\w+; )*return NO;', body) or sel in REVIEWED):
                    problems.append('answers something other than NO without nvg_caps_* or a reviewed reason')
                how = 'nvg_caps' if via_caps else ('NO' if 'return NO;' == body else 'reviewed' if sel in REVIEWED else body[:60])
                print(f"{'FAIL' if problems else 'ok  '} {f.name:20s} {sel:40s} {how}" + ''.join(f'\n       {p}' for p in problems))
                errors += bool(problems)
    missing = sorted(P6 - set(seen))
    for sel in missing:
        print(f'FAIL {sel} is not answered by the frontal (Metal would fall back to _MTLDevice\'s answer)')
    errors += len(missing)
    for sel in sorted(SPI_REQUIRED - defined):
        print(f'FAIL MTLDeviceSPI {sel} is not defined by NVGMTLDevice (unrecognized selector if Metal or an app calls it)')
        errors += 1
    for sel in sorted(set(REVIEWED) - set(seen)):
        print(f'FAIL REVIEWED names {sel}, which the frontal does not define: drop the entry')
        errors += 1
    print(f"FRONTAL_CAPS {'PASS' if not errors else 'FAIL'} selectors={len(seen)} failures={errors}")
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
