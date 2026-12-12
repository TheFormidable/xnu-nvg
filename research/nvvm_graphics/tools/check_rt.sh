#!/bin/sh
# air2nvvm's intersect() (air.intersect.*, Metal ray tracing without intersection functions) as NVIDIA's own ray query
# (RQ-ABI.md): fixtures/metaltest/ray.air (Apple's compiler) and fixtures/metal-src/rt_inst.ll (instancing, every result
# field). Checks the nv_rq_* calls; a non-default option or an intersection function table is refused with the reason.
# With the 620.70.06 libraries (lib dir, and harness/probe_stages) it also compiles both to NVuc on the CPU.
# usage: check_rt.sh <air2nvvm> [<probe_stages> <lib dir>]
set -eu
A=$1; P=${2:-}; L=${3:-}; AS=${AS:-llvm-as-20}; DIS=${DIS:-llvm-dis-20}
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
bad=0
ok() { echo "ok: $1"; }; no() { bad=$((bad+1)); echo "FAIL: $1"; }
want() { if grep -Eq "$2" "$t/$1.ll"; then ok "$1: $3"; else no "$1: $3"; fi; }
"$A" "$R/air2nvvm/fixtures/metaltest/ray.air" --entry rayOracle --local-size 32,1,1 -o "$t/ray.bc" --reflect "$t/ray.json"
"$AS" "$R/air2nvvm/fixtures/metal-src/rt_inst.ll" -o "$t/inst.air"
"$A" "$t/inst.air" --entry rtInst --local-size 32,1,1 -o "$t/inst.bc" --reflect "$t/inst.json"
for m in ray inst; do "$DIS" "$t/$m.bc" -o "$t/$m.ll"; done
want ray '@nvmtl.rq = internal addrspace\(5\) global %struct.RTCRayQuery' "query in a private global (NVIDIA's own form)"
want ray 'call void @nv_rq_trace\(ptr %[0-9]+, i16 0, i16 2, i64 %[0-9]+, i16 0, i8 -1,' "trace: flags 0, mask 0xff"
want ray 'call i1 @nv_rq_proceed\(ptr %[0-9]+, i16 0, i16 2\)' "proceed loop"
want ray 'call void @nv_rq_commit_nonopaque_triangle_hit' "triangle candidates committed"
want ray 'call i8 @nv_rq_read_committed_status' "type from the committed status"
want ray 'call float @nv_rq_read_committed_ray_tmax' "distance"
want inst 'call void @nv_rq_trace\(ptr %[0-9]+, i16 0, i16 2, i64 %[0-9]+, i16 0, i8 %[0-9]+,' "instancing: mask from the operand"
want inst 'call i32 @nv_rq_read_committed_instance_idx' "instance_id"
want inst 'call i32 @nv_rq_read_committed_instance_id\(' "user_instance_id"
want inst 'call float @nv_rq_read_committed_triangle_v' "barycentrics"
want inst 'call i1 @nv_rq_read_committed_triangle_face' "front facing"
if grep -q '@air\.' "$t/ray.ll" "$t/inst.ll"; then no "an air.* call is left"; else ok "no air.* call left"; fi
# refusals: a non-default option and an intersection function table
sed 's/i32 0, i32 0, i32 0, i32 0, i32 0, i32 3/i32 7, i32 0, i32 0, i32 0, i32 0, i32 3/' "$R/air2nvvm/fixtures/metal-src/rt_inst.ll" > "$t/o.ll"
"$AS" "$t/o.ll" -o "$t/o.air"
if "$A" "$t/o.air" --entry rtInst --local-size 32,1,1 -o "$t/o.bc" 2> "$t/o.err"; then no "a non-default option was accepted"
elif grep -q "not measured" "$t/o.err"; then ok "unmeasured option value refused"; else no "option refused for another reason: $(head -c 200 "$t/o.err")"; fi
sed 's/ptr addrspace(1) %t, ptr null/ptr addrspace(1) %1, ptr null/' "$R/air2nvvm/fixtures/metal-src/rt_inst.ll" > "$t/f.ll"
"$AS" "$t/f.ll" -o "$t/f.air"
if "$A" "$t/f.air" --entry rtInst --local-size 32,1,1 -o "$t/f.bc" 2> "$t/f.err"; then no "a function table was accepted"
elif grep -q "intersection function table" "$t/f.err"; then ok "function table refused"; else no "table refused for another reason: $(head -c 200 "$t/f.err")"; fi
# the Apple corpus: every kernel translates; flags as Vulkan's RayFlags (constants fold)
C=$R/air2nvvm/fixtures/rt-src/rt_intersect.air; n=0; k=0
for e in $(grep -oE '^define void @[a-z_]+' "$R/air2nvvm/fixtures/rt-src/rt_intersect.ll" | sed 's/.*@//'); do
  n=$((n+1)); if "$A" "$C" --entry "$e" --local-size 32,1,1 -o "$t/c_$e.bc" --reflect "$t/c_$e.json" 2> "$t/c_$e.err"; then k=$((k+1)); "$DIS" "$t/c_$e.bc" -o "$t/c_$e.ll"
  else echo "  $e: $(head -c 160 "$t/c_$e.err")"; fi
done
[ $k = $n ] && ok "rt_intersect corpus $k/$n" || no "rt_intersect corpus $k/$n"
flag() { if grep -Eq "call void @nv_rq_trace\(ptr %[0-9]+, i16 0, i16 2, i64 %[0-9]+, i16 $2," "$t/c_$1.ll"; then ok "$1: flags $2"; else no "$1: flags $2"; fi; }
flag isect_default 0; flag isect_any 4; flag isect_cull_back 16; flag isect_cull_front 32; flag isect_opaque 1; flag isect_nonopaque 2
flag isect_cullgeom_tri 256; flag isect_cullgeom_bbox 512; flag query_flags 20
if grep -q 'xor i1 %[0-9]*, true' "$t/c_isect_ccw.ll" 2>/dev/null || ! grep -q 'triangle_face' "$t/c_isect_ccw.ll"; then ok "ccw: front_facing inverted or unused"; else no "ccw"; fi
want c_query_candidate 'call void @nv_rq_commit_procedural_primitive_hit\(ptr %[0-9]+, i16 0, float 5' "query: box commit with its distance"
want c_query_candidate 'call void @nv_rq_abort' "query: abort"
want c_isect_instancing_xform 'nv_rq_load_committed_world_to_object_row_2' "world_space_data: matrix rows"
if [ -n "$P" ]; then
  for m in ray inst c_query_candidate c_isect_instancing_xform; do
    python3 -I "$R/tools/air2glvc.py" "$t/$m.bc" "$t/$m.json" "$t/$m.glvc" >/dev/null
    NOTRACE=1 STAGES=reload,compile GLVCIN="$t/$m.glvc" UCOUT="$t/$m.nvuc" "$P" "$L" 3 > "$t/$m.log" 2>&1 || true
    if [ -s "$t/$m.nvuc" ]; then ok "$m: NVIDIA compiler -> NVuc ($(python3 -I "$R/tools/nvuc.py" info "$t/$m.nvuc" | grep -o "'instructions': [0-9]*"))"
    else no "$m: NVIDIA compiler refused (see log)"; tail -3 "$t/$m.log"; fi
  done
fi
[ $bad = 0 ] && echo "RT PASS" || { echo "RT FAIL $bad"; exit 1; }
