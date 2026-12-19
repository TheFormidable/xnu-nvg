#!/usr/bin/env python3
# ptxcut.py IN OUT KERNEL_REGEX POS : insert "ret;" into every kernel whose name matches KERNEL_REGEX, after its POS-th
# top-level instruction (POS 0 = first thing in the body; "count" just prints how many top-level instructions each has).
# Top-level = at brace depth 1 of the kernel body, ends with ';', not a declaration, label or comment.
import re, sys
src, out, kre, pos = sys.argv[1], sys.argv[2], re.compile(sys.argv[3]), sys.argv[4]
lines = open(src).read().split('\n'); res = []; i = 0; hit = 0
while i < len(lines):
    l = lines[i]; m = re.match(r'\s*(?:\.visible\s+)?\.entry\s+(\S+?)\(?$', l.strip()) or re.match(r'\s*(?:\.visible\s+)?\.entry\s+([^\s(]+)', l)
    if not (m and kre.search(m.group(1))):
        res.append(l); i += 1; continue
    name = m.group(1); hit += 1
    while '{' not in lines[i]:          # header and parameters up to the body's opening brace
        res.append(lines[i]); i += 1
    res.append(lines[i]); i += 1; depth = 1; n = 0; done = pos == 'count'
    if pos == '0': res.append('\tret;'); done = True
    while depth > 0:
        l = lines[i]; s = l.strip(); res.append(l); i += 1
        if s.startswith('//'): continue
        opened, closed = s.count('{'), s.count('}')
        if depth == 1 and opened == 0 and closed == 0 and s.endswith(';') and not s.startswith('.') and not re.match(r'^\$?[\w$]+:', s):
            n += 1
            if not done and n == int(pos): res.append('\tret;'); done = True
        depth += opened - closed
    if pos == 'count': print(n, name)
open(out, 'w').write('\n'.join(res)); print('kernels', hit, file=sys.stderr)
