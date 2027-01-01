#include "lower.h"

namespace a2n {
Value *Lower::atomic(CallInst *ci, StringRef name) {
  // air.atomic.{global,local}.<op>[.s|.u|.f].<ty>(ptr, [args,] order, scope, volatile)
  SmallVector<StringRef, 6> p; name.split(p, '.');
  if (p.size() < 5 || ci->arg_size() < 3) fail("intrinsic", name);   // a refusal, never an out-of-range read
  StringRef op = p[3];
  bool sgn = p.size() > 5 && p[4] == "s";
  Value *ptr = ci->getArgOperand(0);
  // Metal's memory scope (second-to-last argument): device (2, what MetalTest's kernels use) is NVVM's "device"
  // (RED/ATOM .STRONG.GPU, as the driver's own lowering; checked with nvdisasm). Any other value keeps LLVM's
  // default system scope, which is stronger and still correct.
  SyncScope::ID ss = SyncScope::System;
  if (auto *sc = dyn_cast<ConstantInt>(ci->getArgOperand(ci->arg_size() - 2)); sc && sc->getZExtValue() == 2)
    ss = X.C.getOrInsertSyncScopeID("device");
  if (op == "load") {
    auto *li = B.CreateLoad(ci->getType(), ptr); li->setAtomic(AtomicOrdering::Monotonic, ss); li->setAlignment(Align(ci->getType()->getPrimitiveSizeInBits() / 8));
    return li;
  }
  if (op == "store") {
    Value *v = ci->getArgOperand(1);
    auto *si = B.CreateStore(v, ptr); si->setAtomic(AtomicOrdering::Monotonic, ss); si->setAlignment(Align(v->getType()->getPrimitiveSizeInBits() / 8));
    return nullptr;
  }
  if (op == "cmpxchg") {
    // (ptr, ptr expected, desired, success order, failure order, scope, volatile) -> i1, *expected updated
    Value *expP = ci->getArgOperand(1), *des = ci->getArgOperand(2);
    Value *exp = B.CreateLoad(des->getType(), expP);
    auto *cx = B.CreateAtomicCmpXchg(ptr, exp, des, MaybeAlign(), AtomicOrdering::Monotonic, AtomicOrdering::Monotonic, ss);
    cx->setWeak(name.contains(".weak"));
    B.CreateStore(B.CreateExtractValue(cx, 0), expP);
    // Metal 3.2's AIR returns the value it read (i32, as the reference driver lowers it); older AIR the success (i1)
    return ci->getType() == des->getType() ? B.CreateExtractValue(cx, 0) : B.CreateExtractValue(cx, 1);
  }
  bool fp = ci->getArgOperand(1)->getType()->isFloatingPointTy();
  AtomicRMWInst::BinOp bo;
  if (op == "add") bo = fp ? AtomicRMWInst::FAdd : AtomicRMWInst::Add;
  else if (op == "sub") bo = fp ? AtomicRMWInst::FSub : AtomicRMWInst::Sub;
  else if (op == "and") bo = AtomicRMWInst::And;
  else if (op == "or") bo = AtomicRMWInst::Or;
  else if (op == "xor") bo = AtomicRMWInst::Xor;
  else if (op == "xchg") bo = AtomicRMWInst::Xchg;
  else if (op == "min") bo = fp ? AtomicRMWInst::FMin : sgn ? AtomicRMWInst::Min : AtomicRMWInst::UMin;
  else if (op == "max") bo = fp ? AtomicRMWInst::FMax : sgn ? AtomicRMWInst::Max : AtomicRMWInst::UMax;
  else fail("intrinsic", name);
  Value *rmw = B.CreateAtomicRMW(bo, ptr, ci->getArgOperand(1), MaybeAlign(), AtomicOrdering::Monotonic, ss);
  // Metal 3.1's 64-bit atomic_max/min on ulong (air.atomic.global.max.u.i64) return nothing: a RED
  return ci->getType()->isVoidTy() ? nullptr : rmw;
}
Value *Lower::convert(CallInst *ci, StringRef name) {
  // air.convert.<to kind>.<to ty>.<from kind>.<from ty>, kinds f / s / u ; .sat. variants saturate
  SmallVector<StringRef, 8> p; name.split(p, '.');
  bool sat = p.size() > 2 && p[2] == "sat";
  unsigned k = sat ? 3 : 2;
  if (p.size() < k + 4) fail("intrinsic", name);
  StringRef to = p[k], from = p[k + 2];
  Value *v = ci->getArgOperand(0); Type *T = ci->getType();
  // bfloat (MSL 3.1): the conversions as bit operations, rounding to nearest even (MSL's rounding for bfloat), so
  // no step depends on how NVIDIA's compiler converts to bf16. A bfloat is a float's high 16 bits.
  auto withTy = [&](Type *et, Type *like) -> Type * {
    if (auto *vt = dyn_cast<FixedVectorType>(like)) return FixedVectorType::get(et, vt->getNumElements());
    return et;
  };
  if (v->getType()->getScalarType()->isBFloatTy()) {
    // bfloat -> float is exact; then the conversion from float
    Value *b = B.CreateZExt(B.CreateBitCast(v, withTy(B.getInt16Ty(), v->getType())), withTy(X.i32(), v->getType()));
    v = B.CreateBitCast(B.CreateShl(b, 16), withTy(X.f32(), v->getType()));
    if (T->getScalarType()->isFloatTy() && to == "f") return v;
    from = "f";
  }
  if (T->getScalarType()->isBFloatTy()) {
    Type *I16 = withTy(B.getInt16Ty(), T), *I32 = withTy(X.i32(), T), *I64 = withTy(B.getInt64Ty(), T);
    Value *bits;
    if (from == "f") {
      Value *f = v->getType()->getScalarType()->isFloatTy() ? v : B.CreateFPCast(v, withTy(X.f32(), T));
      Value *b = B.CreateBitCast(f, I32);
      Value *rn = B.CreateLShr(B.CreateAdd(B.CreateAdd(b, ConstantInt::get(I32, 0x7fff)), B.CreateAnd(B.CreateLShr(b, 16), ConstantInt::get(I32, 1))), 16);
      Value *qnan = B.CreateOr(B.CreateLShr(b, 16), ConstantInt::get(I32, 0x40));
      bits = B.CreateTrunc(B.CreateSelect(B.CreateFCmpUNO(f, f), qnan, rn), I16);
    } else {
      // an integer: its magnitude m with top bit n, 8 significant bits (the top one implicit) rounded to nearest even
      bool sg = from == "s";
      Value *x = sg ? B.CreateSExtOrTrunc(v, I64) : B.CreateZExtOrTrunc(v, I64);
      Value *neg = sg ? B.CreateICmpSLT(x, ConstantInt::get(I64, 0)) : (Value *)ConstantInt::getFalse(withTy(B.getInt1Ty(), T));
      Value *m = B.CreateSelect(neg, B.CreateNeg(x), x);
      Value *n = B.CreateSub(ConstantInt::get(I64, 63), B.CreateBinaryIntrinsic(Intrinsic::ctlz, m, B.getFalse()));
      Value *big = B.CreateICmpSGT(n, ConstantInt::get(I64, 7));
      Value *sh = B.CreateSelect(big, B.CreateSub(n, ConstantInt::get(I64, 7)), ConstantInt::get(I64, 0));
      Value *ls = B.CreateSelect(big, ConstantInt::get(I64, 0), B.CreateSub(ConstantInt::get(I64, 7), n));
      Value *mant = B.CreateShl(B.CreateLShr(m, sh), ls);
      Value *one = ConstantInt::get(I64, 1);
      Value *rem = B.CreateAnd(m, B.CreateSub(B.CreateShl(one, sh), one));
      Value *half = B.CreateLShr(B.CreateShl(one, sh), one);   // 0 when nothing is shifted out
      Value *up = B.CreateAnd(big, B.CreateOr(B.CreateICmpUGT(rem, half),
                                              B.CreateAnd(B.CreateICmpEQ(rem, half), B.CreateICmpNE(B.CreateAnd(mant, one), ConstantInt::get(I64, 0)))));
      Value *r = B.CreateAdd(B.CreateAdd(B.CreateShl(B.CreateAdd(n, ConstantInt::get(I64, 127)), 7), B.CreateSub(mant, ConstantInt::get(I64, 128))),
                             B.CreateZExt(up, I64));
      r = B.CreateSelect(B.CreateICmpEQ(m, ConstantInt::get(I64, 0)), ConstantInt::get(I64, 0), r);
      r = B.CreateOr(r, B.CreateSelect(neg, ConstantInt::get(I64, 0x8000), ConstantInt::get(I64, 0)));
      bits = B.CreateTrunc(r, I16);
    }
    return B.CreateBitCast(bits, T);
  }
  if (to == "f" && from == "f") return T->getScalarSizeInBits() > v->getType()->getScalarSizeInBits() ? B.CreateFPExt(v, T) : B.CreateFPTrunc(v, T);
  if (to == "f") return from == "s" ? B.CreateSIToFP(v, T) : B.CreateUIToFP(v, T);
  // to bool: Metal follows C++, bool(x) is x != 0 (NaN is true), never the low bit; and NVIDIA's NVVM has no
  // llvm.fptoui.sat.i1 (its compiler aborts on one: CoreImage solverConstraints, 2026-12-04)
  if (T->getScalarSizeInBits() == 1)
    return from == "f" ? B.CreateFCmpUNE(v, Constant::getNullValue(v->getType())) : B.CreateICmpNE(v, Constant::getNullValue(v->getType()));
  if (from == "f") {
    if (X.stage != "vertex" && !X.rog && !X.preBlackwell) return B.CreateIntrinsic(to == "s" ? Intrinsic::fptosi_sat : Intrinsic::fptoui_sat, {T, v->getType()}, {v});
    // (also any card before the RTX 50: for sm_75, sm_86 and sm_89 the compiler gives no NVuc for it in a fragment shader
    // either, WindowServer's read_surf_frag on an RTX 4060, 1-ene-2027)
    // (also a fragment with raster order groups: with begin/end.psi the compiler gives no NVuc for llvm.fptoui.sat either,
    // a_rog 15-dic) vertex shaders: NVIDIA's compiler returns success without an NVuc for llvm.fpto[su]i.sat (any width: QuartzCore's
    // path_stroke_curve_vert, reduced to its one llvm.fptoui.sat.i16.f32; the same with i8, i16 and i32, unsigned or
    // signed), as for llvm.sin/cos there. The same saturation, spelled out: NaN gives 0, below the range its minimum,
    // at or above 2^N (2^(N-1) signed) its maximum; half is widened to float first so the bounds stay exact.
    bool sg = to == "s";
    unsigned n = T->getScalarSizeInBits();
    if (v->getType()->getScalarType()->isHalfTy()) {
      Type *ft = B.getFloatTy();
      if (auto *vt = dyn_cast<VectorType>(v->getType())) ft = VectorType::get(ft, vt->getElementCount());
      v = B.CreateFPExt(v, ft);
    }
    Type *F = v->getType();
    Constant *lo = ConstantFP::get(F, sg ? -std::ldexp(1.0, (int)n - 1) : 0.0), *hi = ConstantFP::get(F, std::ldexp(1.0, sg ? (int)n - 1 : (int)n));
    Value *c = B.CreateBinaryIntrinsic(Intrinsic::maxnum, v, lo);   // NaN -> lo
    Value *r = sg ? B.CreateFPToSI(B.CreateSelect(B.CreateFCmpOGE(c, hi), lo, c), T) : B.CreateFPToUI(B.CreateSelect(B.CreateFCmpOGE(c, hi), lo, c), T);
    r = B.CreateSelect(B.CreateFCmpOGE(v, hi), ConstantInt::get(T, sg ? APInt::getSignedMaxValue(n) : APInt::getMaxValue(n)), r);
    if (sg) r = B.CreateSelect(B.CreateFCmpUNO(v, v), Constant::getNullValue(T), r);
    return r;
  }
  if (sat) {
    unsigned tb = T->getScalarSizeInBits(), fb = v->getType()->getScalarSizeInBits();
    bool ss = from == "s", ts = to == "s";
    Value *x = v;
    if (fb > tb || (ss != ts)) {
      // clamp in the wider of the two, then truncate
      APInt lo = ts ? APInt::getSignedMinValue(tb) : APInt::getMinValue(tb), hi = ts ? APInt::getSignedMaxValue(tb) : APInt::getMaxValue(tb);
      unsigned wb = std::max(tb, fb) + 1;
      Type *W = T->isVectorTy() ? (Type *)VectorType::get(IntegerType::get(X.C, wb), cast<VectorType>(T)) : IntegerType::get(X.C, wb);
      x = ss ? B.CreateSExt(v, W) : B.CreateZExt(v, W);
      Constant *L = ConstantInt::get(W, ts ? lo.sext(wb) : lo.zext(wb)), *H = ConstantInt::get(W, ts ? hi.sext(wb) : hi.zext(wb));
      x = B.CreateBinaryIntrinsic(Intrinsic::smax, x, L); x = B.CreateBinaryIntrinsic(Intrinsic::smin, x, H);
      return B.CreateTrunc(x, T);
    }
    return from == "s" ? B.CreateSExtOrTrunc(v, T) : B.CreateZExtOrTrunc(v, T);
  }
  return from == "s" ? B.CreateSExtOrTrunc(v, T) : B.CreateZExtOrTrunc(v, T);
}
Value *Lower::math(CallInst *ci, StringRef base, bool fast) {
  auto a = [&](unsigned i) { return ci->getArgOperand(i); };
  Type *t = ci->getType();
  auto un = [&](Intrinsic::ID id) { return B.CreateUnaryIntrinsic(id, a(0)); };
  auto bin = [&](Intrinsic::ID id) { return B.CreateBinaryIntrinsic(id, a(0), a(1)); };
  auto map1 = [&](std::function<Value *(Value *)> f) { return mapScalar(B, a(0), f); };
  if (X.metalMath) {
    // precise: the library for everything NVIDIA lowers to bare MUFU approximations or our formulas do not bound
    // (table 8.1); half has no fast table (8.3), so it always takes the precise path. Fast float keeps the MUFU
    // lowering where it meets table 8.2 (measured by the ULP probe) and takes the library where it does not.
    bool half = t->getScalarType()->isHalfTy();
    static const auto &precise1 = *new const std::set<std::string>{"sqrt", "sin", "cos", "tan", "exp", "exp2", "exp10", "log", "log2", "log10",
                                                   "atan", "asin", "acos", "sinh", "cosh", "tanh",
                                                   "sinpi", "cospi", "tanpi", "asinh", "acosh", "atanh"};
    // 382-573 ulp formulas vs 5 ulp; the pi-scaled trigonometry and the inverse hyperbolics have no MUFU lowering
    // that meets even table 8.2, so their fast forms take the precise library too (shader precision always)
    static const auto &fastLib = *new const std::set<std::string>{"asin", "acos", "atan", "atan2", "sinpi", "cospi", "tanpi", "asinh", "acosh", "atanh"};
    // fmod (0 ulp): frem becomes |x| - floor(|x| * MUFU.RCP(|y|)) * |y| in NVIDIA's lowering; the library divides exactly
    std::string b = base.str();
    bool lib = (!fast || half || fastLib.count(b)) && !X.mathKeep.count(b);
    if (b == "pow" && !X.mathKeep.count(b)) { if (Value *r = powConstInt(B, a(0), a(1))) return r; }
    if (fast && !half && b == "log2" && !X.mathKeep.count(b)) { if (Value *r = mmCall(X, B, "log2_f", {a(0)})) return r; }  // MUFU.LG2: 2.2 ulp just outside [0.5, 2] (u1)
    if (b == "rsqrt" && !X.mathKeep.count(b)) { if (Value *r = mmCall(X, B, half ? "rsqrt_h" : fast ? "rsqrt_f" : "rsqrt_p", {a(0)})) return r; }
    else if (lib && precise1.count(b)) { if (Value *r = mmCall(X, B, b + "_p", {a(0)})) return r; }
    else if (lib && (b == "pow" || b == "powr" || b == "atan2" || b == "fmod")) { if (Value *r = mmCall(X, B, b + "_p", {a(0), a(1)})) return r; }
    else if (half && (b == "fma" || b == "mad")) { if (Value *r = mmCall(X, B, "fma_h", {a(0), a(1), a(2)})) return r; }
  }
  if (base == "sqrt") return un(Intrinsic::sqrt);
  if (base == "rsqrt") return B.CreateFDiv(ConstantFP::get(t, 1.0), un(Intrinsic::sqrt));
  if (base == "fabs") return un(Intrinsic::fabs);
  if (base == "floor") return un(Intrinsic::floor);
  if (base == "ceil") return un(Intrinsic::ceil);
  if (base == "trunc") return un(Intrinsic::trunc);
  if (base == "rint") return un(Intrinsic::rint);
  if (base == "round") return un(Intrinsic::round);
  // vertex shaders: NVIDIA's compiler returns success without an NVuc for llvm.sin/llvm.cos there (MetalTest's
  // geometry, reduced to one llvm.cos); in compute and fragment code it lowers them to MUFU.SIN/MUFU.COS, which is
  // what llvm.nvvm.{sin,cos}.approx.f32 give, and the driver's own vertex bitcode uses those.
  auto trig = [&](Intrinsic::ID id, const char *nv) -> Value * {
    if (X.stage != "vertex" && !X.preBlackwell) return un(id);
    return map1([&](Value *s) -> Value * {
      Type *st = s->getType();
      Value *f = st->isFloatTy() ? s : B.CreateFPExt(s, B.getFloatTy());
      Value *r = B.CreateCall(X.decl(nv, B.getFloatTy(), {B.getFloatTy()}, true), {f});
      return st->isFloatTy() ? r : B.CreateFPTrunc(r, st);
    });
  };
  if (base == "sin") return trig(Intrinsic::sin, "llvm.nvvm.sin.approx.f32");
  if (base == "cos") return trig(Intrinsic::cos, "llvm.nvvm.cos.approx.f32");
  if (base == "tan") return B.CreateFDiv(trig(Intrinsic::sin, "llvm.nvvm.sin.approx.f32"), trig(Intrinsic::cos, "llvm.nvvm.cos.approx.f32"));
  // sincos(x, thread T &c) (air.sincos / air.fast_sincos, CoreImage's ci_stdlib): returns sin(x) and stores cos(x)
  // through the pointer. Precise (and half) take the library's one-reduction __mm_sincos_p per element; fast float
  // keeps what fast sin and cos get (table 8.2)
  if (base == "sincos") {
    Type *st = t->getScalarType();
    Value *sv, *cv;
    if (X.metalMath && (!fast || st->isHalfTy()) && (st->isFloatTy() || st->isHalfTy()) && !X.mathKeep.count("sin") && !X.mathKeep.count("cos")) {
      auto *vt = dyn_cast<FixedVectorType>(t);
      unsigned k = vt ? vt->getNumElements() : 1;
      auto *v2 = FixedVectorType::get(B.getFloatTy(), 2);
      FunctionCallee f = X.decl("__mm_sincos_p", v2, {B.getFloatTy()}, true);
      sv = vt ? (Value *)UndefValue::get(t) : nullptr; cv = sv;
      for (unsigned i = 0; i < k; ++i) {
        Value *e = vt ? B.CreateExtractElement(a(0), i) : a(0);
        if (st->isHalfTy()) e = B.CreateFPExt(e, B.getFloatTy());
        Value *both = B.CreateCall(f, {e});
        Value *si = B.CreateExtractElement(both, uint64_t(0)), *co = B.CreateExtractElement(both, 1);
        if (st->isHalfTy()) { si = B.CreateFPTrunc(si, st); co = B.CreateFPTrunc(co, st); }
        sv = vt ? B.CreateInsertElement(sv, si, i) : si; cv = vt ? B.CreateInsertElement(cv, co, i) : co;
      }
    } else {
      sv = trig(Intrinsic::sin, "llvm.nvvm.sin.approx.f32"); cv = trig(Intrinsic::cos, "llvm.nvvm.cos.approx.f32");
    }
    B.CreateStore(cv, a(1));
    return sv;
  }
  // half log2: NVIDIA's 620.70.06 compiler traps (SIGILL in _nv002nvvm) on llvm.log2.f16 in a fragment shader
  // (QuartzCore's variable_blur_frag_lph and glass_background*_lph; the same NVVM with llvm.log2.f32 between an
  // fpext and an fptrunc compiles). Its own GLSL lowering of a float16_t log2 is llvm.nvvm.lg2.approx.f16; the float
  // log2 rounded to half is at least as accurate as Metal's half log2, so that is what half gets.
  // vertex shaders: as with sin/cos above, NVIDIA's compiler returns success without an NVuc for llvm.exp2 there
  // (Angry Birds' Unity vertex shader with spherical-harmonics gamma, pow(x, 1/2.4) = exp2(log2(x) / 2.4), K1 14-dic:
  // every pipeline with it "nvg_s3_compile 4"); its own vertex lowering is MUFU.EX2 / MUFU.LG2, which
  // llvm.nvvm.{ex2,lg2}.approx.f32 give, per lane
  auto mufu = [&](Value *x, const char *nv) -> Value * {
    return mapScalar(B, x, [&](Value *s) -> Value * {
      Type *st = s->getType();
      Value *f = st->isFloatTy() ? s : B.CreateFPExt(s, B.getFloatTy());
      Value *r = B.CreateCall(X.decl(nv, B.getFloatTy(), {B.getFloatTy()}, true), {f});
      return st->isFloatTy() ? r : B.CreateFPTrunc(r, st);
    });
  };
  // compute too: 620.85.02 gives no NVuc for a kernel with llvm.exp2 inside a subgroup reduction (PolyStrata's
  // flash-attention MMA, reduced in the cloud); MUFU.EX2 is what it lowers to where it does compile
  // and fragments before the RTX 50: no NVuc for llvm.exp2 on sm_75, sm_86 and sm_89 (QuartzCore's RippleFragment)
  auto ex2 = [&](Value *x) -> Value * {
    return X.stage != "fragment" || X.preBlackwell ? mufu(x, "llvm.nvvm.ex2.approx.f32") : B.CreateUnaryIntrinsic(Intrinsic::exp2, x);
  };
  auto lg2 = [&](Value *x) -> Value * {
    Type *xt = x->getType();
    if (X.stage == "vertex" || X.preBlackwell) return mufu(x, "llvm.nvvm.lg2.approx.f32");
    if (!xt->getScalarType()->isHalfTy()) return B.CreateUnaryIntrinsic(Intrinsic::log2, x);
    Type *ft = xt->isVectorTy() ? (Type *)VectorType::get(B.getFloatTy(), cast<VectorType>(xt)->getElementCount()) : B.getFloatTy();
    return B.CreateFPTrunc(B.CreateUnaryIntrinsic(Intrinsic::log2, B.CreateFPExt(x, ft)), xt);
  };
  if (base == "exp2") return ex2(a(0));
  if (base == "log2") return lg2(a(0));
  if (base == "exp") return ex2(B.CreateFMul(a(0), ConstantFP::get(t, M_LOG2E)));
  if (base == "exp10") return ex2(B.CreateFMul(a(0), ConstantFP::get(t, M_LN10 / M_LN2)));
  if (base == "log") return B.CreateFMul(lg2(a(0)), ConstantFP::get(t, M_LN2));
  if (base == "log10") return B.CreateFMul(lg2(a(0)), ConstantFP::get(t, M_LN2 / M_LN10));
  if (base == "pow" || base == "powr") return ex2(B.CreateFMul(a(1), lg2(a(0))));
  if (base == "fmin") return bin(Intrinsic::minnum);
  if (base == "fmax") return bin(Intrinsic::maxnum);
  if (base == "fmin3") return B.CreateBinaryIntrinsic(Intrinsic::minnum, bin(Intrinsic::minnum), a(2));
  if (base == "fmax3") return B.CreateBinaryIntrinsic(Intrinsic::maxnum, bin(Intrinsic::maxnum), a(2));
  if (base == "fma" || base == "mad") return B.CreateIntrinsic(Intrinsic::fma, {t}, {a(0), a(1), a(2)});
  if (base == "copysign") return bin(Intrinsic::copysign);
  if (base == "fmod") return B.CreateFRem(a(0), a(1));
  if (base == "saturate") return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, a(0), ConstantFP::get(t, 0.0)), ConstantFP::get(t, 1.0));
  if (base == "fract") return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateFSub(a(0), un(Intrinsic::floor)), ConstantFP::get(t, t->getScalarType()->isHalfTy() ? 0x1.ffcp-1 : 0x1.fffffep-1));  // largest value below 1
  if (base == "clamp" && t->getScalarType()->isFloatingPointTy())
    return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, a(0), a(1)), a(2));
  if (base == "mix") return B.CreateIntrinsic(Intrinsic::fma, {t}, {B.CreateFSub(a(1), a(0)), a(2), a(0)});
  if (base == "step") return B.CreateSelect(B.CreateFCmpOLT(a(1), a(0)), ConstantFP::get(t, 0.0), ConstantFP::get(t, 1.0));
  if (base == "smoothstep") {
    Value *x = B.CreateFDiv(B.CreateFSub(a(2), a(0)), B.CreateFSub(a(1), a(0)));
    x = B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, x, ConstantFP::get(t, 0.0)), ConstantFP::get(t, 1.0));
    return B.CreateFMul(B.CreateFMul(x, x), B.CreateFSub(ConstantFP::get(t, 3.0), B.CreateFMul(x, ConstantFP::get(t, 2.0))));
  }
  if (base == "sign") {
    Value *s = B.CreateBinaryIntrinsic(Intrinsic::copysign, ConstantFP::get(t, 1.0), a(0));
    return B.CreateSelect(B.CreateFCmpOEQ(a(0), ConstantFP::get(t, 0.0)), ConstantFP::get(t, 0.0), s);
  }
  // --math approx (and double): sinpi/cospi/tanpi of the product with pi, the inverse hyperbolics as their logarithms
  // (Metal's table 8.2 formulas); the default goes through metal_math above
  if (base == "sinpi" || base == "cospi" || base == "tanpi") {
    Value *px = B.CreateFMul(a(0), ConstantFP::get(t, M_PI));
    auto sc = [&](bool sn) -> Value * {   // vertex shaders: MUFU.SIN/COS, as trig() above
      if (X.stage == "vertex" || X.preBlackwell) return mufu(px, sn ? "llvm.nvvm.sin.approx.f32" : "llvm.nvvm.cos.approx.f32");
      return B.CreateUnaryIntrinsic(sn ? Intrinsic::sin : Intrinsic::cos, px);
    };
    if (base == "sinpi") return sc(true);
    if (base == "cospi") return sc(false);
    return B.CreateFDiv(sc(true), sc(false));
  }
  if (base == "asinh" || base == "acosh") {   // log(x + sqrt(x*x +- 1))
    Value *q = B.CreateFAdd(B.CreateFMul(a(0), a(0)), ConstantFP::get(t, base == "asinh" ? 1.0 : -1.0));
    return B.CreateFMul(lg2(B.CreateFAdd(a(0), B.CreateUnaryIntrinsic(Intrinsic::sqrt, q))), ConstantFP::get(t, M_LN2));
  }
  if (base == "atanh")   // 0.5 * log((1 + x) / (1 - x))
    return B.CreateFMul(lg2(B.CreateFDiv(B.CreateFAdd(ConstantFP::get(t, 1.0), a(0)), B.CreateFSub(ConstantFP::get(t, 1.0), a(0)))), ConstantFP::get(t, 0.5 * M_LN2));
  if (base == "atan") return map1([&](Value *x) { return atanS(B, x); });
  if (base == "atan2") return mapScalar2(B, a(0), a(1), [&](Value *y, Value *x) { return atan2S(B, y, x); });
  if (base == "asin") return map1([&](Value *x) { return asinS(B, x); });
  if (base == "acos") return map1([&](Value *x) { return acosS(B, x); });
  if (base == "sinh" || base == "cosh" || base == "tanh") {
    Value *e = ex2(B.CreateFMul(a(0), ConstantFP::get(t, M_LOG2E))), *ie = B.CreateFDiv(ConstantFP::get(t, 1.0), e);
    if (base == "sinh") return B.CreateFMul(B.CreateFSub(e, ie), ConstantFP::get(t, 0.5));
    if (base == "cosh") return B.CreateFMul(B.CreateFAdd(e, ie), ConstantFP::get(t, 0.5));
    // tanh = 1 - 2 / (e^2x + 1), clamped so large |x| stays finite
    Value *x = B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, a(0), ConstantFP::get(t, -15.0)), ConstantFP::get(t, 15.0));
    Value *e2 = ex2(B.CreateFMul(x, ConstantFP::get(t, 2.0 * M_LOG2E)));
    return B.CreateFSub(ConstantFP::get(t, 1.0), B.CreateFDiv(ConstantFP::get(t, 2.0), B.CreateFAdd(e2, ConstantFP::get(t, 1.0))));
  }
  if (base == "dot") {
    Value *m = B.CreateFMul(a(0), a(1));
    unsigned k = cast<FixedVectorType>(a(0)->getType())->getNumElements();
    Value *r = B.CreateExtractElement(m, uint64_t(0));
    for (unsigned i = 1; i < k; ++i) r = B.CreateFAdd(r, B.CreateExtractElement(m, i));
    return r;
  }
  // distance(a, b) is length(a - b), the same lowering (MSL 6.9); a scalar's is |a - b|
  if (base == "length" || base == "distance") {
    Value *v = base == "distance" ? B.CreateFSub(a(0), a(1)) : a(0);
    if (!v->getType()->isVectorTy()) return B.CreateUnaryIntrinsic(Intrinsic::fabs, v);
    Value *m = B.CreateFMul(v, v); unsigned k = cast<FixedVectorType>(v->getType())->getNumElements();
    Value *r = B.CreateExtractElement(m, uint64_t(0));
    for (unsigned i = 1; i < k; ++i) r = B.CreateFAdd(r, B.CreateExtractElement(m, i));
    return B.CreateUnaryIntrinsic(Intrinsic::sqrt, r);
  }
  if (base == "normalize") {
    Value *m = B.CreateFMul(a(0), a(0)); unsigned k = cast<FixedVectorType>(a(0)->getType())->getNumElements();
    Value *r = B.CreateExtractElement(m, uint64_t(0));
    for (unsigned i = 1; i < k; ++i) r = B.CreateFAdd(r, B.CreateExtractElement(m, i));
    Value *inv = B.CreateFDiv(ConstantFP::get(r->getType(), 1.0), B.CreateUnaryIntrinsic(Intrinsic::sqrt, r));
    return B.CreateFMul(a(0), B.CreateVectorSplat(k, inv));
  }
  if (base == "cross") {
    auto e = [&](Value *v, unsigned i) { return B.CreateExtractElement(v, i); };
    Value *r = UndefValue::get(t);
    for (unsigned i = 0; i < 3; ++i) {
      unsigned j = (i + 1) % 3, k = (i + 2) % 3;
      r = B.CreateInsertElement(r, B.CreateFSub(B.CreateFMul(e(a(0), j), e(a(1), k)), B.CreateFMul(e(a(0), k), e(a(1), j))), i);
    }
    return r;
  }
  if (base == "fmedian3") {  // max(min(a, b), min(max(a, b), c))
    Value *lo = bin(Intrinsic::minnum), *hi = bin(Intrinsic::maxnum);
    return B.CreateBinaryIntrinsic(Intrinsic::maxnum, lo, B.CreateBinaryIntrinsic(Intrinsic::minnum, hi, a(2)));
  }
  if (base == "ldexp" && t->getScalarType()->isFloatTy()) {
    // x * 2^e as two exact power-of-two multiplies, e clamped to [-252, 254] so each half is a normal exponent
    Type *it = t->isVectorTy() ? (Type *)VectorType::get(X.i32(), cast<VectorType>(t)) : X.i32();
    Value *e = a(1);
    if (e->getType() != it) e = B.CreateVectorSplat(cast<FixedVectorType>(t)->getNumElements(), e);
    e = B.CreateBinaryIntrinsic(Intrinsic::smin, B.CreateBinaryIntrinsic(Intrinsic::smax, e, ConstantInt::get(it, -252)), ConstantInt::get(it, 254));
    Value *h = B.CreateAShr(e, ConstantInt::get(it, 1)), *k = B.CreateSub(e, h);
    auto p2 = [&](Value *n) { return B.CreateBitCast(B.CreateShl(B.CreateAdd(n, ConstantInt::get(it, 127)), ConstantInt::get(it, 23)), t); };
    return B.CreateFMul(B.CreateFMul(a(0), p2(h)), p2(k));
  }
  if (base == "isnan") return B.CreateFCmpUNO(a(0), a(0));
  if (base == "isinf") return B.CreateFCmpOEQ(un(Intrinsic::fabs), ConstantFP::getInfinity(a(0)->getType()));
  if (base == "isfinite") return B.CreateFCmpOLT(un(Intrinsic::fabs), ConstantFP::getInfinity(a(0)->getType()));
  if (base == "signbit") return B.CreateICmpSLT(B.CreateBitCast(a(0), IntegerType::get(X.C, a(0)->getType()->getScalarSizeInBits())), B.getIntN(a(0)->getType()->getScalarSizeInBits(), 0));
  (void)fast;
  return nullptr;
}
Value *Lower::integer(CallInst *ci, StringRef base, bool sgn) {
  auto a = [&](unsigned i) { return ci->getArgOperand(i); };
  Type *t = ci->getType();
  if (base == "abs") return B.CreateBinaryIntrinsic(Intrinsic::abs, a(0), B.getFalse());
  if (base == "min") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::smin : Intrinsic::umin, a(0), a(1));
  if (base == "max") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::smax : Intrinsic::umax, a(0), a(1));
  if (base == "clamp") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::smin : Intrinsic::umin,
                                                     B.CreateBinaryIntrinsic(sgn ? Intrinsic::smax : Intrinsic::umax, a(0), a(1)), a(2));
  if (base == "clz") return B.CreateBinaryIntrinsic(Intrinsic::ctlz, a(0), B.getFalse());
  if (base == "ctz") return B.CreateBinaryIntrinsic(Intrinsic::cttz, a(0), B.getFalse());
  if (base == "popcount") return B.CreateUnaryIntrinsic(Intrinsic::ctpop, a(0));
  if (base == "reverse_bits") return B.CreateUnaryIntrinsic(Intrinsic::bitreverse, a(0));
  if (base == "rotate") return B.CreateIntrinsic(Intrinsic::fshl, {t}, {a(0), a(0), a(1)});
  if (base == "add_sat") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::sadd_sat : Intrinsic::uadd_sat, a(0), a(1));
  if (base == "sub_sat") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::ssub_sat : Intrinsic::usub_sat, a(0), a(1));
  // max3 / min3 / median3 of integers, and mad_hi = mul_hi(a, b) + c (MSL 6.4: the high half of a*b, plus c, wrapping)
  if (base == "max3" || base == "min3" || base == "median3") {
    Intrinsic::ID mn = sgn ? Intrinsic::smin : Intrinsic::umin, mx = sgn ? Intrinsic::smax : Intrinsic::umax;
    if (base == "max3") return B.CreateBinaryIntrinsic(mx, B.CreateBinaryIntrinsic(mx, a(0), a(1)), a(2));
    if (base == "min3") return B.CreateBinaryIntrinsic(mn, B.CreateBinaryIntrinsic(mn, a(0), a(1)), a(2));
    Value *lo = B.CreateBinaryIntrinsic(mn, a(0), a(1)), *hi = B.CreateBinaryIntrinsic(mx, a(0), a(1));
    return B.CreateBinaryIntrinsic(mx, lo, B.CreateBinaryIntrinsic(mn, hi, a(2)));
  }
  if (base == "mul_hi" || base == "mad_hi") {
    unsigned bits = t->getScalarSizeInBits();
    Type *W = t->isVectorTy() ? (Type *)VectorType::get(IntegerType::get(X.C, 2 * bits), cast<VectorType>(t)) : IntegerType::get(X.C, 2 * bits);
    Value *x = sgn ? B.CreateSExt(a(0), W) : B.CreateZExt(a(0), W), *y = sgn ? B.CreateSExt(a(1), W) : B.CreateZExt(a(1), W);
    Value *hi = B.CreateTrunc(B.CreateLShr(B.CreateMul(x, y), bits), t);
    return base == "mad_hi" ? B.CreateAdd(hi, a(2)) : hi;
  }
  if (base == "mad_sat") {
    // a * b + c clamped to the type, in twice the width (a legal integer type: NVIDIA's compiler stops on i66).
    // Signed: the product and the sum fit; unsigned: the product fits, the sum saturates.
    unsigned bits = t->getScalarSizeInBits(), wb = 2 * bits;
    if (bits == 64 && (X.stage == "vertex" || X.preBlackwell)) {
      // NVIDIA's compiler traps on the i128 minimum and maximum in vertex shaders, and anywhere before the RTX 50: the
      // same sum in two 64-bit halves, which fits when the high one only extends the low one
      Type *W = t->isVectorTy() ? (Type *)VectorType::get(IntegerType::get(X.C, wb), cast<VectorType>(t)) : IntegerType::get(X.C, wb);
      auto w = [&](unsigned i) { return sgn ? B.CreateSExt(a(i), W) : B.CreateZExt(a(i), W); };
      Value *hi = B.CreateTrunc(B.CreateLShr(B.CreateMul(w(0), w(1)), ConstantInt::get(W, 64)), t), *pl = B.CreateMul(a(0), a(1));
      Value *lo = B.CreateAdd(pl, a(2)), *carry = B.CreateICmpULT(lo, pl), *zero = Constant::getNullValue(t);
      if (!sgn) return B.CreateSelect(B.CreateOr(B.CreateICmpNE(hi, zero), carry), Constant::getAllOnesValue(t), lo);
      Value *sh = ConstantInt::get(t, 63);
      hi = B.CreateAdd(B.CreateAdd(hi, B.CreateAShr(a(2), sh)), B.CreateZExt(carry, t));
      Value *bound = B.CreateSelect(B.CreateICmpSLT(hi, zero), ConstantInt::get(t, APInt::getSignedMinValue(64)), ConstantInt::get(t, APInt::getSignedMaxValue(64)));
      return B.CreateSelect(B.CreateICmpEQ(hi, B.CreateAShr(lo, sh)), lo, bound);
    }
    Type *W = t->isVectorTy() ? (Type *)VectorType::get(IntegerType::get(X.C, wb), cast<VectorType>(t)) : IntegerType::get(X.C, wb);
    auto w = [&](unsigned i) { return sgn ? B.CreateSExt(a(i), W) : B.CreateZExt(a(i), W); };
    Value *p = B.CreateMul(w(0), w(1)), *r;
    if (sgn) {
      r = B.CreateAdd(p, w(2));
      r = B.CreateBinaryIntrinsic(Intrinsic::smax, r, ConstantInt::get(W, APInt::getSignedMinValue(bits).sext(wb)));
      r = B.CreateBinaryIntrinsic(Intrinsic::smin, r, ConstantInt::get(W, APInt::getSignedMaxValue(bits).sext(wb)));
    } else {
      r = B.CreateBinaryIntrinsic(Intrinsic::uadd_sat, p, w(2));
      r = B.CreateBinaryIntrinsic(Intrinsic::umin, r, ConstantInt::get(W, APInt::getMaxValue(bits).zext(wb)));
    }
    return B.CreateTrunc(r, t);
  }
  if (base == "mad24" || base == "mul24") {  // the low 24 bits of each factor, sign- or zero-extended
    Value *k8 = ConstantInt::get(t, 8), *m24 = ConstantInt::get(t, 0xffffff);
    auto n = [&](Value *v) { return sgn ? B.CreateAShr(B.CreateShl(v, k8), k8) : B.CreateAnd(v, m24); };
    Value *r = B.CreateMul(n(a(0)), n(a(1)));
    return base == "mad24" ? B.CreateAdd(r, a(2)) : r;
  }
  if (base == "abs_diff") {
    Value *gt = sgn ? B.CreateICmpSGT(a(0), a(1)) : B.CreateICmpUGT(a(0), a(1));
    return B.CreateSelect(gt, B.CreateSub(a(0), a(1)), B.CreateSub(a(1), a(0)));
  }
  if (base == "hadd" || base == "rhadd") {  // (x + y [+ 1]) >> 1 without overflow
    Value *r = B.CreateAdd(sgn ? B.CreateAShr(a(0), 1) : B.CreateLShr(a(0), 1), sgn ? B.CreateAShr(a(1), 1) : B.CreateLShr(a(1), 1));
    Value *lsb = base == "hadd" ? B.CreateAnd(B.CreateAnd(a(0), a(1)), ConstantInt::get(t, 1)) : B.CreateAnd(B.CreateOr(a(0), a(1)), ConstantInt::get(t, 1));
    return B.CreateAdd(r, lsb);
  }
  if (base == "extract_bits") {  // (x, offset, bits)
    unsigned bits = t->getScalarSizeInBits();
    Value *off = B.CreateZExtOrTrunc(a(1), t), *n = B.CreateZExtOrTrunc(a(2), t);
    Value *sh = B.CreateShl(a(0), B.CreateSub(ConstantInt::get(t, bits), B.CreateAdd(off, n)));
    Value *r = sgn ? B.CreateAShr(sh, B.CreateSub(ConstantInt::get(t, bits), n)) : B.CreateLShr(sh, B.CreateSub(ConstantInt::get(t, bits), n));
    return B.CreateSelect(B.CreateICmpEQ(n, ConstantInt::get(t, 0)), ConstantInt::get(t, 0), r);
  }
  if (base == "insert_bits") {  // (base, insert, offset, bits)
    Value *off = B.CreateZExtOrTrunc(a(2), t), *n = B.CreateZExtOrTrunc(a(3), t);
    unsigned bits = t->getScalarSizeInBits();
    Value *ones = B.CreateSelect(B.CreateICmpUGE(n, ConstantInt::get(t, bits)), Constant::getAllOnesValue(t),
                                 B.CreateSub(B.CreateShl(ConstantInt::get(t, 1), n), ConstantInt::get(t, 1)));
    Value *mask = B.CreateShl(ones, off);
    return B.CreateOr(B.CreateAnd(a(0), B.CreateNot(mask)), B.CreateAnd(B.CreateShl(a(1), off), mask));
  }
  return nullptr;
}

// air.pack.* / air.unpack.*: unorm/snorm 4x8 and 2x16 (x in the low bits, round to nearest even), half2x16, rgb565
// (x in bits 0..4, y 5..10, z 11..15)

// M12 phase 2: indirect command buffers encoded by a kernel. The command_buffer handle is the address of NVGMetal's
// ICB memory (nvg_icb_gpu.h: a header, then one record per command); each encode intrinsic becomes loads and stores
// at the record's offsets. Nothing else changes: the stores are ordinary device stores.
Value *Lower::icbEncode(CallInst *ci, StringRef n) {
  auto i64 = B.getInt64Ty(); auto *i8 = B.getInt8Ty();
  auto addr = [&](Value *v) -> Value * {
    if (v->getType()->isPointerTy()) return B.CreatePtrToInt(v, i64);
    return B.CreateZExtOrTrunc(v, i64);
  };
  auto rec = [&](unsigned a) -> Value * {   // the record of command (arg a, arg a+1)
    Value *base = ci->getArgOperand(a), *idx = B.CreateZExtOrTrunc(ci->getArgOperand(a + 1), i64);
    Value *off = B.CreateAdd(B.getInt64(NVG_ICBG_HEADER), B.CreateMul(idx, B.getInt64(NVG_ICBG_REC)));
    return B.CreateGEP(i8, base, off);
  };
  auto at = [&](Value *r, unsigned off) -> Value * { return off ? B.CreateConstGEP1_32(i8, r, off) : r; };
  auto st32 = [&](Value *r, unsigned off, Value *v) { B.CreateAlignedStore(B.CreateZExtOrTrunc(v, X.i32()), at(r, off), Align(4)); };
  auto st64 = [&](Value *r, unsigned off, Value *v) { B.CreateAlignedStore(addr(v), at(r, off), Align(8)); };
  auto ld32 = [&](Value *r, unsigned off) -> Value * { return B.CreateAlignedLoad(X.i32(), at(r, off), Align(4)); };
  auto orFlags = [&](Value *r, unsigned keep, unsigned set) {   // flags = (flags & keep) | set
    Value *f = ld32(r, NVG_ICBG_FLAGS);
    st32(r, NVG_ICBG_FLAGS, B.CreateOr(B.CreateAnd(f, B.getInt32(keep)), B.getInt32(set)));
  };
  auto bit = [&](Value *r, unsigned off, Value *index) {   // a set mask's bit for buffer index (0..30)
    Value *m = ld32(r, off), *ix = B.CreateZExtOrTrunc(index, X.i32());
    st32(r, off, B.CreateOr(m, B.CreateShl(B.getInt32(1), B.CreateAnd(ix, B.getInt32(31)))));
  };
  auto slot = [&](Value *r, unsigned base, Value *index, unsigned bytes) -> Value * {
    Value *ix = B.CreateZExtOrTrunc(B.CreateAnd(B.CreateZExtOrTrunc(index, X.i32()), B.getInt32(31)), i64);
    return B.CreateGEP(i8, at(r, base), B.CreateMul(ix, B.getInt64(bytes)));
  };
  const unsigned keepState = NVG_ICBG_F_BARRIER | NVG_ICBG_F_PSO;
  if (n == "air.get_size_command_buffer") {
    return B.CreateZExtOrTrunc(B.CreateAlignedLoad(X.i32(), B.CreateConstGEP1_32(i8, ci->getArgOperand(0), NVG_ICBG_H_COUNT), Align(4)),
                               ci->getType());
  }
  if (n == "air.reset_render_command" || n == "air.reset_compute_command") {
    Value *r = rec(0);
    st32(r, NVG_ICBG_FLAGS, B.getInt32(0)); st64(r, NVG_ICBG_PSO, B.getInt64(0));
    st32(r, NVG_ICBG_VSET, B.getInt32(0)); st32(r, NVG_ICBG_FSET, B.getInt32(0));
    for (unsigned k = 0; k < NVG_ICBG_TGLEN_N; k++) st32(r, NVG_ICBG_TGLEN + 4 * k, B.getInt32(0));
    return nullptr;
  }
  if (n == "air.copy_render_command" || n == "air.copy_compute_command") {   // (dst, i, src, j): the whole record
    Value *d = rec(0), *src = rec(2);
    for (unsigned o = 0; o < NVG_ICBG_REC; o += 8)
      B.CreateAlignedStore(B.CreateAlignedLoad(i64, at(src, o), Align(8)), at(d, o), Align(8));
    return nullptr;
  }
  if (n == "air.set_pipeline_state_render_command" || n == "air.set_pipeline_state_compute_command") {
    Value *r = rec(0); st64(r, NVG_ICBG_PSO, ci->getArgOperand(2)); orFlags(r, ~0u, NVG_ICBG_F_PSO); return nullptr;
  }
  if (n.starts_with("air.set_vertex_buffer_render_command") || n.starts_with("air.set_kernel_buffer_compute_command") ||
      n.starts_with("air.set_mesh_buffer_render_command") || n.starts_with("air.set_object_buffer_render_command")) {
    // (cmd, i, ptr, stride, index): the attribute stride is not carried (-1 when the shader gave none)
    Value *r = rec(0), *index = ci->getArgOperand(ci->arg_size() - 1);
    if (ci->arg_size() == 5) if (auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(3))) if (!c->isMinusOne())
      fail("intrinsic", n.str() + " with an attribute stride (supportDynamicAttributeStride in a GPU-encoded command)");
    B.CreateAlignedStore(addr(ci->getArgOperand(2)), slot(r, NVG_ICBG_VBUF, index, 8), Align(8));
    bit(r, NVG_ICBG_VSET, index); return nullptr;
  }
  if (n.starts_with("air.set_fragment_buffer_render_command")) {
    Value *r = rec(0), *index = ci->getArgOperand(3);
    B.CreateAlignedStore(addr(ci->getArgOperand(2)), slot(r, NVG_ICBG_FBUF, index, 8), Align(8));
    bit(r, NVG_ICBG_FSET, index); return nullptr;
  }
  if (n == "air.draw_primitives_render_command") {   // (cmd, i, primitive, start, count, instances, base instance)
    Value *r = rec(0);
    st32(r, NVG_ICBG_PRIM, ci->getArgOperand(2));
    st32(r, NVG_ICBG_DRAW + 0, ci->getArgOperand(4)); st32(r, NVG_ICBG_DRAW + 4, ci->getArgOperand(5));
    st32(r, NVG_ICBG_DRAW + 8, ci->getArgOperand(3)); st32(r, NVG_ICBG_DRAW + 12, ci->getArgOperand(6));
    st32(r, NVG_ICBG_DRAW + 16, B.getInt32(0));
    orFlags(r, keepState, NVG_ICBG_F_ARMED); return nullptr;
  }
  if (n.starts_with("air.draw_indexed_primitives_render_command")) {
    // (cmd, i, primitive, index count, index pointer, instances, base vertex, base instance); the pointer's type
    // (p1i16 / p1i32) is the index type
    Value *r = rec(0);
    const bool i32x = n.ends_with("i32");
    if (!i32x && !n.ends_with("i16")) fail("intrinsic", n.str() + ": index type");
    st32(r, NVG_ICBG_PRIM, ci->getArgOperand(2));
    st32(r, NVG_ICBG_DRAW + 0, ci->getArgOperand(3)); st32(r, NVG_ICBG_DRAW + 4, ci->getArgOperand(5));
    st32(r, NVG_ICBG_DRAW + 8, B.getInt32(0)); st32(r, NVG_ICBG_DRAW + 12, ci->getArgOperand(6));
    st32(r, NVG_ICBG_DRAW + 16, ci->getArgOperand(7));
    st64(r, NVG_ICBG_INDEX, ci->getArgOperand(4));
    orFlags(r, keepState, NVG_ICBG_F_ARMED | NVG_ICBG_F_INDEXED | (i32x ? NVG_ICBG_F_INDEX32 : 0)); return nullptr;
  }
  if (n == "air.concurrent_dispatch_threadgroups_compute_command" || n == "air.concurrent_dispatch_threads_compute_command") {
    Value *r = rec(0), *g = ci->getArgOperand(2), *t = ci->getArgOperand(3);
    for (unsigned k = 0; k < 3; k++) {
      st32(r, NVG_ICBG_GRID + 4 * k, B.CreateExtractElement(g, k)); st32(r, NVG_ICBG_TG + 4 * k, B.CreateExtractElement(t, k));
    }
    orFlags(r, keepState, NVG_ICBG_F_ARMED | (n.contains("_threads_") ? NVG_ICBG_F_THREADS : 0)); return nullptr;
  }
  if (n == "air.set_threadgroup_memory_length_compute_command") {   // (cmd, i, length, index)
    Value *r = rec(0); Value *ix = B.CreateZExtOrTrunc(ci->getArgOperand(3), X.i32());
    Value *ok = B.CreateICmpULT(ix, B.getInt32(NVG_ICBG_TGLEN_N));
    Value *p = B.CreateGEP(i8, at(r, NVG_ICBG_TGLEN), B.CreateZExt(B.CreateMul(B.CreateSelect(ok, ix, B.getInt32(0)), B.getInt32(4)), i64));
    Value *old = B.CreateAlignedLoad(X.i32(), p, Align(4));
    B.CreateAlignedStore(B.CreateSelect(ok, B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), old), p, Align(4));
    return nullptr;
  }
  if (n == "air.set_barrier_compute_command" || n == "air.set_barrier_render_command") { orFlags(rec(0), ~0u, NVG_ICBG_F_BARRIER); return nullptr; }
  if (n == "air.clear_barrier_compute_command" || n == "air.clear_barrier_render_command") { orFlags(rec(0), ~(unsigned)NVG_ICBG_F_BARRIER, 0); return nullptr; }
  fail("intrinsic", "AIR intrinsic not supported yet: " + n.str() + " (GPU-encoded indirect command buffers)");
  return nullptr;
}
Value *Lower::pack(CallInst *ci, StringRef name) {
  bool pk = name.starts_with("air.pack.");
  StringRef f = name.drop_front(pk ? 9 : 11);
  Value *x = ci->getArgOperand(0); Type *rt = ci->getType();
  auto fconst = [&](double d) { return ConstantFP::get(X.f32(), d); };
  auto clampf = [&](Value *v, double lo, double hi) {
    return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, v, fconst(lo)), fconst(hi));
  };
  struct Fmt { const char *name; unsigned n, bits; bool snorm; } fmts[] = {
      {"unorm4x8.", 4, 8, false}, {"snorm4x8.", 4, 8, true}, {"unorm2x16.", 2, 16, false}, {"snorm2x16.", 2, 16, true}};
  if (f.starts_with("half2x16.")) {
    if (pk) {
      Value *v = x->getType()->getScalarType()->isHalfTy() ? x : B.CreateFPTrunc(x, FixedVectorType::get(B.getHalfTy(), 2));
      return B.CreateBitCast(v, X.i32());
    }
    Value *h = B.CreateBitCast(B.CreateZExtOrTrunc(x, X.i32()), FixedVectorType::get(B.getHalfTy(), 2));
    return rt->getScalarType()->isHalfTy() ? h : B.CreateFPExt(h, rt);
  }
  if (f.starts_with("unorm.rgb565.")) {
    static const unsigned shift[3] = {0, 5, 11}, mask[3] = {31, 63, 31};
    if (pk) {
      Value *acc = nullptr;
      for (unsigned k = 0; k < 3; ++k) {
        Value *c = B.CreateExtractElement(x, k);
        if (!c->getType()->isFloatTy()) c = B.CreateFPExt(c, X.f32());
        c = B.CreateUnaryIntrinsic(Intrinsic::rint, B.CreateFMul(clampf(c, 0, 1), fconst(mask[k])));
        Value *u = B.CreateShl(B.CreateFPToUI(c, X.i32()), shift[k]);
        acc = acc ? B.CreateOr(acc, u) : u;
      }
      return B.CreateTrunc(acc, rt);
    }
    Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 3));
    for (unsigned k = 0; k < 3; ++k) {
      Value *c = B.CreateUIToFP(B.CreateAnd(B.CreateLShr(w, shift[k]), mask[k]), X.f32());
      r = B.CreateInsertElement(r, B.CreateFDiv(c, fconst(mask[k])), k);
    }
    return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
  }
  // MTLPixelFormatRGB10A2Unorm's word: r bits 0..9, g 10..19, b 20..29, a 30..31
  if (f.starts_with("unorm.rgb10a2.") || f.starts_with("unorm10a2.")) {
    static const unsigned shift[4] = {0, 10, 20, 30}, mask[4] = {1023, 1023, 1023, 3};
    if (pk) {
      Value *acc = nullptr;
      for (unsigned k = 0; k < 4; ++k) {
        Value *c = B.CreateExtractElement(x, k);
        if (!c->getType()->isFloatTy()) c = B.CreateFPExt(c, X.f32());
        c = B.CreateUnaryIntrinsic(Intrinsic::rint, B.CreateFMul(clampf(c, 0, 1), fconst(mask[k])));
        Value *u = B.CreateShl(B.CreateFPToUI(c, X.i32()), shift[k]);
        acc = acc ? B.CreateOr(acc, u) : u;
      }
      return B.CreateZExtOrTrunc(acc, rt);
    }
    Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 4));
    for (unsigned k = 0; k < 4; ++k) {
      Value *c = B.CreateUIToFP(B.CreateAnd(B.CreateLShr(w, shift[k]), mask[k]), X.f32());
      r = B.CreateInsertElement(r, B.CreateFDiv(c, fconst(mask[k])), k);
    }
    return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
  }
  // MTLPixelFormatRG11B10Float: r bits 0..10 and g 11..21 (5-bit exponent, 6-bit mantissa), b 22..31 (5 / 5), no
  // sign: each is a half with its low mantissa bits zero, so the exact value is that half
  if (!pk && (f.starts_with("unorm.rg11b10f.") || f.starts_with("rg11b10f."))) {
    static const unsigned shift[3] = {0, 11, 22}, mask[3] = {0x7ff, 0x7ff, 0x3ff}, up[3] = {4, 4, 5};
    Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 3));
    for (unsigned k = 0; k < 3; ++k) {
      Value *h = B.CreateShl(B.CreateAnd(B.CreateLShr(w, shift[k]), mask[k]), up[k]);
      r = B.CreateInsertElement(r, B.CreateFPExt(B.CreateBitCast(B.CreateTrunc(h, B.getInt16Ty()), B.getHalfTy()), X.f32()), k);
    }
    return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
  }
  // MTLPixelFormatRGB9E5Float: mantissas r bits 0..8, g 9..17, b 18..26, shared exponent 27..31 (bias 15), no
  // implicit one: m * 2^(e - 24), exact in a float (2^(e - 24) is the normal float with exponent field e + 103)
  if (!pk && (f.starts_with("unorm.rgb9e5.") || f.starts_with("rgb9e5."))) {
    Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 3));
    Value *e = B.CreateBitCast(B.CreateShl(B.CreateAdd(B.CreateLShr(w, 27), B.getInt32(103)), 23), X.f32());
    for (unsigned k = 0; k < 3; ++k)
      r = B.CreateInsertElement(r, B.CreateFMul(B.CreateUIToFP(B.CreateAnd(B.CreateLShr(w, 9 * k), 511), X.f32()), e), k);
    return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
  }
  for (auto &m : fmts) {
    if (!f.starts_with(m.name)) continue;
    double scale = m.snorm ? (1u << (m.bits - 1)) - 1 : (1u << m.bits) - 1;
    unsigned fieldMask = (1u << m.bits) - 1;
    if (pk) {
      Value *acc = nullptr;
      for (unsigned k = 0; k < m.n; ++k) {
        Value *c = B.CreateExtractElement(x, k);
        if (!c->getType()->isFloatTy()) c = B.CreateFPExt(c, X.f32());
        c = B.CreateUnaryIntrinsic(Intrinsic::rint, B.CreateFMul(clampf(c, m.snorm ? -1 : 0, 1), fconst(scale)));
        Value *u = B.CreateAnd(m.snorm ? B.CreateFPToSI(c, X.i32()) : B.CreateFPToUI(c, X.i32()), fieldMask);
        if (k) u = B.CreateShl(u, k * m.bits);
        acc = acc ? B.CreateOr(acc, u) : u;
      }
      return B.CreateZExtOrTrunc(acc, rt);
    }
    Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), m.n));
    for (unsigned k = 0; k < m.n; ++k) {
      Value *field = B.CreateTrunc(B.CreateLShr(w, k * m.bits), IntegerType::get(X.C, m.bits));
      Value *c = m.snorm ? B.CreateSIToFP(field, X.f32()) : B.CreateUIToFP(field, X.f32());
      c = B.CreateFDiv(c, fconst(scale));
      if (m.snorm) c = B.CreateBinaryIntrinsic(Intrinsic::maxnum, c, fconst(-1));
      r = B.CreateInsertElement(r, c, k);
    }
    return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
  }
  fail("intrinsic", "AIR intrinsic not supported yet: " + name);
}

// Metal's mesh output calls (arguments: the mesh, then as below), as NVIDIA's lowering writes the same outputs:
//   set_position_mesh(m, vertex, v)            write.attribute(0, slot 0, 0, vertex, 0, v)
//   set_vertex_data_mesh(m, member, vertex, v) the member's slot (19 + location), per vertex
//   set_primitive_data_mesh(m, member, prim, v) the member's slot, per primitive
//   set_render_target_array_index_mesh(m, prim, v)  slot 4 (Layer), per primitive
//   set_viewport_array_index_mesh(m, prim, v)  slot 5 (ViewportIndex), per primitive
//   set_primitive_id_mesh(m, prim, v)          slot 2 (PrimitiveID), per primitive (pb35 cprim)
//   set_clip_distance_mesh(m, i, vertex, v)    write.attribute.f32 at slot 8 + i, per vertex (pb35 cclip: clip
//                                              distance i is slot 8 + i, component 0); i must be a constant
//   set_index_mesh(m, i, v)                    write.mesh.index.i8(4 + i, v): Metal's flat index is NVIDIA's,
//                                              k * primitive + corner for k = 1, 2, 3 (p/l/a.mesh)
//   set_primitive_count_mesh(m, n)             write.mesh.index.i32(0, n), from the calling thread (NVIDIA's
//                                              SetMeshOutputsEXT writes it from thread 0, as all threads call it;
//                                              Metal lets any one thread call it)
void Lower::mesh(CallInst *ci, StringRef n) {
  if (X.stage != "mesh") fail("intrinsic", n.str() + " outside a mesh function");
  auto to32 = [&](Value *v) -> Value * {
    Type *et = v->getType()->getScalarType();
    if (et->isFloatTy() || et->isIntegerTy(32)) return v;
    unsigned k = v->getType()->isVectorTy() ? cast<FixedVectorType>(v->getType())->getNumElements() : 1;
    Type *t = et->isFloatingPointTy() ? X.f32() : X.i32(); if (k > 1) t = FixedVectorType::get(t, k);
    return et->isFloatingPointTy() ? B.CreateFPExt(v, t) : B.CreateZExt(v, t);
  };
  auto member = [&](std::map<unsigned, unsigned> &m) {
    auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(1));
    if (!c || !m.count((unsigned)c->getZExtValue())) fail("intrinsic", n.str() + " of a member the mesh type does not declare");
    return m[(unsigned)c->getZExtValue()];
  };
  if (n == "air.set_position_mesh") X.writeAttrAt(ci->getArgOperand(2), 0, ci->getArgOperand(1));
  else if (n.starts_with("air.set_vertex_data_mesh.")) X.writeAttrAt(to32(ci->getArgOperand(3)), member(X.meshVtxSlot), ci->getArgOperand(2));
  else if (n.starts_with("air.set_primitive_data_mesh.")) X.writeAttrAt(to32(ci->getArgOperand(3)), member(X.meshPrimSlot), ci->getArgOperand(2));
  else if (n.starts_with("air.set_render_target_array_index_mesh."))
    X.writeAttrAt(B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), 4, ci->getArgOperand(1));
  else if (n.starts_with("air.set_viewport_array_index_mesh.")) {   // slot 5 (ViewportIndex), per primitive, as the Layer above
    X.viewportIndex = true;
    X.writeAttrAt(B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), 5, ci->getArgOperand(1));
  }
  else if (n == "air.set_primitive_id_mesh")
    X.writeAttrAt(B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), 2, ci->getArgOperand(1));
  else if (n == "air.set_clip_distance_mesh") {
    auto *i = dyn_cast<ConstantInt>(ci->getArgOperand(1));
    if (!i || i->getZExtValue() >= X.meshClip) fail("intrinsic", "set_clip_distance_mesh of an index that is not a constant below the declared array size");
    X.writeAttrAt(to32(ci->getArgOperand(3)), 8 + (unsigned)i->getZExtValue(), ci->getArgOperand(2));
  }
  else if (n == "air.set_index_mesh") {
    Value *v = ci->getArgOperand(2);
    if (!v->getType()->isIntegerTy(8)) fail("intrinsic", "set_index_mesh of a non-uchar index");
    B.CreateCall(X.decl("llvm.nvvm.write.mesh.index.i8", B.getVoidTy(), {X.i32(), B.getInt8Ty()}),
                 {B.CreateAdd(ci->getArgOperand(1), B.getInt32(4)), v});
  } else if (n == "air.set_primitive_count_mesh")
    B.CreateCall(X.decl("llvm.nvvm.write.mesh.index.i32", B.getVoidTy(), {X.i32(), X.i32()}), {B.getInt32(0), ci->getArgOperand(1)});
  else fail("intrinsic", "mesh call not translated yet: " + n.str());
}

}  // namespace a2n
