# The structured part of an air2nvvm reflection (stage, local size, shared bytes, fragment twin, the control point reads of a post-tessellation vertex function) as one line, the form
# air2nvvm/test_lib.c writes from libair2nvvm's air2nvvm_info (tools/check_air2nvvm_lib.sh compares the two).
# usage: reflect_info.py <reflection.json>
import json, sys
j = json.load(open(sys.argv[1])); t = j.get('fragment_twin')
s = '%s %s %d' % (j['stage'], ','.join(map(str, j['local_size'])), j['shared_bytes'])
if t is not None:
    s += ' twin %d %d %d' % (t['frag_coord'], t['point_coord'], t['builtins'])
    s += ''.join(' %d:%d:%d:%d:%d:%d' % (i['location'], i['size'], i['read'], i['type'], i['interp'], i['aux']) for i in t['inputs'])
if 'patch' in j:
    s += ' patch %d %d' % (2 if j['patch'] == 'quad' else 1, j['control_points'])
    s += ''.join(' %d:%d:%d' % (i['location'], i['size'], i['read']) for i in j.get('patch_inputs', []))
s += ''.join(' fetch %d:%d' % (f['color'], f['slot']) for f in j.get('fetch', []))
print(s)
