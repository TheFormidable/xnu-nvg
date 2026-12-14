

#include <metal_stdlib>

#define ANGLE_ALWAYS_INLINE __attribute__((always_inline))

ANGLE_ALWAYS_INLINE int ANGLE_int_clamp(int value, int minValue, int maxValue)
{
    return ((value < minValue) ?  minValue : ((value > maxValue) ? maxValue : value));
};

#if TRANSFORM_FEEDBACK_ENABLED
    #define __VERTEX_OUT(args) void
#else
    #define __VERTEX_OUT(args) args
#endif

#pragma clang diagnostic ignored "-Wunused-value"
template <typename X, typename Y>
ANGLE_ALWAYS_INLINE X ANGLE_rshift(X x, Y y)
{
    return x >> (y & Y(31));
}

#define ANGLE_SAMPLE_COMPARE_GRADIENT_INDEX   0
#define ANGLE_RASTERIZATION_DISCARD_INDEX     1
#define ANGLE_MULTISAMPLED_RENDERING_INDEX    2
#define ANGLE_DEPTH_WRITE_ENABLED_INDEX       3
#define ANGLE_EMULATE_ALPHA_TO_COVERAGE_INDEX 4
#define ANGLE_WRITE_HELPER_SAMPLE_MASK_INDEX  5

constant bool ANGLEUseSampleCompareGradient [[function_constant(ANGLE_SAMPLE_COMPARE_GRADIENT_INDEX)]];
constant bool ANGLERasterizerDisabled       [[function_constant(ANGLE_RASTERIZATION_DISCARD_INDEX)]];
constant bool ANGLEMultisampledRendering    [[function_constant(ANGLE_MULTISAMPLED_RENDERING_INDEX)]];
constant bool ANGLEDepthWriteEnabled        [[function_constant(ANGLE_DEPTH_WRITE_ENABLED_INDEX)]];
constant bool ANGLEEmulateAlphaToCoverage   [[function_constant(ANGLE_EMULATE_ALPHA_TO_COVERAGE_INDEX)]];
constant bool ANGLEWriteHelperSampleMask    [[function_constant(ANGLE_WRITE_HELPER_SAMPLE_MASK_INDEX)]];

#define ANGLE_ALPHA0

struct ANGLEDepthRangeParams
{
  float ANGLE_near;
  float ANGLE_far;
  float ANGLE_diff;
};

struct ANGLEUniformBlock
{
  metal::float2 ANGLE_depthRange;
  uint32_t ANGLE_renderArea;
  uint32_t ANGLE_flipXY;
  uint32_t ANGLE_misc;
  int ANGLE_baseInstance;
  metal::uint2 ANGLE_acbBufferOffsets;
  metal::int4 ANGLE_xfbBufferOffsets;
  int ANGLE_xfbVerticesPerInstance;
  uint32_t ANGLE_coverageMask;
  metal::uint2 ANGLE_unused;
};

struct ANGLE_UserUniforms
{
  metal::float3 _uright;
  metal::float3 _uforward;
  metal::float3 _uup;
  float _ux;
  float _uy;
};

struct ANGLE_VertexOut
{
  metal::float3 _udir;
  metal::float3 _ulocaldir;
  metal::float4 gl_Position [[position]];
  float gl_PointSize [[point_size]];
};

struct ANGLE_VertexIn
{
  metal::float4 _uposition __unassigned_attribute__;
};

metal::float4 ANGLE_sbcb(float ANGLE_sbcc, float ANGLE_sbcd, float ANGLE_sbce, float ANGLE_sbcf)
{
  metal::float4 ANGLE_sbd0 = metal::float4(ANGLE_sbcc, ANGLE_sbcd, ANGLE_sbce, ANGLE_sbcf);
  return ANGLE_sbd0;;
}

void ANGLE__0_main(thread ANGLE_VertexOut & ANGLE_vertexOut, thread ANGLE_VertexIn & ANGLE_vertexIn, constant ANGLE_UserUniforms & ANGLE_userUniforms)
{
  ANGLE_vertexOut.gl_Position = metal::float4(0.0f, 0.0f, 0.0f, 0.0f);
  ANGLE_vertexOut._ulocaldir = metal::float3(0.0f, 0.0f, 0.0f);
  ANGLE_vertexOut._udir = metal::float3(0.0f, 0.0f, 0.0f);
  ANGLE_vertexOut.gl_Position = ANGLE_vertexIn._uposition;
  metal::float3 ANGLE_sbd1 = (ANGLE_userUniforms._uright * ANGLE_vertexIn._uposition.x);
  metal::float3 ANGLE_sbd2 = (ANGLE_sbd1 * ANGLE_userUniforms._ux);
  metal::float3 ANGLE_sbd3 = (ANGLE_userUniforms._uforward + ANGLE_sbd2);
  metal::float3 ANGLE_sbd4 = (ANGLE_userUniforms._uup * ANGLE_vertexIn._uposition.y);
  metal::float3 ANGLE_sbd5 = (ANGLE_sbd4 * ANGLE_userUniforms._uy);
  ANGLE_vertexOut._udir = (ANGLE_sbd3 + ANGLE_sbd5);
  ANGLE_vertexOut._ulocaldir.x = (ANGLE_vertexIn._uposition.x * ANGLE_userUniforms._ux);
  ANGLE_vertexOut._ulocaldir.y = (ANGLE_vertexIn._uposition.y * ANGLE_userUniforms._uy);
  ANGLE_vertexOut._ulocaldir.z = -1.0f;
}

vertex __VERTEX_OUT(ANGLE_VertexOut)  main0(ANGLE_VertexIn ANGLE_vertexIn [[stage_in]], constant ANGLE_UserUniforms & ANGLE_userUniforms [[buffer(19)]], constant ANGLEUniformBlock & ANGLE_angleUniforms [[buffer(17)]], uint32_t ANGLE_instanceIdMod [[instance_id]], uint32_t ANGLE_baseInstance [[base_instance]], uint32_t ANGLE_vertexIDMetal [[vertex_id]] @@XFB-Bindings@@ )
{
  ANGLE_VertexOut ANGLE_vertexOut;
  {
    ANGLE_vertexOut.gl_PointSize = 1.0f;
    ANGLE__0_main(ANGLE_vertexOut, ANGLE_vertexIn, ANGLE_userUniforms);
    ANGLE_@@XFB-OUT@@
    float ANGLE_sbda;
    if (ANGLE_angleUniforms.ANGLE_depthRange.y < ANGLE_angleUniforms.ANGLE_depthRange.x)
    {
      ANGLE_sbda = -1.0f;
    }
    else
    {
      ANGLE_sbda = 1.0f;
    }
    ANGLE_vertexOut.gl_Position.z = (ANGLE_vertexOut.gl_Position.z * ANGLE_sbda);
    uint32_t ANGLE_sbdc = ANGLE_rshift(ANGLE_angleUniforms.ANGLE_misc, 20u);
    uint32_t ANGLE_sbdd = (ANGLE_sbdc & 1u);
    bool ANGLE_sbde = bool(ANGLE_sbdd);
    if (ANGLE_sbde)
    {
      float ANGLE_sbdf = (ANGLE_vertexOut.gl_Position.z + ANGLE_vertexOut.gl_Position.w);
      ANGLE_vertexOut.gl_Position.z = (ANGLE_sbdf * 0.5f);
    } else {}
    metal::float4 ANGLE_sbe1 = metal::unpack_snorm4x8_to_float(ANGLE_angleUniforms.ANGLE_flipXY);
    ANGLE_vertexOut.gl_Position.y = (ANGLE_vertexOut.gl_Position.y * ANGLE_sbe1.w);
    if (ANGLERasterizerDisabled)
    {
      ANGLE_vertexOut.gl_Position = ANGLE_sbcb(-3.0f, -3.0f, -3.0f, 1.0f);
    } else {}
  }
  #if TRANSFORM_FEEDBACK_ENABLED
  return;
  #else
  return ANGLE_vertexOut;
  #endif

}

