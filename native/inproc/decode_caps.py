#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Name the feature bits of an nvg_caps_dump JSON with the Khronos registry (vk.xml).

  python3 -I decode_caps.py caps.json path/to/vk.xml > caps-decoded.json

nvg_caps_dump prints each feature struct as the raw VkBool32 words after sType/pNext, so a struct with an odd number
of members carries one trailing padding word (the struct is 8-byte aligned). Here each word gets its member name from
vk.xml; the padding word is dropped after checking it is 0. Member order is stable across header versions."""
import json
import sys
import xml.etree.ElementTree as ET


def members(reg, name):
    t = reg.find(f"./types/type[@name='{name}']")
    if t is None:
        raise SystemExit(f'{name} not in vk.xml')
    if t.get('alias'):
        return members(reg, t.get('alias'))
    out = []
    for m in t.findall('member'):
        if m.get('api') == 'vulkansc':
            continue
        mtype, mname = m.find('type').text, m.find('name').text
        if mname in ('sType', 'pNext'):
            continue
        if mtype != 'VkBool32':
            raise SystemExit(f'{name}.{mname} is {mtype}, not VkBool32')
        out.append(mname)
    return out


def main():
    caps = json.load(open(sys.argv[1]))
    reg = ET.parse(sys.argv[2]).getroot()
    decoded, off = {}, {}
    for struct, words in caps['features'].items():
        names = members(reg, struct)
        if len(words) == len(names) + 1:
            if words[-1] != 0:
                raise SystemExit(f'{struct}: padding word is {words[-1]}')
            words = words[:-1]
        if len(words) != len(names):
            raise SystemExit(f'{struct}: {len(words)} words for {len(names)} members')
        decoded[struct] = dict(zip(names, (bool(w) for w in words)))
        off[struct] = [n for n, w in zip(names, words) if not w]
    caps['features_decoded'] = decoded
    caps['features_off'] = off
    json.dump(caps, sys.stdout, indent=1)
    print()


if __name__ == '__main__':
    main()
