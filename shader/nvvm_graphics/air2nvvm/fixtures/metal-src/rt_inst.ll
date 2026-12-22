; rt_inst: intersector<triangle_data, instancing>::intersect(ray, as, mask) with no intersection functions, written in the
; shape Apple's compiler gives (metal 32023.883; operand list as fixtures/metaltest/ray.ll plus the mask after the
; structure and a second trailing i1): it writes every result field. For check_rt.sh.
source_filename = "rt_inst.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

define void @rtInst(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %m = and i32 %2, 255
  %t = tail call ptr addrspace(1) @air.get_null_intersection_function_table()
  %h = tail call { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float> <float 0.0, float 0.0, float 1.0>, <3 x float> <float 0.0, float 0.0, float -1.0>, float 0x3F50624DE0000000, float 1.000000e+01, ptr addrspace(1) %0, i32 %m, ptr addrspace(1) %t, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false, i1 false)
  %ty = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 0
  %d = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 1
  %p = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 2
  %g = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 3
  %ii = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 5
  %ui = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 6
  %uv = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 7
  %ff = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %h, 8
  %u = extractelement <2 x float> %uv, i64 0
  %v = extractelement <2 x float> %uv, i64 1
  %db = bitcast float %d to i32
  %ub = bitcast float %u to i32
  %vb = bitcast float %v to i32
  %fz = zext i1 %ff to i32
  %base = mul i32 %2, 9
  %b0 = zext i32 %base to i64
  %q0 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %b0
  store i32 %ty, ptr addrspace(1) %q0, align 4
  %q1 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 1
  store i32 %db, ptr addrspace(1) %q1, align 4
  %q2 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 2
  store i32 %p, ptr addrspace(1) %q2, align 4
  %q3 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 3
  store i32 %g, ptr addrspace(1) %q3, align 4
  %q4 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 4
  store i32 %ii, ptr addrspace(1) %q4, align 4
  %q5 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 5
  store i32 %ui, ptr addrspace(1) %q5, align 4
  %q6 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 6
  store i32 %ub, ptr addrspace(1) %q6, align 4
  %q7 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 7
  store i32 %vb, ptr addrspace(1) %q7, align 4
  %q8 = getelementptr inbounds i32, ptr addrspace(1) %q0, i64 8
  store i32 %fz, ptr addrspace(1) %q8, align 4
  ret void
}

declare ptr addrspace(1) @air.get_null_intersection_function_table() local_unnamed_addr
declare { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1), i32, ptr addrspace(1), ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1) local_unnamed_addr

attributes #0 = { mustprogress nounwind willreturn }

!air.kernel = !{!1}
!1 = !{ptr @rtInst, !2, !3}
!2 = !{}
!3 = !{!4, !5, !6}
!4 = !{i32 0, !"air.instance_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<instancing>", !"air.arg_name", !"accel"}
!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!6 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
