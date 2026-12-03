# air2nvvm over the real-AIR corpus

464 entry functions in 217 modules.

| category | functions |
|---|---|
| compiled-unverified | 330 |
| pending-metadata | 43 |
| pending-resource | 32 |
| pending-stage | 32 |
| pending-intrinsic | 14 |
| legalization-error | 10 |
| nvidia-compiler-error | 3 |

| stage | category | functions |
|---|---|---|
| fragment | compiled-unverified | 110 |
| fragment | legalization-error | 5 |
| fragment | pending-intrinsic | 2 |
| fragment | pending-metadata | 3 |
| fragment | pending-resource | 11 |
| intersection | pending-stage | 1 |
| kernel | compiled-unverified | 131 |
| kernel | legalization-error | 2 |
| kernel | nvidia-compiler-error | 2 |
| kernel | pending-intrinsic | 12 |
| kernel | pending-metadata | 35 |
| kernel | pending-resource | 19 |
| mesh | pending-stage | 5 |
| object | pending-stage | 1 |
| vertex | compiled-unverified | 89 |
| vertex | legalization-error | 3 |
| vertex | nvidia-compiler-error | 1 |
| vertex | pending-metadata | 5 |
| vertex | pending-resource | 2 |
| visible | pending-stage | 25 |

## Pending AIR intrinsics (functions blocked by each)

- `air.simdgroup_matrix_8x8_init_diag.v64f32.f32`: 4
- `gather with an offset`: 4
- `air.simdgroup_matrix_8x8_load.v64f16.p3f16`: 3
- `air.simdgroup_matrix_8x8_multiply_accumulate.v64f32.v64f16.v64f16.v64f32`: 3
- `air.simdgroup_matrix_8x8_store.v64f32.p3f32`: 3
- `air.get_sample_position.v2f32`: 1
- `air.sincos.f32`: 1
- `air.simdgroup_matrix_8x8_init_filled.v64f32.f32`: 1
- `air.simdgroup_matrix_8x8_load.v64f32.p1f32`: 1
- `air.simdgroup_matrix_8x8_multiply_accumulate.v64f32.v64f32.v64f32.v64f32`: 1
- `air.simdgroup_matrix_8x8_store.v64f32.p1f32`: 1
- `texture operation air.read_depth_2d.f32`: 1
- `texture operation air.read_depth_2d_ms.f32`: 1
- `texture operation air.read_depth_2d_ms_array.f32`: 1
- `air.fence_texture_2d`: 1
- `sample with a run-time offset`: 1
- `texture operation air.gather_compare_depth_2d.f32`: 1

## Other refusals

- 25 x visible functions are not translated yet
- 15 x argument kind not translated yet: air.imageblock
- 6 x sample not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argument buff
- 6 x argument kind not translated yet: air.visible_function_table
- 6 x argument kind not translated yet: air.instance_acceleration_structure
- 6 x texture read not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argumen
- 6 x write to a mip level other than 0
- 5 x mesh functions are not translated yet
- 5 x a texture or sampler handle used as data (argument buffer or stored pointer)
- 4 x argument kind not translated yet: air.primitive_acceleration_structure
- 4 x a static initializer that is not a function-constant copy
- 4 x texture query not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argume
- 3 x argument kind not translated yet: air.patch_control_point_input
- 3 x a static initializer with control flow
- 2 x exit 0; reload rc=0; compile rc=0
- 2 x texture type array<texture2d<float, sample>, 4>
- 1 x intersection functions are not translated yet
- 1 x output not translated yet: air.clip_distance
- 1 x expected integer metadata
- 1 x lost global nvmtl.texture.1
- 1 x argument kind not translated yet: air.base_instance
- 1 x constant-space global without a value: _Z9rk18f_opt.MTL_FC_INIT_1_i
- 1 x object functions are not translated yet
- 1 x argument kind not translated yet: air.primitive_id
- 1 x output not translated yet: air.stencil
- 1 x result type of air.atomic.global.cmpxchg.weak.i32
- 1 x buffer without location_index
- 1 x function constant 5 of a vector/struct type
- 1 x argument kind not translated yet: air.quadgroups_per_threadgroup
- 1 x stage_in of a kernel or patch input
- 1 x exit -4; reload rc=0; compile rc=?
- 1 x texture type array<texture_buffer<float, read>, 3>
- 1 x texture type array<texture2d<float, write>, 3>
- 1 x texture write not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argume
