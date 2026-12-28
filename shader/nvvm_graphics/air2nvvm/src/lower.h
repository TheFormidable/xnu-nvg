// AIR call lowering: one member per family of air.* calls (lower_*.cpp).
#pragma once
#include "common.h"

namespace a2n {


// ---- AIR call lowering ----
struct Lower {
  Ctx &X; IRBuilder<> &B;
  explicit Lower(Ctx &x) : X(x), B(x.B) {}

  std::map<Value *, TexInfo> dyn;      // handles loaded from an argument buffer
  std::vector<LoadInst *> dynLoads;    // erased once the calls that used them are lowered
  std::map<Value *, TexInfo> selInfo;  // samplers picked by a select
  static bool sameAddress(Value *a, Value *b);
  static Value *cloneAddress(Value *a, IRBuilder<> &b);
  LoadInst *mergedLoad(PHINode *phi);
  TexInfo &texOf(Value *v, const char *what, StringRef fn = "", bool sampler = false);
  Value *handle(TexInfo &t);
  Value *texHandle(TexInfo &t, TexInfo *s);
  Type *texelTy(TexInfo &t);
  Value *texResult(CallInst *ci, Value *v4);
  Value *toF32(Value *v);
  Value *toI32(Value *v);
  Value *comp(Value *v, unsigned i);
  Value *fcomp(Value *v, unsigned i);
  Value *icomp(Value *v, unsigned i);
  Value *texture(CallInst *ci, StringRef name);
  Value *shfl(const char *kind, Value *v, Value *lane, unsigned c);
  Value *agxMatmad(CallInst *ci, StringRef n);
  Value *tensor(CallInst *ci, StringRef n);   // air.*_tensor (lower_tensor.cpp)
  Value *ballot(Value *p);
  Value *vote(unsigned mode, Value *p);
  Value *combine(StringRef op, Value *a, Value *b, bool sgn);
  Value *reduce(StringRef op, Value *x, bool sgn, unsigned width, int scan /*0 none, 1 inclusive, 2 exclusive*/);
  Value *simd(CallInst *ci, StringRef name);

  // Metal ray tracing without intersection functions, as NVIDIA's own ray query (shader/nvvm_graphics/RQ-ABI.md,
  // measured from glvkspirv on GLSL rayQuery*). Apple's operands (metal 32023.883, fixtures/rt-src/rt_intersect.metal,
  // one option per kernel, compiled on the Mac 12-dic): after the ray and the structure ([mask] with instancing), the
  // options are nine i32 and the trailing i1s:
  //   c0 winding (1 counterclockwise)    c1 triangle cull (1 front, 2 back)   c2 geometry cull (1 triangle, 2 box)
  //   c3 opacity cull (1 opaque, 2 non-opaque)   c4 forced opacity (1 opaque, 2 non-opaque)
  //   c5 the geometry types assumed (1 triangle, 2 box, 3 both: a hint)   c6 c7 -1   c8 0   last i1 accept_any
  // As Vulkan ray flags (SPIR-V RayFlags). Winding: NVGMetal builds every instance with the facing flip set, so that
  // Metal's default clockwise winding is the front (metal/core/README-rt.md); counterclockwise swaps the culling and
  // inverts front_facing.
  struct RqOpts { Value *flags, *ccw; };
  std::map<Value *, Value *> rqCcw;   // query -> its winding, for front_facing reads
  RqOpts rqOpts(CallInst *ci, unsigned c0, unsigned anyIdx, bool inst);
  Value *rqQuery();
  void rqTags(StringRef tags, const std::string &what, bool &inst, bool &tri, bool &cd, bool *ws = nullptr, bool *pm = nullptr,
              bool *im = nullptr);
  void rqTrace(Value *q, CallInst *ci, unsigned base, bool inst, Value *flags);
  Value *rqRead(Value *q, const std::string &fn, Type *t);
  // M36 curves: a box candidate of a curve geometry is intersected by the linked __nvg_curve (mathlib/curve_rt.c, which
  // finds the segment through the structure's header) and committed like a box; the query never shows it to the shader.
  // st: allocas of the committed curve {u, instance, geometry, primitive} and of the query's {structure, flags}
  struct CurveState { Value *u, *inst, *geom, *prim, *as, *flags, *t; };
  CurveState curveState(Function *F);
  void curveReset(const CurveState &s, Value *structure, Value *flags);
  void curveCandidate(Value *q, const CurveState &s, BasicBlock *head, BasicBlock *other, Value *time);
  Value *curveStatus(Value *q, const CurveState &s);
  // moving triangles (intersector<> with primitive_motion, mathlib/motion_rt.c), as the curves: a box candidate, committed
  // like a box and reported as a triangle with the barycentrics and facing kept here
  struct MotionState { Value *t, *u, *v, *front, *inst, *geom, *prim, *as, *flags, *time, *hit; };
  struct MotionCandidate { Value *t, *u, *v, *front; };
  // the motion instance being traced (motion_rt.c's struct nvg_mi), while its query is lowered; null otherwise
  Value *movingInstance = nullptr;
  Value *mi(unsigned offset, Type *t);
  MotionState motionState(Function *F);
  BasicBlock *motionCandidate(Value *q, const MotionState &s, BasicBlock *head, BasicBlock *other, BasicBlock *ask,
                             MotionCandidate &c);
  Value *motionHit(Value *q, const MotionState &s);   // i1: the committed hit is a moving triangle
  std::map<Value *, Value *> rqStructure;   // the structure a query was reset with (i64), for get_*_primitive_data
  Value *primData(Value *structure, Value *hit, Value *q, const std::string &which, Type *ty);
  std::map<Value *, CurveState> rqCurve;
  void intersectTable(CallInst *ci, StringRef name, Value *q, const RqOpts &o, unsigned ift, Value *ct,
                      BasicBlock *head, BasicBlock *conf, const MotionCandidate *moving);
  Value *intersect(CallInst *ci, StringRef name);
  Value *query(CallInst *ci, StringRef name, bool &erased);
  Value *atomic(CallInst *ci, StringRef name);
  Value *convert(CallInst *ci, StringRef name);
  Value *math(CallInst *ci, StringRef base, bool fast);
  Value *integer(CallInst *ci, StringRef base, bool sgn);
  Value *icbEncode(CallInst *ci, StringRef n);
  Value *pack(CallInst *ci, StringRef name);
  void mesh(CallInst *ci, StringRef n);
  void call(CallInst *ci);
};

}  // namespace a2n
