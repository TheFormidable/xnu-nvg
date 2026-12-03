#!/usr/bin/env python3
"""Generate icd_caps_tables.h for icd_caps.c from the vulkan_core.h it is compiled against.

For every VkPhysicalDevice*Features* / *Properties* structure with an sType, the table records the structure, the
Vulkan version or extension that provides it (so icd_caps.c queries it only when the device reports that version or
advertises that extension: chaining a structure of an unsupported extension is invalid usage) and a dumper that
prints every scalar member as JSON. The core VkPhysicalDeviceFeatures, VkPhysicalDeviceLimits and
VkPhysicalDeviceSparseProperties get dumpers too, and every VkFormat of the header is listed for the format query.
Nothing is hand-written per structure, so a newer or older header gives the matching tables.

usage: gen_icd_caps.py <vulkan_core.h> <out.h>
"""
import re
import sys

# Physical-device structures with an sType that do not extend VkPhysicalDeviceFeatures2/Properties2
NOT_CHAINED = {'VkPhysicalDeviceFeatures2', 'VkPhysicalDeviceProperties2', 'VkPhysicalDeviceGroupProperties',
               'VkPhysicalDeviceMemoryProperties2', 'VkPhysicalDeviceToolProperties', 'VkPhysicalDeviceLayeredApiPropertiesKHR',
               'VkPhysicalDeviceLayeredApiVulkanPropertiesKHR'}
SCALAR_INT = {'uint32_t', 'int32_t', 'uint64_t', 'int64_t', 'VkDeviceSize', 'size_t', 'uint16_t', 'int16_t',
              'VkDeviceAddress', 'VkSampleCountFlags', 'VkFlags', 'VkFlags64'}


def main():
    src, out = sys.argv[1], sys.argv[2]
    text = open(src).read()
    enums = set(re.findall(r'typedef enum (Vk\w+) \{', text))
    flags = set(re.findall(r'typedef VkFlags(?:64)?\s+(Vk\w+);', text))
    stypes, st_guard, cond = {}, {}, None
    body = re.search(r'typedef enum VkStructureType \{(.*?)\} VkStructureType;', text, re.S).group(1)
    for ln in body.split('\n'):
        m = re.match(r'#ifdef (\w+)', ln.strip())
        if m:
            cond = m.group(1)
        elif ln.strip() == '#endif':
            cond = None
        m = re.match(r'\s+(VK_STRUCTURE_TYPE_\w+) = \d+', ln)
        if m:
            key = m.group(1)[len('VK_STRUCTURE_TYPE_'):].replace('_', '').lower()
            if key not in stypes:
                stypes[key] = m.group(1)
                if cond:
                    st_guard[m.group(1)] = cond   # e.g. VK_ENABLE_BETA_EXTENSIONS: left out unless defined
    # walk the header: which version or extension block each struct sits in
    owner, owner_name, structs = None, None, []
    lines = text.split('\n')
    i = 0
    while i < len(lines):
        ln = lines[i]
        m = re.match(r'#define (VK_VERSION_1_\d) 1', ln)
        if m:
            owner, owner_name = ('version', m.group(1)), None
        m = re.match(r'#define (VK_(?!VERSION)[A-Z0-9]+_\w+) 1$', ln)
        if m:
            owner, owner_name = ('ext', m.group(1)), None
        m = re.match(r'#define VK_\w+_EXTENSION_NAME\s+"(VK_\w+)"', ln)
        if m and owner and owner[0] == 'ext':
            owner_name = m.group(1)
        m = re.match(r'typedef struct (VkPhysicalDevice\w+) \{', ln)
        if m:
            name, body = m.group(1), []
            i += 1
            while not lines[i].startswith('}'):
                body.append(lines[i].strip())
                i += 1
            structs.append((name, owner, owner_name, body))
        i += 1
    entries, dumpers = [], []

    def member_code(var, body, indent='    '):
        code = []
        first = True
        for decl in body:
            m = re.match(r'(?:const )?(\w+)(\s*\*+)?\s+(\w+)(?:\[(\w+)\])?;', decl)
            if not m:
                continue
            ty, ptr, field, arr = m.groups()
            if ptr or field in ('sType', 'pNext'):
                continue
            sep = '' if first else ','
            if ty == 'char' and arr:
                code.append(f'{indent}printf("{sep}\\"{field}\\":\\"%s\\"", {var}.{field});')
            elif ty == 'uint8_t' and arr:
                code.append(f'{indent}printf("{sep}\\"{field}\\":\\""); for (unsigned k = 0; k < {arr}; k++) printf("%02x", {var}.{field}[k]); printf("\\"");')
            elif ty in ('float', 'double'):
                if arr:
                    code.append(f'{indent}printf("{sep}\\"{field}\\":["); for (unsigned k = 0; k < {arr}; k++) printf("%s%.9g", k ? "," : "", (double){var}.{field}[k]); printf("]");')
                else:
                    code.append(f'{indent}printf("{sep}\\"{field}\\":%.9g", (double){var}.{field});')
            elif ty == 'VkBool32' or ty in SCALAR_INT or ty in enums or ty in flags:
                if arr:
                    code.append(f'{indent}printf("{sep}\\"{field}\\":["); for (unsigned k = 0; k < {arr}; k++) printf("%s%lld", k ? "," : "", (long long){var}.{field}[k]); printf("]");')
                else:
                    code.append(f'{indent}printf("{sep}\\"{field}\\":%lld", (long long){var}.{field});')
            elif ty in ('VkExtent2D', 'VkExtent3D', 'VkConformanceVersion', 'VkPhysicalDeviceLimits',
                        'VkPhysicalDeviceSparseProperties', 'VkPhysicalDeviceFeatures'):
                continue  # nested: VkPhysicalDeviceProperties' own members are dumped by their own dumpers
            else:
                code.append(f'{indent}/* {field}: {ty} not printed */')
                continue
            first = False
        return code

    for name, owner, owner_name, body in structs:
        if name in ('VkPhysicalDeviceFeatures', 'VkPhysicalDeviceLimits', 'VkPhysicalDeviceSparseProperties'):
            fn = 'dump_' + name
            dumpers.append(f'static void {fn}(const {name} *p) {{\n    const {name} s = *p;\n    printf("{{");\n' +
                           '\n'.join(member_code('s', body)) + '\n    printf("}");\n}')
            continue
        if not body or not body[0].startswith('VkStructureType'):
            continue
        kind = 'features' if 'Features' in name else 'properties' if 'Properties' in name else None
        if not kind or name in NOT_CHAINED:
            continue
        st = stypes.get(name[2:].lower())
        if not st or not owner:
            continue
        guard = owner[1] if st not in st_guard else f'{owner[1]}) && defined({st_guard[st]}'
        fn = 'q_' + name
        q = 'vkGetPhysicalDeviceFeatures2' if kind == 'features' else 'vkGetPhysicalDeviceProperties2'
        w = 'VkPhysicalDeviceFeatures2' if kind == 'features' else 'VkPhysicalDeviceProperties2'
        wst = 'VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2' if kind == 'features' else 'VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2'
        dumpers.append(f'#if defined({guard})\nstatic void {fn}(VkPhysicalDevice pd) {{\n    {name} s; memset(&s, 0, sizeof s); s.sType = {st};\n'
                       f'    {w} w; memset(&w, 0, sizeof w); w.sType = {wst}; w.pNext = &s;\n    g_{q}(pd, &w);\n    printf("{{");\n' +
                       '\n'.join(member_code('s', body)) + '\n    printf("}");\n}\n#endif')
        ver = owner[1] if owner[0] == 'version' else None
        vnum = 'VK_MAKE_API_VERSION(0, 1, %s, 0)' % ver.split('_')[-1] if ver else '0'
        entries.append(f'#if defined({guard})\n    {{"{name}", "{kind}", {vnum}, {("%s" % chr(34) + owner_name + chr(34)) if owner_name else "NULL"}, {fn}}},\n#endif')
    fmts = re.search(r'typedef enum VkFormat \{(.*?)\} VkFormat;', text, re.S).group(1)
    fmt_names = [n for n, v in re.findall(r'\n    (VK_FORMAT_\w+) = (\d+)', fmts)]
    with open(out, 'w') as f:
        f.write(f'/* generated by gen_icd_caps.py from {src.split("/")[-1]}; do not edit */\n')
        f.write('static PFN_vkGetPhysicalDeviceFeatures2 g_vkGetPhysicalDeviceFeatures2;\n')
        f.write('static PFN_vkGetPhysicalDeviceProperties2 g_vkGetPhysicalDeviceProperties2;\n')
        f.write('\n'.join(dumpers) + '\n')
        f.write('struct caps_struct { const char *name, *kind; uint32_t version; const char *extension; void (*query)(VkPhysicalDevice); };\n')
        f.write('static const struct caps_struct caps_structs[] = {\n' + '\n'.join(entries) + '\n    {0, 0, 0, 0, 0}\n};\n')
        f.write('static const struct { const char *name; VkFormat value; } caps_formats[] = {\n' +
                '\n'.join(f'    {{"{n}", {n}}},' for n in fmt_names) + '\n    {0, (VkFormat)0}\n};\n')
    print(f'{len(entries)} structures, {len(fmt_names)} formats')


if __name__ == '__main__':
    main()
