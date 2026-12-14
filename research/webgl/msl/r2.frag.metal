
#ifdef __clang__
#pragma clang diagnostic ignored "-Wall"
#endif

#pragma METAL fp math_mode(relaxed)
#include <metal_stdlib>
using namespace metal;

struct tint_struct {
  float4 tint_member;
  uint tint_member_1;
  float4 tint_member_2;
};

struct tint_struct_1 {
  float4 tint_member_3;
  float4 tint_member_4;
};

struct tint_struct_4 {
  /* 0x0000 */ float4 tint_member_7;
  /* 0x0010 */ float4 tint_member_8;
  /* 0x0020 */ float4 tint_member_9;
  /* 0x0030 */ float4 tint_member_10;
};

struct tint_struct_3 {
  /* 0x0000 */ array<tint_struct_4, 1> tint_member_6;
};

struct tint_struct_6 {
  /* 0x0000 */ float4 tint_member_14;
  /* 0x0010 */ float4 tint_member_15;
};

struct tint_struct_5 {
  /* 0x0000 */ tint_struct_6 tint_member_13;
  /* 0x0020 */ uint tint_member_16;
  /* 0x0024 */ array<uint, 2> tint_member_17;
  /* 0x002c */ array<int8_t, 4> tint_pad;
};

struct tint_struct_2 {
  const device tint_struct_3* tint_member_5;
  thread uint* tint_member_11;
  const constant tint_struct_5* tint_member_12;
};

struct tint_struct_7 {
  float4 tint_member_18 [[color(0)]] [[index(0)]];
  float4 tint_member_19 [[color(0)]] [[index(1)]];
};

struct tint_struct_8 {
  uint tint_member_20 [[user(locn0)]] [[flat]];
  float4 tint_member_21 [[user(locn1)]] [[center_no_perspective]];
};

void v(tint_struct v_1, thread tint_struct_1* const v_2, tint_struct_2 v_3) {
  (*v_3.tint_member_11) = v_1.tint_member_1;
  float4 const v_4 = v_1.tint_member_2;
  float4 v_5 = float4(1.0f);
  float2 const v_6 = (v_1.tint_member.xy - (*v_3.tint_member_12).tint_member_13.tint_member_14.xy);
  float2 v_7 = v_6;
  float4 const v_8 = (*v_3.tint_member_5).tint_member_6[(*v_3.tint_member_11)].tint_member_8;
  float4 const v_9 = (*v_3.tint_member_5).tint_member_6[(*v_3.tint_member_11)].tint_member_9;
  float4 const v_10 = (*v_3.tint_member_5).tint_member_6[(*v_3.tint_member_11)].tint_member_10;
  float2 const v_11 = float2(v_8.x, v_8.y);
  float2x2 const v_12 = float2x2(v_11, float2(v_8.z, v_8.w));
  v_7 = (v_12 * v_7);
  float4 const v_13 = float4(sign(v_10));
  float const v_14 = v_13.x;
  float const v_15 = (0.5f * (v_13.y + v_13.z));
  float4 const v_16 = (abs(v_10) - 1.0f);
  float4 v_17 = ((v_7.x + (float4(-1.0f, 1.0f, 1.0f, -1.0f) * v_16)) - v_9.xzzx);
  float4 v_18 = ((v_7.y + (float4(-1.0f, -1.0f, 1.0f, 1.0f) * v_16)) - v_9.yyww);
  bool v_19 = false;
  if ((v_17.x >= 0.0f)) {
    v_19 = true;
  } else {
    v_19 = (v_18.x >= 0.0f);
  }
  bool v_20 = false;
  if ((v_17.y <= 0.0f)) {
    v_20 = true;
  } else {
    v_20 = (v_18.y >= 0.0f);
  }
  bool v_21 = false;
  if ((v_17.z <= 0.0f)) {
    v_21 = true;
  } else {
    v_21 = (v_18.z <= 0.0f);
  }
  bool v_22 = false;
  if ((v_17.w >= 0.0f)) {
    v_22 = true;
  } else {
    v_22 = (v_18.w <= 0.0f);
  }
  bool4 const v_23 = bool4(v_19, v_20, v_21, v_22);
  v_17 = select(v_17, float4(-0.5f, 0.0f, 0.5f, 0.0f), v_23);
  v_18 = select(v_18, float4(0.0f, -0.5f, 0.0f, -0.5f), v_23);
  float4 const v_24 = ((v_17 * v_8.x) + (v_18 * v_8.y));
  float4 const v_25 = ((v_17 * v_8.z) + (v_18 * v_8.w));
  float4 const v_26 = (0.5f / (abs(v_24) + abs(v_25)));
  float4 const v_27 = (((v_16 * v_16) - (v_17 * v_17)) - (v_18 * v_18));
  float4 const v_28 = float4(v_7, v_9.zw);
  float4 const v_29 = select(v_27, (v_28 - float4(v_9.xy, v_7)), v_23);
  float4 const v_30 = saturate((0.5f + float4((v_26 * v_29))));
  float const v_31 = (((v_30.x * v_30.y) * v_30.z) * v_30.w);
  float4 const v_32 = float4((v_15 + (v_14 * v_31)));
  v_5 = (v_5 * v_32.w);
  (*v_2).tint_member_3 = (v_4 * v_5);
  (*v_2).tint_member_4 = v_5;
}

tint_struct_1 v_33(tint_struct v_34, tint_struct_2 v_35) {
  tint_struct_1 v_36 = {};
  (v(v_34, (&v_36), v_35));
  return v_36;
}

fragment tint_struct_7 dawn_entry_point(float4 v_38 [[position]], tint_struct_8 v_39 [[stage_in]], const device tint_struct_3* v_40 [[buffer(1)]], const constant tint_struct_5* v_41 [[buffer(30)]]) {
  thread uint v_42 = 0u;
  tint_struct_2 const v_43 = tint_struct_2{.tint_member_5=v_40, .tint_member_11=(&v_42), .tint_member_12=v_41};
  tint_struct_1 const v_44 = v_33(tint_struct{.tint_member=v_38, .tint_member_1=v_39.tint_member_20, .tint_member_2=v_39.tint_member_21}, v_43);
  tint_struct_7 v_45 = {};
  v_45.tint_member_18 = v_44.tint_member_3;
  v_45.tint_member_19 = v_44.tint_member_4;
  return v_45;
}
