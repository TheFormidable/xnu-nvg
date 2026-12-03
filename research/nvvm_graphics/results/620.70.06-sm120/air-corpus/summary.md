# air2nvvm over the real-AIR corpus

464 entry functions in 217 modules.

| category | functions |
|---|---|
| compiled-unverified | 251 |
| pending-metadata | 122 |
| pending-resource | 32 |
| pending-stage | 32 |
| pending-intrinsic | 22 |
| nvidia-compiler-error | 3 |
| legalization-error | 2 |

| stage | category | functions |
|---|---|---|
| fragment | compiled-unverified | 77 |
| fragment | legalization-error | 1 |
| fragment | pending-intrinsic | 2 |
| fragment | pending-metadata | 40 |
| fragment | pending-resource | 11 |
| intersection | pending-stage | 1 |
| kernel | compiled-unverified | 109 |
| kernel | legalization-error | 1 |
| kernel | nvidia-compiler-error | 2 |
| kernel | pending-intrinsic | 20 |
| kernel | pending-metadata | 50 |
| kernel | pending-resource | 19 |
| mesh | pending-stage | 5 |
| object | pending-stage | 1 |
| vertex | compiled-unverified | 65 |
| vertex | nvidia-compiler-error | 1 |
| vertex | pending-metadata | 32 |
| vertex | pending-resource | 2 |
| visible | pending-stage | 25 |

## Pending AIR intrinsics (functions blocked by each)

- `air.simdgroup_matrix_8x8_init_diag.v64f32.f32`: 4
- `gather with an offset`: 4
- `air.simdgroup_matrix_8x8_load.v64f16.p3f16`: 3
- `air.simdgroup_matrix_8x8_multiply_accumulate.v64f32.v64f16.v64f16.v64f32`: 3
- `air.simdgroup_matrix_8x8_store.v64f32.p3f32`: 3
- `air.get_sample_position.v2f32`: 1
- `air.load.device_coherent.f32.p1f32`: 1
- `air.load.device_coherent.i32.p1i32`: 1
- `air.store.device_coherent.f32.p1f32`: 1
- `air.store.device_coherent.i32.p1i32`: 1
- `air.mad_sat.s.i32`: 1
- `air.mad_sat.u.i32`: 1
- `air.mad_sat.s.v4i32`: 1
- `air.mad24.s.i32`: 1
- `air.fmedian3.f32`: 1
- `air.ldexp.f32`: 1
- `air.ldexp.v4f32`: 1
- `air.pack.snorm2x16.v2f32`: 1
- `air.pack.snorm4x8.v4f32`: 1
- `air.pack.unorm2x16.v2f32`: 1
- `air.pack.unorm4x8.v4f32`: 1
- `air.unpack.snorm2x16.v2f32`: 1
- `air.unpack.snorm4x8.v4f32`: 1
- `air.unpack.unorm2x16.v2f16`: 1
- `air.unpack.unorm2x16.v2f32`: 1
- `air.unpack.unorm4x8.v4f16`: 1
- `air.unpack.unorm4x8.v4f32`: 1
- `air.pack.unorm.rgb565.v3f16`: 1
- `air.pack.unorm.rgb565.v3f32`: 1
- `air.simdgroup_matrix_8x8_init_filled.v64f32.f32`: 1
- `air.simdgroup_matrix_8x8_load.v64f32.p1f32`: 1
- `air.simdgroup_matrix_8x8_multiply_accumulate.v64f32.v64f32.v64f32.v64f32`: 1
- `air.simdgroup_matrix_8x8_store.v64f32.p1f32`: 1
- `texture operation air.read_depth_2d.f32`: 1
- `texture operation air.read_depth_2d_ms.f32`: 1
- `texture operation air.read_depth_2d_ms_array.f32`: 1
- `air.fence_texture_2d`: 1
- `sample with a run-time offset`: 1
- `air.is_uniform.i32`: 1
- `air.unpack.unorm.rgb565.v3f16`: 1
- `air.unpack.unorm.rgb565.v3f32`: 1
- `texture operation air.gather_compare_depth_2d.f32`: 1

## Other refusals

- 25 x visible functions are not translated yet
- 15 x argument kind not translated yet: air.imageblock
- 12 x argument kind not translated yet: air.render_target
- 8 x function constant 0 (rt_use_table) needs --fc 0=value
- 7 x argument kind not translated yet: air.amplification_id
- 6 x sample not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argument buff
- 6 x argument kind not translated yet: air.visible_function_table
- 6 x texture read not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argumen
- 6 x write to a mip level other than 0
- 5 x mesh functions are not translated yet
- 5 x a texture or sampler handle used as data (argument buffer or stored pointer)
- 4 x texture query not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argume
- 4 x function constant 1 (tg_fc_half) needs --fc 1=value
- 3 x function constant 0 (salt) needs --fc 0=value
- 3 x argument kind not translated yet: air.patch_control_point_input
- 3 x function constant 3 (k29_v2_real) needs --fc 3=value
- 2 x output not translated yet: air.point_size
- 2 x argument kind not translated yet: air.primitive_acceleration_structure
- 2 x exit 0; reload rc=0; compile rc=0
- 2 x function constant 0 (fc_red) needs --fc 0=value
- 2 x function constant 0 (fci_col) needs --fc 0=value
- 2 x function constant 0 (fck_scale) needs --fc 0=value
- 2 x function constant 0 (fco_gen) needs --fc 0=value
- 2 x function constant 0 (fco_tint) needs --fc 0=value
- 2 x function constant 0 (rk18_twice) needs --fc 0=value
- 2 x function constant 0 (rk18e_mode) needs --fc 0=value
- 2 x function constant 0 (rk18f_on) needs --fc 0=value
- 2 x function constant 0 (rk21_tables) needs --fc 0=value
- 2 x function constant 0 (rk21b_word) needs --fc 0=value
- 2 x function constant 0 (rk21c_word) needs --fc 0=value
- 2 x function constant 0 (rk22c_tables) needs --fc 0=value
- 2 x function constant 0 (rk22d_mode) needs --fc 0=value
- 2 x function constant 0 (rk23c_dither) needs --fc 0=value
- 2 x function constant 0 (rk23d_state) needs --fc 0=value
- 2 x function constant 0 (rk23e_a) needs --fc 0=value
- 2 x function constant 0 (rlc_n) needs --fc 0=value
- 2 x function constant 0 (use_scale) needs --fc 0=value
- 2 x texture type array<texture2d<float, sample>, 4>
- 1 x argument kind not translated yet: air.render_target_array_index
- 1 x integer render target (NVIDIA's integer RT write not measured yet)
