# C-137 (air_rows): a large straight-line kernel, as an ML / vision kernel after Apple's unrolling: n blocks of a
# constant load, a fast sin and a precise exp2 (each a metal_math library call), a threadgroup store and load and a
# select. Own reproducer. usage: python3 -I air_rows_big.py <n> <air_rows.ll (for its target lines)>  > big.ll
import sys
n = int(sys.argv[1])
F = sys.argv[2]
s = open(F).read()
hdr = s[:s.index('\n', s.index('target triple')) + 1]
o = [hdr, '@tg = internal unnamed_addr addrspace(3) global [1024 x float] undef, align 4',
     'define void @big(ptr addrspace(1) noundef "air-buffer-no-alias" %0, ptr addrspace(2) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {',
     '  %i = zext i32 %2 to i64', '  %v0 = uitofp i32 %2 to float']
for k in range(n):
    o += [f'  %c{k} = getelementptr inbounds float, ptr addrspace(2) %1, i64 {k % 4096}',
          f'  %w{k} = load float, ptr addrspace(2) %c{k}, align 4',
          f'  %s{k} = tail call fast float @air.fast_sin.f32(float %v{k})',
          f'  %e{k} = tail call float @air.exp2.f32(float %w{k})',
          f'  %m{k} = fmul fast float %s{k}, %e{k}',
          f'  %q{k} = and i64 %i, {k % 1024}',
          f'  %t{k} = getelementptr inbounds float, ptr addrspace(3) @tg, i64 %q{k}',
          f'  store float %m{k}, ptr addrspace(3) %t{k}, align 4',
          f'  %r{k} = load float, ptr addrspace(3) %t{k}, align 4',
          f'  %b{k} = fcmp olt float %r{k}, %w{k}',
          f'  %v{k+1} = select i1 %b{k}, float %r{k}, float %m{k}']
o += ['  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i', f'  store float %v{n}, ptr addrspace(1) %p, align 4', '  ret void', '}',
      'declare float @air.fast_sin.f32(float) #2', 'declare float @air.exp2.f32(float) #2',
      'attributes #0 = { convergent mustprogress nounwind }', 'attributes #2 = { mustprogress nofree nounwind readnone willreturn }',
      '!air.kernel = !{!1}', '!1 = !{ptr @big, !2, !3}', '!2 = !{}', '!3 = !{!4, !5, !6}',
      '!4 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"d"}',
      '!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"c"}',
      '!6 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}']
print('\n'.join(o))
