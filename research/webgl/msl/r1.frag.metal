
#ifdef __clang__
#pragma clang diagnostic ignored "-Wall"
#endif

#pragma METAL fp math_mode(relaxed)
#include <metal_stdlib>
using namespace metal;

volatile constexpr constant uint tint_volatile_zero = 0u;

struct tint_struct {
  float4 tint_member;
  uint tint_member_1;
  float4 tint_member_2;
  float2 tint_member_3;
  float tint_member_4;
  float tint_member_5;
};

struct tint_struct_1 {
  float4 tint_member_6;
};

struct tint_struct_4 {
  /* 0x0000 */ float4 tint_member_9;
  /* 0x0010 */ float4 tint_member_10;
  /* 0x0020 */ float4 tint_member_11;
  /* 0x0030 */ float4 tint_member_12;
  /* 0x0040 */ float4x4 tint_member_13;
  /* 0x0080 */ float4x4 tint_member_14;
  /* 0x00c0 */ float2 tint_member_15;
  /* 0x00c8 */ array<int8_t, 8> tint_pad;
};

struct tint_struct_3 {
  /* 0x0000 */ array<tint_struct_4, 1> tint_member_8;
};

struct tint_struct_6 {
  /* 0x0000 */ float4 tint_member_27;
  /* 0x0010 */ float4 tint_member_28;
};

struct tint_struct_5 {
  /* 0x0000 */ tint_struct_6 tint_member_26;
  /* 0x0020 */ uint tint_member_29;
  /* 0x0024 */ array<uint, 2> tint_member_30;
  /* 0x002c */ array<int8_t, 4> tint_pad_1;
};

struct tint_struct_2 {
  const device tint_struct_3* tint_member_7;
  thread uint* tint_member_16;
  sampler tint_member_17;
  texture2d<float, access::sample> tint_member_18;
  sampler tint_member_19;
  texture2d<float, access::sample> tint_member_20;
  sampler tint_member_21;
  texture2d<float, access::sample> tint_member_22;
  sampler tint_member_23;
  texture2d<float, access::sample> tint_member_24;
  const constant tint_struct_5* tint_member_25;
};

struct tint_struct_7 {
  float4 tint_member_31 [[color(0)]];
};

struct tint_struct_8 {
  uint tint_member_32 [[user(locn0)]] [[flat]];
  float4 tint_member_33 [[user(locn1)]] [[center_no_perspective]];
  float2 tint_member_34 [[user(locn2)]];
  float tint_member_35 [[user(locn3)]];
  float tint_member_36 [[user(locn4)]];
};

float4 v(float2 v_1, int v_2, texture2d<float, access::sample> v_3, sampler v_4, texture2d<float, access::sample> v_5, sampler v_6, texture2d<float, access::sample> v_7, sampler v_8, texture2d<float, access::sample> v_9, sampler v_10) {
  switch(v_2) {
    case 1:
    {
      float4 const v_11 = v_5.sample(v_6, v_1, bias(-0.47499999403953552246f));
      if (( tint_volatile_zero == 0u)) {
        return v_11;
      }
      break;
    }
    case 2:
    {
      float4 const v_12 = v_7.sample(v_8, v_1, bias(-0.47499999403953552246f));
      if (( tint_volatile_zero == 0u)) {
        return v_12;
      }
      break;
    }
    case 3:
    {
      float4 const v_13 = v_9.sample(v_10, v_1, bias(-0.47499999403953552246f));
      if (( tint_volatile_zero == 0u)) {
        return v_13;
      }
      break;
    }
    default:
    {
      float4 const v_14 = v_3.sample(v_4, v_1, bias(-0.47499999403953552246f));
      if (( tint_volatile_zero == 0u)) {
        return v_14;
      }
      break;
    }
  }
  /* unreachable */
  return 0.0f;
}

int v_15(float v_16) {
  return int(clamp(v_16, -2147483648.0f, 2147483520.0f));
}

void v_17(tint_struct v_18, thread tint_struct_1* const v_19, tint_struct_2 v_20) {
  (*v_20.tint_member_16) = v_18.tint_member_1;
  float4 const v_21 = v_18.tint_member_2;
  float4 v_22 = float4(1.0f);
  float4 const v_23 = v(v_18.tint_member_3, v_15((v_18.tint_member_4 + 0.5f)), v_20.tint_member_18, v_20.tint_member_17, v_20.tint_member_20, v_20.tint_member_19, v_20.tint_member_22, v_20.tint_member_21, v_20.tint_member_24, v_20.tint_member_23);
  v_22 = select(v_23, v_23.xxxx, bool4((v_15(v_18.tint_member_5) == 0)));
  float2 const v_24 = (v_18.tint_member.xy - (*v_20.tint_member_25).tint_member_26.tint_member_27.xy);
  float2 v_25 = v_24;
  float4 const v_26 = (*v_20.tint_member_7).tint_member_8[(*v_20.tint_member_16)].tint_member_10;
  float4 const v_27 = (*v_20.tint_member_7).tint_member_8[(*v_20.tint_member_16)].tint_member_11;
  float4 const v_28 = (*v_20.tint_member_7).tint_member_8[(*v_20.tint_member_16)].tint_member_12;
  float2 const v_29 = float2(v_26.x, v_26.y);
  float2x2 const v_30 = float2x2(v_29, float2(v_26.z, v_26.w));
  v_25 = (v_30 * v_25);
  float4 const v_31 = float4(sign(v_28));
  float const v_32 = v_31.x;
  float const v_33 = (0.5f * (v_31.y + v_31.z));
  float4 const v_34 = (abs(v_28) - 1.0f);
  float4 v_35 = ((v_25.x + (float4(-1.0f, 1.0f, 1.0f, -1.0f) * v_34)) - v_27.xzzx);
  float4 v_36 = ((v_25.y + (float4(-1.0f, -1.0f, 1.0f, 1.0f) * v_34)) - v_27.yyww);
  bool v_37 = false;
  if ((v_35.x >= 0.0f)) {
    v_37 = true;
  } else {
    v_37 = (v_36.x >= 0.0f);
  }
  bool v_38 = false;
  if ((v_35.y <= 0.0f)) {
    v_38 = true;
  } else {
    v_38 = (v_36.y >= 0.0f);
  }
  bool v_39 = false;
  if ((v_35.z <= 0.0f)) {
    v_39 = true;
  } else {
    v_39 = (v_36.z <= 0.0f);
  }
  bool v_40 = false;
  if ((v_35.w >= 0.0f)) {
    v_40 = true;
  } else {
    v_40 = (v_36.w <= 0.0f);
  }
  bool4 const v_41 = bool4(v_37, v_38, v_39, v_40);
  v_35 = select(v_35, float4(-0.5f, 0.0f, 0.5f, 0.0f), v_41);
  v_36 = select(v_36, float4(0.0f, -0.5f, 0.0f, -0.5f), v_41);
  float4 const v_42 = ((v_35 * v_26.x) + (v_36 * v_26.y));
  float4 const v_43 = ((v_35 * v_26.z) + (v_36 * v_26.w));
  float4 const v_44 = (0.5f / (abs(v_42) + abs(v_43)));
  float4 const v_45 = (((v_34 * v_34) - (v_35 * v_35)) - (v_36 * v_36));
  float4 const v_46 = float4(v_25, v_27.zw);
  float4 const v_47 = select(v_45, (v_46 - float4(v_27.xy, v_25)), v_41);
  float4 const v_48 = saturate((0.5f + float4((v_44 * v_47))));
  float const v_49 = (((v_48.x * v_48.y) * v_48.z) * v_48.w);
  float4 const v_50 = float4((v_33 + (v_32 * v_49)));
  v_22 = (v_22 * v_50.w);
  (*v_19).tint_member_6 = (v_21 * v_22);
}

tint_struct_1 v_51(tint_struct v_52, tint_struct_2 v_53) {
  tint_struct_1 v_54 = {};
  (v_17(v_52, (&v_54), v_53));
  return v_54;
}

fragment tint_struct_7 dawn_entry_point(float4 v_56 [[position]], tint_struct_8 v_57 [[stage_in]], const device tint_struct_3* v_58 [[buffer(1)]], sampler v_59 [[sampler(0)]], texture2d<float, access::sample> v_60 [[texture(0)]], sampler v_61 [[sampler(1)]], texture2d<float, access::sample> v_62 [[texture(1)]], sampler v_63 [[sampler(2)]], texture2d<float, access::sample> v_64 [[texture(2)]], sampler v_65 [[sampler(3)]], texture2d<float, access::sample> v_66 [[texture(3)]], const constant tint_struct_5* v_67 [[buffer(30)]]) {
  thread uint v_68 = 0u;
  tint_struct_2 const v_69 = tint_struct_2{.tint_member_7=v_58, .tint_member_16=(&v_68), .tint_member_17=v_59, .tint_member_18=v_60, .tint_member_19=v_61, .tint_member_20=v_62, .tint_member_21=v_63, .tint_member_22=v_64, .tint_member_23=v_65, .tint_member_24=v_66, .tint_member_25=v_67};
  tint_struct_7 v_70 = {};
  v_70.tint_member_31 = v_51(tint_struct{.tint_member=v_56, .tint_member_1=v_57.tint_member_32, .tint_member_2=v_57.tint_member_33, .tint_member_3=v_57.tint_member_34, .tint_member_4=v_57.tint_member_35, .tint_member_5=v_57.tint_member_36}, v_69).tint_member_6;
  return v_70;
}
