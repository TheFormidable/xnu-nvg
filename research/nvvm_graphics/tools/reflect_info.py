# The structured part of an air2nvvm reflection (stage, local size, shared bytes, fragment twin) as one line, the form
# air2nvvm/test_lib.c writes from libair2nvvm's air2nvvm_info (tools/check_air2nvvm_lib.sh compares the two).
# usage: reflect_info.py <reflection.json>
import json, sys
j = json.load(open(sys.argv[1])); t = j.get('fragment_twin')
s = '%s %s %d' % (j['stage'], ','.join(map(str, j['local_size'])), j['shared_bytes'])
if t is not None:
    s += ' twin %d %d %d' % (t['frag_coord'], t['point_coord'], t['builtins'])
    s += ''.join(' %d:%d:%d:%d:%d:%d' % (i['location'], i['size'], i['read'], i['type'], i['interp'], i['aux']) for i in t['inputs'])
s += ''.join(' fetch %d:%d' % (f['color'], f['slot']) for f in j.get('fetch', []))
print(s)
