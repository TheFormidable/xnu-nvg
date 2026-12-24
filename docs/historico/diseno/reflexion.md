# Datos de reflexión en el AIR de los juegos

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/juegos/datos/reflexion.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Salida de `metal/tools/juegos/reflexion_air.py`: metadata del AIR de cada función de los metallibs de la caché Metal (Asphalt 8+: 324 funciones, Angry Birds Reloaded: 47), leída con llvm-dis. Solo nombres, tipos, recuentos e índices.

## angry (47 funciones)

### Buffers, texturas y samplers

| etapa | funciones | con buffers | con buffer con struct_type_info | máx. buffers | máx. texturas | máx. samplers |
|---|---|---|---|---|---|---|
| vertex | 20 | 19 | 19 | 6 | 0 | 0 |
| fragment | 27 | 18 | 18 | 2 | 4 | 4 |

| buffers por función | funciones |
|---|---|
| 0 | 10 |
| 1 | 17 |
| 2 | 3 |
| 3 | 11 |
| 4 | 5 |
| 6 | 1 |

| texturas por función | funciones |
|---|---|
| 0 | 21 |
| 1 | 24 |
| 2 | 1 |
| 4 | 1 |

| samplers por función | funciones |
|---|---|
| 0 | 21 |
| 1 | 24 |
| 2 | 1 |
| 4 | 1 |

| etapa | índice de buffer | espacio | acceso | arg_name | arg_type_name | buffers |
|---|---|---|---|---|---|---|
| fragment | 0 | 2 | read | FGlobals | FGlobals_Type | 18 |
| vertex | 0 | 2 | read | VGlobals | VGlobals_Type | 16 |
| vertex | 1 | 2 | read | UnityPerDraw | UnityPerDraw_Type | 12 |
| vertex | 2 | 2 | read | UnityPerFrame | UnityPerFrame_Type | 12 |
| vertex | 3 | 2 | read | UnityPerFrame | UnityPerFrame_Type | 5 |
| vertex | 2 | 2 | read | UnityPerDraw | UnityPerDraw_Type | 4 |
| vertex | 1 | 2 | read | UnityPerCamera | UnityPerCamera_Type | 3 |
| vertex | 1 | 2 | read | UnityLighting | UnityLighting_Type | 2 |
| vertex | 0 | 2 | read | UnityPerDraw | UnityPerDraw_Type | 2 |
| vertex | 1 | 2 | read | UnityPerFrame | UnityPerFrame_Type | 2 |
| fragment | 1 | 2 | read | UnityPerCamera | UnityPerCamera_Type | 1 |
| vertex | 3 | 2 | read | UnityPerDrawSprite | UnityPerDrawSprite_Type | 1 |
| vertex | 0 | 2 | read | UnityShadows | UnityShadows_Type | 1 |
| vertex | 2 | 2 | read | UnityShadows | UnityShadows_Type | 1 |
| vertex | 4 | 2 | read | UnityDrawCallInfo | UnityDrawCallInfo_Type | 1 |
| vertex | 5 | 1 | read | unity_ParticleInstanceData | unity_ParticleInstanceData_Type | 1 |

| struct_type_info | buffers |
|---|---|
| sí | 82 |

arg_type_size: de 4 a 768 bytes; arg_type_align_size: [16, 4]; buffer_size igual a arg_type_size en 81 de 82.

| miembros de primer nivel del struct | buffers |
|---|---|
| 1 | 21 |
| 2 | 10 |
| 3 | 2 |
| 5 | 19 |
| 8 | 2 |
| 9 | 4 |
| 10 | 1 |
| 11 | 19 |
| 20 | 3 |
| 27 | 1 |

| tipo de miembro | talla del elemento | array | miembros |
|---|---|---|---|
| float4 | 16 |  | 294 |
| float4 | 16 | array | 124 |
| float | 4 |  | 54 |
| int | 4 |  | 21 |
| float3 | 16 |  | 4 |
| float2 | 8 |  | 2 |
| uint | 4 | array | 1 |

Buffers con struct anidado: 0. Miembros con air.indirect_argument (argument buffers): 0. Tipos air.indirect_buffer: 0.

| etapa | índice de textura | arg_type_name | acceso | texturas |
|---|---|---|---|---|
| fragment | 0 | texture2d<float, sample> | sample | 26 |
| fragment | 1 | texture3d<float, sample> | sample | 1 |
| fragment | 1 | texture2d<float, sample> | sample | 1 |
| fragment | 2 | texture2d<float, sample> | sample | 1 |
| fragment | 3 | texture2d<float, sample> | sample | 1 |

| etapa | índice de sampler | samplers |
|---|---|---|
| fragment | 0 | 26 |
| fragment | 1 | 2 |
| fragment | 2 | 1 |
| fragment | 3 | 1 |

Argumentos con recuento > 1 (arrays de recursos): 0.

### Framebuffer fetch

Ninguna función lee un color attachment como entrada (ningún argumento air.render_target ni air.color en la lista de entradas), aunque todas las bibliotecas se compilaron con air.compile.framebuffer_fetch_enable.

### Atributos de vértice

Máximo por función: 4; funciones con stage_in: 20 de 20.

| tipo (air.arg_type_name) | atributos |
|---|---|
| float4 | 39 |
| float2 | 13 |
| float3 | 6 |

| atributos por función | funciones |
|---|---|
| 2 | 5 |
| 3 | 12 |
| 4 | 3 |

| location | atributos |
|---|---|
| 0 | 20 |
| 1 | 19 |
| 2 | 15 |
| 3 | 4 |

Entradas del vertex bajo function constant: air.base_instance mtl_BaseInstance (si has_base_vertex_instance).

Otras entradas del vertex: air.instance_id (1), air.base_instance (1).

Salidas del vertex (air.vertex_output): máximo 7 por función; tipos: float4 (31), float2 (17), float3 (3).

### Salidas del fragment

| render targets por función | funciones |
|---|---|
| 1 | 26 |
| 8 | 1 |

| color(n) | index | tipo | bajo function constant | salidas |
|---|---|---|---|---|
| expresión @_ZL32__metal_implicit_attr_int_expr_0 | 0 | float4 |  | 26 |
| 0 | 0 | float4 | clearTarget0 | 1 |
| 1 | 0 | float4 | clearTarget1 | 1 |
| 2 | 0 | float4 | clearTarget2 | 1 |
| 3 | 0 | float4 | clearTarget3 | 1 |
| 4 | 0 | float4 | clearTarget4 | 1 |
| 5 | 0 | float4 | clearTarget5 | 1 |
| 6 | 0 | float4 | clearTarget6 | 1 |
| 7 | 0 | float4 | clearTarget7 | 1 |

Entradas interpoladas del fragment (air.fragment_input), tipos: float4 (51), float2 (22).
Otras entradas del fragment: air.position (2).

### Function constants

| nombre | tipo | índice | funciones |
|---|---|---|---|
| rp_output_remap_mask | uint | 1 | 26 |
| mask | uint | 120 | 1 |
| has_base_vertex_instance | bool | 4 | 1 |

### Lo que ya da air2nvvm

`air2nvvm --classify --fc-default` traduce 21 de 47; en 21 de ellas sus "arguments" (buffer, texture, sampler) coinciden en número y tipo con la metadata. Trae índice, acceso, arg_type_name, address_space, data_size (arg_type_size), alignment y buffer_size, pero los miembros solo los lista para air.indirect_buffer (argument buffers): los de un buffer normal con struct_type_info no salen (buffers con miembros en su salida: 0).

### --fc explícito para rp_output_remap_mask

| etapa | con --fc-default | rp_output_remap_mask=0 | rp_output_remap_mask=15 | funciones |
|---|---|---|---|---|
| fragment | expected integer metadata | {"status": "refused", "category": "metadata", "message": "expected integer metadata"} | {"status": "refused", "category": "metadata", "message": "expected integer metadata"} | 26 |

## asphalt (324 funciones)

### Buffers, texturas y samplers

| etapa | funciones | con buffers | con buffer con struct_type_info | máx. buffers | máx. texturas | máx. samplers |
|---|---|---|---|---|---|---|
| vertex | 163 | 161 | 161 | 1 | 0 | 0 |
| fragment | 161 | 160 | 160 | 1 | 6 | 6 |

| buffers por función | funciones |
|---|---|
| 0 | 3 |
| 1 | 321 |

| texturas por función | funciones |
|---|---|
| 0 | 167 |
| 1 | 60 |
| 2 | 35 |
| 3 | 18 |
| 4 | 16 |
| 5 | 22 |
| 6 | 6 |

| samplers por función | funciones |
|---|---|
| 0 | 167 |
| 1 | 60 |
| 2 | 35 |
| 3 | 18 |
| 4 | 16 |
| 5 | 22 |
| 6 | 6 |

| etapa | índice de buffer | espacio | acceso | arg_name | arg_type_name | buffers |
|---|---|---|---|---|---|---|
| vertex | 2 | 2 | read | cb | ConstantBuffer | 161 |
| fragment | 0 | 2 | read | cb | ConstantBuffer | 160 |

| struct_type_info | buffers |
|---|---|
| sí | 321 |

arg_type_size: de 4 a 4896 bytes; arg_type_align_size: [16, 4, 8]; buffer_size igual a arg_type_size en 321 de 321.

| miembros de primer nivel del struct | buffers |
|---|---|
| 1 | 22 |
| 2 | 34 |
| 3 | 18 |
| 4 | 16 |
| 5 | 10 |
| 6 | 8 |
| 7 | 21 |
| 8 | 20 |
| 9 | 20 |
| 10 | 18 |
| 11 | 16 |
| 12 | 8 |
| 13 | 12 |
| 14 | 6 |
| 15 | 13 |
| 16 | 7 |
| 17 | 18 |
| 18 | 10 |
| 19 | 11 |
| 20 | 8 |
| 21 | 4 |
| 22 | 4 |
| 23 | 3 |
| 24 | 2 |
| 25 | 3 |
| 26 | 2 |
| 27 | 4 |
| 31 | 3 |

| tipo de miembro | talla del elemento | array | miembros |
|---|---|---|---|
| float | 4 |  | 1273 |
| float3 | 16 |  | 684 |
| float4x4 | 64 |  | 567 |
| float4 | 16 |  | 313 |
| float2 | 8 |  | 221 |
| float3 | 16 | array | 160 |
| float4 | 16 | array | 38 |
| int | 4 |  | 8 |

Buffers con struct anidado: 0. Miembros con air.indirect_argument (argument buffers): 0. Tipos air.indirect_buffer: 0.

| etapa | índice de textura | arg_type_name | acceso | texturas |
|---|---|---|---|---|
| fragment | 0 | texture2d<float, sample> | sample | 157 |
| fragment | 1 | texture2d<float, sample> | sample | 97 |
| fragment | 2 | texture2d<float, sample> | sample | 62 |
| fragment | 3 | texture2d<float, sample> | sample | 42 |
| fragment | 4 | texture2d<float, sample> | sample | 26 |
| fragment | 5 | texture2d<float, sample> | sample | 6 |
| fragment | 4 | texturecube<float, sample> | sample | 2 |
| fragment | 3 | texturecube<float, sample> | sample | 2 |

| etapa | índice de sampler | samplers |
|---|---|---|
| fragment | 0 | 157 |
| fragment | 1 | 97 |
| fragment | 2 | 62 |
| fragment | 3 | 44 |
| fragment | 4 | 28 |
| fragment | 5 | 6 |

Argumentos con recuento > 1 (arrays de recursos): 0.

### Framebuffer fetch

Ninguna función lee un color attachment como entrada (ningún argumento air.render_target ni air.color en la lista de entradas), aunque todas las bibliotecas se compilaron con air.compile.framebuffer_fetch_enable.

### Atributos de vértice

Máximo por función: 7; funciones con stage_in: 163 de 163.

| tipo (air.arg_type_name) | atributos |
|---|---|
| float3 | 227 |
| float2 | 211 |
| float4 | 84 |
| uint4 | 22 |

| atributos por función | funciones |
|---|---|
| 1 | 3 |
| 2 | 48 |
| 3 | 53 |
| 4 | 27 |
| 5 | 18 |
| 6 | 10 |
| 7 | 4 |

| location | atributos |
|---|---|
| 0 | 163 |
| 1 | 160 |
| 2 | 112 |
| 3 | 59 |
| 4 | 32 |
| 5 | 14 |
| 6 | 4 |

Salidas del vertex (air.vertex_output): máximo 8 por función; tipos: float2 (280), half (107), half3 (56), float3 (52), half2 (43), half4 (35), float4 (14), float (11).

### Salidas del fragment

| render targets por función | funciones |
|---|---|
| 1 | 161 |

| color(n) | index | tipo | bajo function constant | salidas |
|---|---|---|---|---|
| 0 | 0 | half4 |  | 161 |

Entradas interpoladas del fragment (air.fragment_input), tipos: float2 (279), half (102), float3 (54), half3 (51), half4 (37), half2 (34), float4 (17), float (11).
Otras entradas del fragment: air.position (161).

### Lo que ya da air2nvvm

`air2nvvm --classify --fc-default` traduce 324 de 324; en 324 de ellas sus "arguments" (buffer, texture, sampler) coinciden en número y tipo con la metadata. Trae índice, acceso, arg_type_name, address_space, data_size (arg_type_size), alignment y buffer_size, pero los miembros solo los lista para air.indirect_buffer (argument buffers): los de un buffer normal con struct_type_info no salen (buffers con miembros en su salida: 0).
