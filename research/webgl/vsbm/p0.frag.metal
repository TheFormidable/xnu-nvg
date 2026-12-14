

#include <metal_stdlib>

#define ANGLE_ALWAYS_INLINE __attribute__((always_inline))

ANGLE_ALWAYS_INLINE int ANGLE_int_clamp(int value, int minValue, int maxValue)
{
    return ((value < minValue) ?  minValue : ((value > maxValue) ? maxValue : value));
};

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

constant bool ANGLESampleMaskWriteEnabled = ANGLEMultisampledRendering;
#pragma clang diagnostic ignored "-Wunused-value"
template <typename X, typename Y, typename Z = metal::conditional_t<metal::is_scalar_v<Y>, X, Y>>
ANGLE_ALWAYS_INLINE Z ANGLE_addInt(X x, Y y)
{
    using U = metal::make_unsigned_t<Z>;
    return as_type<Z>(U(Z(x)) + U(Z(y)));
}

ANGLE_ALWAYS_INLINE int ANGLE_postIncrementInt(thread int &x) { int r = x; x = ANGLE_addInt(x, 1); return r; }
ANGLE_ALWAYS_INLINE metal::int2 ANGLE_postIncrementInt(thread metal::int2 &x) { metal::int2 r = x; x = ANGLE_addInt(x, 1); return r; }
ANGLE_ALWAYS_INLINE metal::int3 ANGLE_postIncrementInt(thread metal::int3 &x) { metal::int3 r = x; x = ANGLE_addInt(x, 1); return r; }
ANGLE_ALWAYS_INLINE metal::int4 ANGLE_postIncrementInt(thread metal::int4 &x) { metal::int4 r = x; x = ANGLE_addInt(x, 1); return r; }

template <typename X, typename Y, typename Z = metal::conditional_t<metal::is_scalar_v<Y>, X, Y>>
ANGLE_ALWAYS_INLINE Z ANGLE_subInt(X x, Y y)
{
    using U = metal::make_unsigned_t<Z>;
    return as_type<Z>(U(Z(x)) - U(Z(y)));
}

template <typename X, typename Y>
ANGLE_ALWAYS_INLINE X ANGLE_rshift(X x, Y y)
{
    return x >> (y & Y(31));
}

template <typename X, typename Y>
ANGLE_ALWAYS_INLINE X ANGLE_ilshift(X x, Y y)
{
    using UX = metal::make_unsigned_t<X>;
    return as_type<X>(UX(x) << (y & Y(31)));
}

template <typename X, typename Y>
ANGLE_ALWAYS_INLINE X ANGLE_ftoi(Y y)
{
    Y min = Y(metal::numeric_limits<X>::min());
    Y max = Y(metal::numeric_limits<X>::max()) * Y(1.0f - 0x1.0p-24f);
    return X(metal::clamp(y, min, max));
}

template <typename X, typename Y, typename Z = metal::conditional_t<metal::is_scalar_v<Y>, X, Y>>
ANGLE_ALWAYS_INLINE Z ANGLE_imul(X x, Y y)
{
    using U = metal::make_unsigned_t<Z>;
    return as_type<Z>(U(Z(x)) * U(Z(y)));
}

template <typename X, typename Y>
ANGLE_ALWAYS_INLINE X ANGLE_ulshift(X x, Y y)
{
    return x << (y & Y(31));
}

struct ANGLE_InvocationFragmentGlobals
{
  metal::float4 gl_FragCoord [[position]];
};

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

struct ANGLE_NonConstGlobals
{
  metal::float4 ANGLE_flippedFragCoord;
  metal::float3 _uver;
  int _usign;
  float _uv;
  float _uv1;
  float _uv2;
  float _ur1;
  float _ur2;
  float _ur3;
  float _ur4;
  float _um1;
  float _um2;
  float _um3;
  metal::float3 _un;
  metal::float3 _ureflect;
  metal::float3 _ucolor;
};

struct ANGLE_UserUniforms
{
  metal::float3 _uright;
  metal::float3 _uforward;
  metal::float3 _uup;
  metal::float3 _uorigin;
  float _ulen;
};

struct ANGLE_FragmentOut
{
  metal::float4 gl_FragColor [[color(0)]];
  uint32_t ANGLE_metal_SampleMask [[sample_mask, function_constant(ANGLESampleMaskWriteEnabled)]];
};

struct ANGLE_FragmentIn
{
  metal::float3 _udir;
  metal::float3 _ulocaldir;
};

void ANGLE_initGlobals(thread ANGLE_NonConstGlobals & ANGLE_nonConstGlobals);
float _ukernal(metal::float3 ANGLE_sbda);

metal::float2 ANGLE_sc03(float ANGLE_sc04, float ANGLE_sc05)
{
  metal::float2 ANGLE_sc06 = metal::float2(ANGLE_sc04, ANGLE_sc05);
  return ANGLE_sc06;;
}

metal::float2 ANGLE_sc00(float ANGLE_sc01, float ANGLE_sc02)
{
  metal::float2 ANGLE_sc07 = metal::float2(ANGLE_sc01, ANGLE_sc02);
  return ANGLE_sc07;;
}

metal::float4 ANGLE_sbfb(float ANGLE_sbfc, float ANGLE_sbfd, float ANGLE_sbfe, float ANGLE_sbff)
{
  metal::float4 ANGLE_sc08 = metal::float4(ANGLE_sbfc, ANGLE_sbfd, ANGLE_sbfe, ANGLE_sbff);
  return ANGLE_sc08;;
}

metal::float3 ANGLE_sbf7(float ANGLE_sbf8, float ANGLE_sbf9, float ANGLE_sbfa)
{
  metal::float3 ANGLE_sc09 = metal::float3(ANGLE_sbf8, ANGLE_sbf9, ANGLE_sbfa);
  return ANGLE_sc09;;
}

float _ukernal(metal::float3 ANGLE_sbda)
{
  metal::float3 ANGLE_sbdb = metal::float3(0.0f, 0.0f, 0.0f);
  float ANGLE_sbdc = 0.0f;
  float ANGLE_sbdd = 0.0f;
  float ANGLE_sbde = 0.0f;
  float ANGLE_sbdf = 0.0f;
  ANGLE_sbdb = ANGLE_sbda;
  {
    int ANGLE_sbe0 = 0;
    bool ANGLE_sbe6 = (ANGLE_sbe0 < 5);
    while (ANGLE_sbe6)
    {
      {
        ANGLE_sbdc = metal::length(ANGLE_sbdb);
        float ANGLE_sc0c = metal::atan2(ANGLE_sbdb.y, ANGLE_sbdb.x);
        ANGLE_sbdd = (ANGLE_sc0c * 8.0f);
        ANGLE_sbdf = (1.0f / ANGLE_sbdc);
        float ANGLE_sc0f = (ANGLE_sbdb.z / ANGLE_sbdc);
        float ANGLE_sc10 = metal::acos(ANGLE_sc0f);
        ANGLE_sbde = (ANGLE_sc10 * 8.0f);
        ANGLE_sbdc = metal::powr(ANGLE_sbdc, 8.0f);
        float ANGLE_sc13 = metal::sin(ANGLE_sbde);
        float ANGLE_sc14 = (ANGLE_sbdc * ANGLE_sc13);
        float ANGLE_sc15 = metal::cos(ANGLE_sbdd);
        float ANGLE_sc16 = (ANGLE_sc14 * ANGLE_sc15);
        float ANGLE_sc17 = metal::sin(ANGLE_sbde);
        float ANGLE_sc18 = (ANGLE_sbdc * ANGLE_sc17);
        float ANGLE_sc19 = metal::sin(ANGLE_sbdd);
        float ANGLE_sc1a = (ANGLE_sc18 * ANGLE_sc19);
        float ANGLE_sc1b = metal::cos(ANGLE_sbde);
        float ANGLE_sc1c = (ANGLE_sbdc * ANGLE_sc1b);
        metal::float3 ANGLE_sc1d = ANGLE_sbf7(ANGLE_sc16, ANGLE_sc1a, ANGLE_sc1c);
        ANGLE_sbdb = (ANGLE_sc1d + ANGLE_sbda);
        bool ANGLE_sc1f = (ANGLE_sbdc > 6.0f);
        if (ANGLE_sc1f)
        {
          break;
        } else {}
      }
      ANGLE_postIncrementInt(ANGLE_sbe0);
      ANGLE_sbe6 = (ANGLE_sbe0 < 5);
    }
  }
  float ANGLE_sc21 = (ANGLE_sbdb.x * ANGLE_sbdb.x);
  float ANGLE_sc22 = (4.0f - ANGLE_sc21);
  float ANGLE_sc23 = (ANGLE_sbdb.y * ANGLE_sbdb.y);
  float ANGLE_sc24 = (ANGLE_sc22 - ANGLE_sc23);
  float ANGLE_sc25 = (ANGLE_sbdb.z * ANGLE_sbdb.z);
  float ANGLE_sc26 = (ANGLE_sc24 - ANGLE_sc25);
  return ANGLE_sc26;;
}

void ANGLE__0_main(thread ANGLE_FragmentOut & ANGLE_fragmentOut, thread ANGLE_FragmentIn & ANGLE_fragmentIn, constant ANGLE_UserUniforms & ANGLE_userUniforms, thread ANGLE_NonConstGlobals & ANGLE_nonConstGlobals)
{
  ANGLE_initGlobals(ANGLE_nonConstGlobals);
  ANGLE_fragmentOut.gl_FragColor = metal::float4(0.0f, 0.0f, 0.0f, 0.0f);
  ANGLE_nonConstGlobals._ucolor.x = 0.0f;
  ANGLE_nonConstGlobals._ucolor.y = 0.0f;
  ANGLE_nonConstGlobals._ucolor.z = 0.0f;
  ANGLE_nonConstGlobals._usign = 0;
  float ANGLE_sc27 = (0.00200000009f * ANGLE_userUniforms._ulen);
  metal::float3 ANGLE_sc28 = (ANGLE_fragmentIn._udir * ANGLE_sc27);
  metal::float3 ANGLE_sc29 = (ANGLE_userUniforms._uorigin + ANGLE_sc28);
  ANGLE_nonConstGlobals._uv1 = _ukernal(ANGLE_sc29);
  ANGLE_nonConstGlobals._uv2 = _ukernal(ANGLE_userUniforms._uorigin);
  {
    int ANGLE_sbd4 = 2;
    bool ANGLE_sbe1 = (ANGLE_sbd4 < 1002);
    while (ANGLE_sbe1)
    {
      {
        float ANGLE_sc2d = (0.00200000009f * ANGLE_userUniforms._ulen);
        float ANGLE_sc2e = float(ANGLE_sbd4);
        float ANGLE_sc2f = (ANGLE_sc2d * ANGLE_sc2e);
        metal::float3 ANGLE_sc30 = (ANGLE_fragmentIn._udir * ANGLE_sc2f);
        ANGLE_nonConstGlobals._uver = (ANGLE_userUniforms._uorigin + ANGLE_sc30);
        ANGLE_nonConstGlobals._uv = _ukernal(ANGLE_nonConstGlobals._uver);
        bool ANGLE__1 = (ANGLE_nonConstGlobals._uv > 0.0f);
        if (ANGLE__1)
        {
          ANGLE__1 = (ANGLE_nonConstGlobals._uv1 < 0.0f);
        } else {}
        if (ANGLE__1)
        {
          float ANGLE_sc36 = (0.00200000009f * ANGLE_userUniforms._ulen);
          int ANGLE_sc37 = ANGLE_subInt(ANGLE_sbd4, 1);
          float ANGLE_sc38 = float(ANGLE_sc37);
          ANGLE_nonConstGlobals._ur1 = (ANGLE_sc36 * ANGLE_sc38);
          float ANGLE_sc3a = (0.00200000009f * ANGLE_userUniforms._ulen);
          float ANGLE_sc3b = float(ANGLE_sbd4);
          ANGLE_nonConstGlobals._ur2 = (ANGLE_sc3a * ANGLE_sc3b);
          metal::float3 ANGLE_sc3d = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur1);
          metal::float3 ANGLE_sc3e = (ANGLE_userUniforms._uorigin + ANGLE_sc3d);
          ANGLE_nonConstGlobals._um1 = _ukernal(ANGLE_sc3e);
          metal::float3 ANGLE_sc40 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur2);
          metal::float3 ANGLE_sc41 = (ANGLE_userUniforms._uorigin + ANGLE_sc40);
          ANGLE_nonConstGlobals._um2 = _ukernal(ANGLE_sc41);
          {
            int ANGLE_sbd5 = 0;
            bool ANGLE_sbe2 = (ANGLE_sbd5 < 8);
            while (ANGLE_sbe2)
            {
              {
                float ANGLE_sc44 = (ANGLE_nonConstGlobals._ur1 * 0.5f);
                float ANGLE_sc45 = (ANGLE_nonConstGlobals._ur2 * 0.5f);
                ANGLE_nonConstGlobals._ur3 = (ANGLE_sc44 + ANGLE_sc45);
                metal::float3 ANGLE_sc47 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur3);
                metal::float3 ANGLE_sc48 = (ANGLE_userUniforms._uorigin + ANGLE_sc47);
                ANGLE_nonConstGlobals._um3 = _ukernal(ANGLE_sc48);
                bool ANGLE_sc4a = (ANGLE_nonConstGlobals._um3 > 0.0f);
                if (ANGLE_sc4a)
                {
                  ANGLE_nonConstGlobals._ur2 = ANGLE_nonConstGlobals._ur3;
                  ANGLE_nonConstGlobals._um2 = ANGLE_nonConstGlobals._um3;
                }
                else
                {
                  ANGLE_nonConstGlobals._ur1 = ANGLE_nonConstGlobals._ur3;
                  ANGLE_nonConstGlobals._um1 = ANGLE_nonConstGlobals._um3;
                }
              }
              ANGLE_postIncrementInt(ANGLE_sbd5);
              ANGLE_sbe2 = (ANGLE_sbd5 < 8);
            }
          }
          float ANGLE_sc4c = (2.0f * ANGLE_userUniforms._ulen);
          bool ANGLE_sc4d = (ANGLE_nonConstGlobals._ur3 < ANGLE_sc4c);
          if (ANGLE_sc4d)
          {
            ANGLE_nonConstGlobals._usign = 1;
            break;
          } else {}
        } else {}
        bool ANGLE__5 = (ANGLE_nonConstGlobals._uv < ANGLE_nonConstGlobals._uv1);
        if (ANGLE__5)
        {
          bool ANGLE__4 = (ANGLE_nonConstGlobals._uv1 > ANGLE_nonConstGlobals._uv2);
          if (ANGLE__4)
          {
            bool ANGLE__3 = (ANGLE_nonConstGlobals._uv1 < 0.0f);
            if (ANGLE__3)
            {
              float ANGLE_sc51 = (ANGLE_nonConstGlobals._uv1 * 2.0f);
              bool ANGLE__2 = (ANGLE_sc51 > ANGLE_nonConstGlobals._uv);
              if (!ANGLE__2)
              {
                float ANGLE_sc53 = (ANGLE_nonConstGlobals._uv1 * 2.0f);
                ANGLE__2 = (ANGLE_sc53 > ANGLE_nonConstGlobals._uv2);
              } else {}
              ANGLE__3 = ANGLE__2;
            } else {}
            ANGLE__4 = ANGLE__3;
          } else {}
          ANGLE__5 = ANGLE__4;
        } else {}
        if (ANGLE__5)
        {
          float ANGLE_sc59 = (0.00200000009f * ANGLE_userUniforms._ulen);
          int ANGLE_sc5a = ANGLE_subInt(ANGLE_sbd4, 2);
          float ANGLE_sc5b = float(ANGLE_sc5a);
          ANGLE_nonConstGlobals._ur1 = (ANGLE_sc59 * ANGLE_sc5b);
          float ANGLE_sc5d = (0.00200000009f * ANGLE_userUniforms._ulen);
          float ANGLE_sc5e = float(ANGLE_sbd4);
          float ANGLE_sc5f = (ANGLE_sc5e - 2.0f);
          float ANGLE_sc60 = (ANGLE_sc5f + 0.763932049f);
          ANGLE_nonConstGlobals._ur2 = (ANGLE_sc5d * ANGLE_sc60);
          float ANGLE_sc62 = (0.00200000009f * ANGLE_userUniforms._ulen);
          float ANGLE_sc63 = float(ANGLE_sbd4);
          float ANGLE_sc64 = (ANGLE_sc63 - 2.0f);
          float ANGLE_sc65 = (ANGLE_sc64 + 1.23606801f);
          ANGLE_nonConstGlobals._ur3 = (ANGLE_sc62 * ANGLE_sc65);
          float ANGLE_sc67 = (0.00200000009f * ANGLE_userUniforms._ulen);
          float ANGLE_sc68 = float(ANGLE_sbd4);
          ANGLE_nonConstGlobals._ur4 = (ANGLE_sc67 * ANGLE_sc68);
          metal::float3 ANGLE_sc6a = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur2);
          metal::float3 ANGLE_sc6b = (ANGLE_userUniforms._uorigin + ANGLE_sc6a);
          ANGLE_nonConstGlobals._um2 = _ukernal(ANGLE_sc6b);
          metal::float3 ANGLE_sc6d = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur3);
          metal::float3 ANGLE_sc6e = (ANGLE_userUniforms._uorigin + ANGLE_sc6d);
          ANGLE_nonConstGlobals._um3 = _ukernal(ANGLE_sc6e);
          {
            int ANGLE_sbd6 = 0;
            bool ANGLE_sbe3 = (ANGLE_sbd6 < 8);
            while (ANGLE_sbe3)
            {
              {
                bool ANGLE_sc71 = (ANGLE_nonConstGlobals._um2 > ANGLE_nonConstGlobals._um3);
                if (ANGLE_sc71)
                {
                  ANGLE_nonConstGlobals._ur4 = ANGLE_nonConstGlobals._ur3;
                  ANGLE_nonConstGlobals._ur3 = ANGLE_nonConstGlobals._ur2;
                  float ANGLE_sc72 = (ANGLE_nonConstGlobals._ur4 * 0.381966025f);
                  float ANGLE_sc73 = (ANGLE_nonConstGlobals._ur1 * 0.618034005f);
                  ANGLE_nonConstGlobals._ur2 = (ANGLE_sc72 + ANGLE_sc73);
                  ANGLE_nonConstGlobals._um3 = ANGLE_nonConstGlobals._um2;
                  metal::float3 ANGLE_sc75 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur2);
                  metal::float3 ANGLE_sc76 = (ANGLE_userUniforms._uorigin + ANGLE_sc75);
                  ANGLE_nonConstGlobals._um2 = _ukernal(ANGLE_sc76);
                }
                else
                {
                  ANGLE_nonConstGlobals._ur1 = ANGLE_nonConstGlobals._ur2;
                  ANGLE_nonConstGlobals._ur2 = ANGLE_nonConstGlobals._ur3;
                  float ANGLE_sc78 = (ANGLE_nonConstGlobals._ur4 * 0.618034005f);
                  float ANGLE_sc79 = (ANGLE_nonConstGlobals._ur1 * 0.381966025f);
                  ANGLE_nonConstGlobals._ur3 = (ANGLE_sc78 + ANGLE_sc79);
                  ANGLE_nonConstGlobals._um2 = ANGLE_nonConstGlobals._um3;
                  metal::float3 ANGLE_sc7b = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur3);
                  metal::float3 ANGLE_sc7c = (ANGLE_userUniforms._uorigin + ANGLE_sc7b);
                  ANGLE_nonConstGlobals._um3 = _ukernal(ANGLE_sc7c);
                }
              }
              ANGLE_postIncrementInt(ANGLE_sbd6);
              ANGLE_sbe3 = (ANGLE_sbd6 < 8);
            }
          }
          bool ANGLE_sc7f = (ANGLE_nonConstGlobals._um2 > 0.0f);
          if (ANGLE_sc7f)
          {
            float ANGLE_sc80 = (0.00200000009f * ANGLE_userUniforms._ulen);
            int ANGLE_sc81 = ANGLE_subInt(ANGLE_sbd4, 2);
            float ANGLE_sc82 = float(ANGLE_sc81);
            ANGLE_nonConstGlobals._ur1 = (ANGLE_sc80 * ANGLE_sc82);
            ANGLE_nonConstGlobals._ur2 = ANGLE_nonConstGlobals._ur2;
            metal::float3 ANGLE_sc84 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur1);
            metal::float3 ANGLE_sc85 = (ANGLE_userUniforms._uorigin + ANGLE_sc84);
            ANGLE_nonConstGlobals._um1 = _ukernal(ANGLE_sc85);
            metal::float3 ANGLE_sc87 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur2);
            metal::float3 ANGLE_sc88 = (ANGLE_userUniforms._uorigin + ANGLE_sc87);
            ANGLE_nonConstGlobals._um2 = _ukernal(ANGLE_sc88);
            {
              int ANGLE_sbd7 = 0;
              bool ANGLE_sbe4 = (ANGLE_sbd7 < 8);
              while (ANGLE_sbe4)
              {
                {
                  float ANGLE_sc8b = (ANGLE_nonConstGlobals._ur1 * 0.5f);
                  float ANGLE_sc8c = (ANGLE_nonConstGlobals._ur2 * 0.5f);
                  ANGLE_nonConstGlobals._ur3 = (ANGLE_sc8b + ANGLE_sc8c);
                  metal::float3 ANGLE_sc8e = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur3);
                  metal::float3 ANGLE_sc8f = (ANGLE_userUniforms._uorigin + ANGLE_sc8e);
                  ANGLE_nonConstGlobals._um3 = _ukernal(ANGLE_sc8f);
                  bool ANGLE_sc91 = (ANGLE_nonConstGlobals._um3 > 0.0f);
                  if (ANGLE_sc91)
                  {
                    ANGLE_nonConstGlobals._ur2 = ANGLE_nonConstGlobals._ur3;
                    ANGLE_nonConstGlobals._um2 = ANGLE_nonConstGlobals._um3;
                  }
                  else
                  {
                    ANGLE_nonConstGlobals._ur1 = ANGLE_nonConstGlobals._ur3;
                    ANGLE_nonConstGlobals._um1 = ANGLE_nonConstGlobals._um3;
                  }
                }
                ANGLE_postIncrementInt(ANGLE_sbd7);
                ANGLE_sbe4 = (ANGLE_sbd7 < 8);
              }
            }
            float ANGLE_sc93 = (2.0f * ANGLE_userUniforms._ulen);
            bool ANGLE__6 = (ANGLE_nonConstGlobals._ur3 < ANGLE_sc93);
            if (ANGLE__6)
            {
              float ANGLE_sc95 = (0.00200000009f * ANGLE_userUniforms._ulen);
              ANGLE__6 = (ANGLE_nonConstGlobals._ur3 > ANGLE_sc95);
            } else {}
            if (ANGLE__6)
            {
              ANGLE_nonConstGlobals._usign = 1;
              break;
            } else {}
          }
          else
          {
            bool ANGLE_sc98 = (ANGLE_nonConstGlobals._um3 > 0.0f);
            if (ANGLE_sc98)
            {
              float ANGLE_sc99 = (0.00200000009f * ANGLE_userUniforms._ulen);
              int ANGLE_sc9a = ANGLE_subInt(ANGLE_sbd4, 2);
              float ANGLE_sc9b = float(ANGLE_sc9a);
              ANGLE_nonConstGlobals._ur1 = (ANGLE_sc99 * ANGLE_sc9b);
              ANGLE_nonConstGlobals._ur2 = ANGLE_nonConstGlobals._ur3;
              metal::float3 ANGLE_sc9d = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur1);
              metal::float3 ANGLE_sc9e = (ANGLE_userUniforms._uorigin + ANGLE_sc9d);
              ANGLE_nonConstGlobals._um1 = _ukernal(ANGLE_sc9e);
              metal::float3 ANGLE_sca0 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur2);
              metal::float3 ANGLE_sca1 = (ANGLE_userUniforms._uorigin + ANGLE_sca0);
              ANGLE_nonConstGlobals._um2 = _ukernal(ANGLE_sca1);
              {
                int ANGLE_sbd8 = 0;
                bool ANGLE_sbe5 = (ANGLE_sbd8 < 8);
                while (ANGLE_sbe5)
                {
                  {
                    float ANGLE_sca4 = (ANGLE_nonConstGlobals._ur1 * 0.5f);
                    float ANGLE_sca5 = (ANGLE_nonConstGlobals._ur2 * 0.5f);
                    ANGLE_nonConstGlobals._ur3 = (ANGLE_sca4 + ANGLE_sca5);
                    metal::float3 ANGLE_sca7 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur3);
                    metal::float3 ANGLE_sca8 = (ANGLE_userUniforms._uorigin + ANGLE_sca7);
                    ANGLE_nonConstGlobals._um3 = _ukernal(ANGLE_sca8);
                    bool ANGLE_scaa = (ANGLE_nonConstGlobals._um3 > 0.0f);
                    if (ANGLE_scaa)
                    {
                      ANGLE_nonConstGlobals._ur2 = ANGLE_nonConstGlobals._ur3;
                      ANGLE_nonConstGlobals._um2 = ANGLE_nonConstGlobals._um3;
                    }
                    else
                    {
                      ANGLE_nonConstGlobals._ur1 = ANGLE_nonConstGlobals._ur3;
                      ANGLE_nonConstGlobals._um1 = ANGLE_nonConstGlobals._um3;
                    }
                  }
                  ANGLE_postIncrementInt(ANGLE_sbd8);
                  ANGLE_sbe5 = (ANGLE_sbd8 < 8);
                }
              }
              float ANGLE_scac = (2.0f * ANGLE_userUniforms._ulen);
              bool ANGLE__7 = (ANGLE_nonConstGlobals._ur3 < ANGLE_scac);
              if (ANGLE__7)
              {
                float ANGLE_scae = (0.00200000009f * ANGLE_userUniforms._ulen);
                ANGLE__7 = (ANGLE_nonConstGlobals._ur3 > ANGLE_scae);
              } else {}
              if (ANGLE__7)
              {
                ANGLE_nonConstGlobals._usign = 1;
                break;
              } else {}
            } else {}
          }
        } else {}
        ANGLE_nonConstGlobals._uv2 = ANGLE_nonConstGlobals._uv1;
        ANGLE_nonConstGlobals._uv1 = ANGLE_nonConstGlobals._uv;
      }
      ANGLE_postIncrementInt(ANGLE_sbd4);
      ANGLE_sbe1 = (ANGLE_sbd4 < 1002);
    }
  }
  bool ANGLE_scb2 = (ANGLE_nonConstGlobals._usign == 1);
  if (ANGLE_scb2)
  {
    metal::float3 ANGLE_scb3 = (ANGLE_fragmentIn._udir * ANGLE_nonConstGlobals._ur3);
    ANGLE_nonConstGlobals._uver = (ANGLE_userUniforms._uorigin + ANGLE_scb3);
    float ANGLE_scb5 = (ANGLE_nonConstGlobals._uver.x * ANGLE_nonConstGlobals._uver.x);
    float ANGLE_scb6 = (ANGLE_nonConstGlobals._uver.y * ANGLE_nonConstGlobals._uver.y);
    float ANGLE_scb7 = (ANGLE_scb5 + ANGLE_scb6);
    float ANGLE_scb8 = (ANGLE_nonConstGlobals._uver.z * ANGLE_nonConstGlobals._uver.z);
    ANGLE_nonConstGlobals._ur1 = (ANGLE_scb7 + ANGLE_scb8);
    float ANGLE_scba = (ANGLE_nonConstGlobals._ur3 * 0.000250000012f);
    metal::float3 ANGLE_scbb = (ANGLE_userUniforms._uright * ANGLE_scba);
    metal::float3 ANGLE_scbc = (ANGLE_nonConstGlobals._uver - ANGLE_scbb);
    float ANGLE_scbd = _ukernal(ANGLE_scbc);
    float ANGLE_scbe = (ANGLE_nonConstGlobals._ur3 * 0.000250000012f);
    metal::float3 ANGLE_scbf = (ANGLE_userUniforms._uright * ANGLE_scbe);
    metal::float3 ANGLE_scc0 = (ANGLE_nonConstGlobals._uver + ANGLE_scbf);
    float ANGLE_scc1 = _ukernal(ANGLE_scc0);
    ANGLE_nonConstGlobals._un.x = (ANGLE_scbd - ANGLE_scc1);
    float ANGLE_scc3 = (ANGLE_nonConstGlobals._ur3 * 0.000250000012f);
    metal::float3 ANGLE_scc4 = (ANGLE_userUniforms._uup * ANGLE_scc3);
    metal::float3 ANGLE_scc5 = (ANGLE_nonConstGlobals._uver - ANGLE_scc4);
    float ANGLE_scc6 = _ukernal(ANGLE_scc5);
    float ANGLE_scc7 = (ANGLE_nonConstGlobals._ur3 * 0.000250000012f);
    metal::float3 ANGLE_scc8 = (ANGLE_userUniforms._uup * ANGLE_scc7);
    metal::float3 ANGLE_scc9 = (ANGLE_nonConstGlobals._uver + ANGLE_scc8);
    float ANGLE_scca = _ukernal(ANGLE_scc9);
    ANGLE_nonConstGlobals._un.y = (ANGLE_scc6 - ANGLE_scca);
    float ANGLE_sccc = (ANGLE_nonConstGlobals._ur3 * 0.000250000012f);
    metal::float3 ANGLE_sccd = (ANGLE_userUniforms._uforward * ANGLE_sccc);
    metal::float3 ANGLE_scce = (ANGLE_nonConstGlobals._uver + ANGLE_sccd);
    float ANGLE_sccf = _ukernal(ANGLE_scce);
    float ANGLE_scd0 = (ANGLE_nonConstGlobals._ur3 * 0.000250000012f);
    metal::float3 ANGLE_scd1 = (ANGLE_userUniforms._uforward * ANGLE_scd0);
    metal::float3 ANGLE_scd2 = (ANGLE_nonConstGlobals._uver - ANGLE_scd1);
    float ANGLE_scd3 = _ukernal(ANGLE_scd2);
    ANGLE_nonConstGlobals._un.z = (ANGLE_sccf - ANGLE_scd3);
    float ANGLE_scd5 = (ANGLE_nonConstGlobals._un.x * ANGLE_nonConstGlobals._un.x);
    float ANGLE_scd6 = (ANGLE_nonConstGlobals._un.y * ANGLE_nonConstGlobals._un.y);
    float ANGLE_scd7 = (ANGLE_scd5 + ANGLE_scd6);
    float ANGLE_scd8 = (ANGLE_nonConstGlobals._un.z * ANGLE_nonConstGlobals._un.z);
    ANGLE_nonConstGlobals._ur3 = (ANGLE_scd7 + ANGLE_scd8);
    float ANGLE_scda = metal::sqrt(ANGLE_nonConstGlobals._ur3);
    float ANGLE_scdb = (1.0f / ANGLE_scda);
    ANGLE_nonConstGlobals._un = (ANGLE_nonConstGlobals._un * ANGLE_scdb);
    ANGLE_nonConstGlobals._uver = ANGLE_fragmentIn._ulocaldir;
    float ANGLE_scdd = (ANGLE_nonConstGlobals._uver.x * ANGLE_nonConstGlobals._uver.x);
    float ANGLE_scde = (ANGLE_nonConstGlobals._uver.y * ANGLE_nonConstGlobals._uver.y);
    float ANGLE_scdf = (ANGLE_scdd + ANGLE_scde);
    float ANGLE_sce0 = (ANGLE_nonConstGlobals._uver.z * ANGLE_nonConstGlobals._uver.z);
    ANGLE_nonConstGlobals._ur3 = (ANGLE_scdf + ANGLE_sce0);
    float ANGLE_sce2 = metal::sqrt(ANGLE_nonConstGlobals._ur3);
    float ANGLE_sce3 = (1.0f / ANGLE_sce2);
    ANGLE_nonConstGlobals._uver = (ANGLE_nonConstGlobals._uver * ANGLE_sce3);
    float ANGLE_sce5 = metal::dot(ANGLE_nonConstGlobals._uver, ANGLE_nonConstGlobals._un);
    float ANGLE_sce6 = (-2.0f * ANGLE_sce5);
    metal::float3 ANGLE_sce7 = (ANGLE_nonConstGlobals._un * ANGLE_sce6);
    ANGLE_nonConstGlobals._ureflect = (ANGLE_sce7 + ANGLE_nonConstGlobals._uver);
    float ANGLE_sce9 = (ANGLE_nonConstGlobals._ureflect.x * 0.275999993f);
    float ANGLE_scea = (ANGLE_nonConstGlobals._ureflect.y * 0.920000017f);
    float ANGLE_sceb = (ANGLE_sce9 + ANGLE_scea);
    float ANGLE_scec = (ANGLE_nonConstGlobals._ureflect.z * 0.275999993f);
    ANGLE_nonConstGlobals._ur3 = (ANGLE_sceb + ANGLE_scec);
    float ANGLE_scee = (ANGLE_nonConstGlobals._un.x * 0.275999993f);
    float ANGLE_scef = (ANGLE_nonConstGlobals._un.y * 0.920000017f);
    float ANGLE_scf0 = (ANGLE_scee + ANGLE_scef);
    float ANGLE_scf1 = (ANGLE_nonConstGlobals._un.z * 0.275999993f);
    ANGLE_nonConstGlobals._ur4 = (ANGLE_scf0 + ANGLE_scf1);
    ANGLE_nonConstGlobals._ur3 = metal::max(0.0f, ANGLE_nonConstGlobals._ur3);
    float ANGLE_scf4 = (ANGLE_nonConstGlobals._ur3 * ANGLE_nonConstGlobals._ur3);
    float ANGLE_scf5 = (ANGLE_scf4 * ANGLE_nonConstGlobals._ur3);
    ANGLE_nonConstGlobals._ur3 = (ANGLE_scf5 * ANGLE_nonConstGlobals._ur3);
    float ANGLE_scf7 = (ANGLE_nonConstGlobals._ur3 * 0.449999988f);
    float ANGLE_scf8 = (ANGLE_nonConstGlobals._ur4 * 0.25f);
    float ANGLE_scf9 = (ANGLE_scf7 + ANGLE_scf8);
    ANGLE_nonConstGlobals._ur3 = (ANGLE_scf9 + 0.300000012f);
    float ANGLE_scfb = (ANGLE_nonConstGlobals._ur1 * 10.0f);
    float ANGLE_scfc = metal::sin(ANGLE_scfb);
    float ANGLE_scfd = (ANGLE_scfc * 0.5f);
    ANGLE_nonConstGlobals._un.x = (ANGLE_scfd + 0.5f);
    float ANGLE_scff = (ANGLE_nonConstGlobals._ur1 * 10.0f);
    float ANGLE_sd00 = (ANGLE_scff + 2.04999995f);
    float ANGLE_sd01 = metal::sin(ANGLE_sd00);
    float ANGLE_sd02 = (ANGLE_sd01 * 0.5f);
    ANGLE_nonConstGlobals._un.y = (ANGLE_sd02 + 0.5f);
    float ANGLE_sd04 = (ANGLE_nonConstGlobals._ur1 * 10.0f);
    float ANGLE_sd05 = (ANGLE_sd04 - 2.04999995f);
    float ANGLE_sd06 = metal::sin(ANGLE_sd05);
    float ANGLE_sd07 = (ANGLE_sd06 * 0.5f);
    ANGLE_nonConstGlobals._un.z = (ANGLE_sd07 + 0.5f);
    ANGLE_nonConstGlobals._ucolor = (ANGLE_nonConstGlobals._un * ANGLE_nonConstGlobals._ur3);
  } else {}
  ANGLE_fragmentOut.gl_FragColor = ANGLE_sbfb(ANGLE_nonConstGlobals._ucolor.x, ANGLE_nonConstGlobals._ucolor.y, ANGLE_nonConstGlobals._ucolor.z, 1.0f);
}

fragment ANGLE_FragmentOut main0(ANGLE_FragmentIn ANGLE_fragmentIn [[stage_in]], constant ANGLE_UserUniforms & ANGLE_userUniforms [[buffer(19)]], constant ANGLEUniformBlock & ANGLE_angleUniforms [[buffer(17)]], metal::float4 gl_FragCoord [[position]])
{
  ANGLE_InvocationFragmentGlobals ANGLE_invocationFragmentGlobals;
  ANGLE_invocationFragmentGlobals.gl_FragCoord = gl_FragCoord;
  {
    ANGLE_FragmentOut ANGLE_fragmentOut;
    {
      ANGLE_NonConstGlobals ANGLE_nonConstGlobals;
      {
        ANGLE_nonConstGlobals.ANGLE_flippedFragCoord = ANGLE_invocationFragmentGlobals.gl_FragCoord;
        uint32_t ANGLE_sd0b = (ANGLE_angleUniforms.ANGLE_renderArea & 65535u);
        float ANGLE_sd0c = float(ANGLE_sd0b);
        uint32_t ANGLE_sd0d = ANGLE_rshift(ANGLE_angleUniforms.ANGLE_renderArea, 16u);
        float ANGLE_sd0e = float(ANGLE_sd0d);
        metal::float2 ANGLE_sd0f = ANGLE_sc00(ANGLE_sd0c, ANGLE_sd0e);
        metal::float2 ANGLE_sd10 = (ANGLE_sd0f * 0.5f);
        metal::float2 ANGLE_sd11 = (ANGLE_invocationFragmentGlobals.gl_FragCoord.xy - ANGLE_sd10);
        metal::float4 ANGLE_sd12 = metal::unpack_snorm4x8_to_float(ANGLE_angleUniforms.ANGLE_flipXY);
        metal::float2 ANGLE_sd13 = (ANGLE_sd11 * ANGLE_sd12.xy);
        uint32_t ANGLE_sd14 = (ANGLE_angleUniforms.ANGLE_renderArea & 65535u);
        float ANGLE_sd15 = float(ANGLE_sd14);
        uint32_t ANGLE_sd16 = ANGLE_rshift(ANGLE_angleUniforms.ANGLE_renderArea, 16u);
        float ANGLE_sd17 = float(ANGLE_sd16);
        metal::float2 ANGLE_sd18 = ANGLE_sc03(ANGLE_sd15, ANGLE_sd17);
        metal::float2 ANGLE_sd19 = (ANGLE_sd18 * 0.5f);
        ANGLE_nonConstGlobals.ANGLE_flippedFragCoord.xy = (ANGLE_sd13 + ANGLE_sd19);
        ANGLE__0_main(ANGLE_fragmentOut, ANGLE_fragmentIn, ANGLE_userUniforms, ANGLE_nonConstGlobals);
        if (ANGLEMultisampledRendering)
        {
          ANGLE_fragmentOut.ANGLE_metal_SampleMask = ANGLE_angleUniforms.ANGLE_coverageMask;
          if (ANGLEEmulateAlphaToCoverage)
          {
            uint32_t ANGLE_sd1b = ANGLE_rshift(ANGLE_angleUniforms.ANGLE_misc, 21u);
            uint32_t ANGLE_sd1c = (ANGLE_sd1b & 1u);
            bool ANGLE_sd1d = bool(ANGLE_sd1c);
            if (ANGLE_sd1d)
            {
              int ANGLE_sbf0 = ANGLE_invocationFragmentGlobals.gl_FragCoord.x;
              int ANGLE_sbf1 = ANGLE_invocationFragmentGlobals.gl_FragCoord.y;
              ANGLE_sbf0 = ANGLE_ilshift(ANGLE_sbf0, 1);
              ANGLE_sbf1 &= 1;
              ANGLE_sbf0 = ANGLE_subInt(ANGLE_sbf0, ANGLE_sbf1);
              ANGLE_sbf0 &= 3;
              float ANGLE_sbf3 = metal::saturate(ANGLE_ALPHA0);
              ANGLE_sbf3 *= 510.0f;
              int ANGLE_sbf4 = ANGLE_ftoi<int>(ANGLE_sbf3);
              uint32_t ANGLE_sd20 = metal::get_num_samples();
              switch (ANGLE_sd20)
              {
                case 2:
                  ANGLE_sbf0 = ANGLE_ilshift(ANGLE_sbf0, 6);
                  ANGLE_sbf4 = ANGLE_addInt(ANGLE_sbf4, 225);
                  ANGLE_sbf4 = ANGLE_subInt(ANGLE_sbf4, ANGLE_sbf0);
                  ANGLE_sbf4 = ANGLE_rshift(ANGLE_sbf4, 8);
                  ANGLE_sbf4 = ANGLE_imul(ANGLE_sbf4, 3);
                  ANGLE_sbf4 = ANGLE_rshift(ANGLE_sbf4, 1);
                  break;
                case 4:
                  ANGLE_sbf0 = ANGLE_ilshift(ANGLE_sbf0, 5);
                  ANGLE_sbf4 = ANGLE_addInt(ANGLE_sbf4, 113);
                  ANGLE_sbf4 = ANGLE_subInt(ANGLE_sbf4, ANGLE_sbf0);
                  ANGLE_sbf4 = ANGLE_rshift(ANGLE_sbf4, 7);
                  ANGLE_sbf4 = ANGLE_ilshift(ANGLE_sbf4, 2);
                  ANGLE_sbf4 = ANGLE_rshift(1030416, ANGLE_sbf4);
                  break;
                case 8:
                  ANGLE_sbf0 = ANGLE_ilshift(ANGLE_sbf0, 4);
                  ANGLE_sbf4 = ANGLE_addInt(ANGLE_sbf4, 57);
                  ANGLE_sbf4 = ANGLE_subInt(ANGLE_sbf4, ANGLE_sbf0);
                  ANGLE_sbf4 = ANGLE_rshift(ANGLE_sbf4, 6);
                  ANGLE_sbf4 = ANGLE_ulshift(4294967295u, ANGLE_sbf4);
                  ANGLE_sbf4 = (~ANGLE_sbf4);
                  break;
              }
              ANGLE_fragmentOut.ANGLE_metal_SampleMask &= ANGLE_sbf4;
            } else {}
          } else {}
        } else {}
      }
    }
    return ANGLE_fragmentOut;;
  }
}

void ANGLE_initGlobals(thread ANGLE_NonConstGlobals & ANGLE_nonConstGlobals)
{
  ANGLE_nonConstGlobals._uver = metal::float3(0.0f, 0.0f, 0.0f);
  ANGLE_nonConstGlobals._usign = 0;
  ANGLE_nonConstGlobals._uv = 0.0f;
  ANGLE_nonConstGlobals._uv1 = 0.0f;
  ANGLE_nonConstGlobals._uv2 = 0.0f;
  ANGLE_nonConstGlobals._ur1 = 0.0f;
  ANGLE_nonConstGlobals._ur2 = 0.0f;
  ANGLE_nonConstGlobals._ur3 = 0.0f;
  ANGLE_nonConstGlobals._ur4 = 0.0f;
  ANGLE_nonConstGlobals._um1 = 0.0f;
  ANGLE_nonConstGlobals._um2 = 0.0f;
  ANGLE_nonConstGlobals._um3 = 0.0f;
  ANGLE_nonConstGlobals._un = metal::float3(0.0f, 0.0f, 0.0f);
  ANGLE_nonConstGlobals._ureflect = metal::float3(0.0f, 0.0f, 0.0f);
  ANGLE_nonConstGlobals._ucolor = metal::float3(0.0f, 0.0f, 0.0f);
}

