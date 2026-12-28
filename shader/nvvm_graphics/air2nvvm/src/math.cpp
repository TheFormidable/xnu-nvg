#include "common.h"
#include "../mathlib/curve_rt_bc.inc"
#include "../mathlib/motion_rt_bc.inc"
#include "../mathlib/metal_math_bc.inc"

namespace a2n {

// ---- math helpers (expansions written here; NVIDIA's own lowering expands GLSL ext-insts the same way) ----
Value *mapScalar(IRBuilder<> &B, Value *v, const std::function<Value *(Value *)> &f) {
  auto *vt = dyn_cast<FixedVectorType>(v->getType());
  if (!vt) return f(v);
  Value *r = UndefValue::get(vt);
  for (unsigned i = 0; i < vt->getNumElements(); ++i) r = B.CreateInsertElement(r, f(B.CreateExtractElement(v, i)), i);
  return r;
}

Value *mapScalar2(IRBuilder<> &B, Value *a, Value *b, const std::function<Value *(Value *, Value *)> &f) {
  auto *vt = dyn_cast<FixedVectorType>(a->getType());
  if (!vt) return f(a, b);
  Value *r = UndefValue::get(vt);
  for (unsigned i = 0; i < vt->getNumElements(); ++i)
    r = B.CreateInsertElement(r, f(B.CreateExtractElement(a, i), B.CreateExtractElement(b, i)), i);
  return r;
}

Value *cf(IRBuilder<> &B, Type *t, double v) { return ConstantFP::get(t, v); }
// atan on [-inf, inf]: reduce to [0,1] by 1/x, minimax odd polynomial (|err| < 1e-5)
Value *atanS(IRBuilder<> &B, Value *x) {
  Type *t = x->getType();
  Value *ax = B.CreateUnaryIntrinsic(Intrinsic::fabs, x);
  Value *inv = B.CreateFCmpOGT(ax, cf(B, t, 1.0));
  Value *z = B.CreateSelect(inv, B.CreateFDiv(cf(B, t, 1.0), ax), ax);
  Value *z2 = B.CreateFMul(z, z);
  static const double c[] = {-0.0117212, 0.05265332, -0.11643287, 0.19354346, -0.33262347, 0.99997726};
  Value *p = cf(B, t, c[0]);
  for (int i = 1; i < 6; ++i) p = B.CreateFAdd(B.CreateFMul(p, z2), cf(B, t, c[i]));
  Value *r = B.CreateFMul(p, z);
  r = B.CreateSelect(inv, B.CreateFSub(cf(B, t, M_PI_2), r), r);
  return B.CreateBinaryIntrinsic(Intrinsic::copysign, r, x);
}

Value *atan2S(IRBuilder<> &B, Value *y, Value *x) {
  Type *t = y->getType();
  Value *r = atanS(B, B.CreateFDiv(y, x));
  Value *neg = B.CreateFCmpOLT(x, cf(B, t, 0.0));
  Value *adj = B.CreateBinaryIntrinsic(Intrinsic::copysign, cf(B, t, M_PI), y);
  r = B.CreateSelect(neg, B.CreateFAdd(r, adj), r);
  Value *x0 = B.CreateFCmpOEQ(x, cf(B, t, 0.0));
  return B.CreateSelect(x0, B.CreateBinaryIntrinsic(Intrinsic::copysign, cf(B, t, M_PI_2), y), r);
}

Value *asinS(IRBuilder<> &B, Value *x) {  // atan2(x, sqrt(1 - x*x))
  Type *t = x->getType();
  return atan2S(B, x, B.CreateUnaryIntrinsic(Intrinsic::sqrt, B.CreateFSub(cf(B, t, 1.0), B.CreateFMul(x, x))));
}

Value *acosS(IRBuilder<> &B, Value *x) {
  Type *t = x->getType();
  return atan2S(B, B.CreateUnaryIntrinsic(Intrinsic::sqrt, B.CreateFSub(cf(B, t, 1.0), B.CreateFMul(x, x))), x);
}

// ---- Metal precision: calls into mathlib/metal_math.c ----
// __mm_<fn>(float...) per scalar element; half operands are widened to float and the float result rounded to half
// (cvtHalf: cvt.rn.f16.f32). The library's float results are within ~2.5 float ulp of the true value, which rounds to
// the half nearest to it except within 2^-13 half ulp of a midpoint: <= 0.5001 half ulp, checked exhaustively by
// test_math half; sqrt and div round twice innocuously (24 >= 2*11 + 2); rsqrt and fma have their own half entries.
// Returns nullptr for other element types (double), which keep the generic lowering.
Value *mmCall(Ctx &X, IRBuilder<> &B, const std::string &fn, ArrayRef<Value *> args) {
  Type *t = args[0]->getType(), *st = t->getScalarType();
  if (!st->isFloatTy() && !st->isHalfTy()) return nullptr;
  auto *vt = dyn_cast<FixedVectorType>(t);
  unsigned n = vt ? vt->getNumElements() : 1;
  std::vector<Type *> ft(args.size(), B.getFloatTy());
  FunctionCallee f = X.decl("__mm_" + fn, B.getFloatTy(), ft, true);
  Value *r = vt ? (Value *)UndefValue::get(t) : nullptr;
  for (unsigned i = 0; i < n; ++i) {
    std::vector<Value *> as;
    for (Value *a : args) {
      Value *e = a->getType()->isVectorTy() ? B.CreateExtractElement(a, i) : a;
      as.push_back(e->getType()->isHalfTy() ? B.CreateFPExt(e, B.getFloatTy()) : e);
    }
    Value *y = B.CreateCall(f, as);
    if (st->isHalfTy()) y = B.CreateFPTrunc(y, st);
    r = vt ? B.CreateInsertElement(r, y, i) : y;
  }
  return r;
}

// pow(x, n) for a constant integer n in [2, 16] (MetalTest: 3, 7): the binary powering chain, at most (n - 1)/2 ulp to
// first order against pow's 16 (table 8.1), with pow's IEEE results for 0, inf, NaN and negative x (n's parity
// gives the sign); a handful of FMULs instead of log2/exp2 in double-float. Float only (half has no pow bound).
Value *powConstInt(IRBuilder<> &B, Value *x, Value *y) {
  if (!x->getType()->getScalarType()->isFloatTy()) return nullptr;
  auto *c = dyn_cast<Constant>(y);
  if (!c) return nullptr;
  auto *cf = dyn_cast_or_null<ConstantFP>(c->getType()->isVectorTy() ? c->getSplatValue() : c);
  if (!cf) return nullptr;
  APSInt iv(32, false);
  bool exact = false;
  if (cf->getValueAPF().convertToInteger(iv, APFloat::rmTowardZero, &exact) != APFloat::opOK || !exact) return nullptr;
  int64_t n = iv.getExtValue();
  if (n < 2 || n > 16) return nullptr;
  Value *r = nullptr, *p = x;
  for (; n; n >>= 1) {
    if (n & 1) r = r ? B.CreateFMul(r, p) : p;
    if (n > 1) p = B.CreateFMul(p, p);
  }
  return r;
}

// Metal's precise division is correctly rounded (8.4 table 8.1; half table 8.3); NVIDIA's compiler lowers fdiv to
// MUFU.RCP + FMUL and refuses llvm.nvvm.div.rn. A plain fdiv (AIR writes `fdiv fast` / arcp under fast math) becomes
// __mm_div_p, or __mm_recip_p for 1/x; a divisor that is a power of two becomes the exact multiplication. Runs on the
// shader's own divisions only, before the air.* lowering (whose helper formulas keep MUFU).
void preciseDiv(Ctx &X, Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *d = dyn_cast<BinaryOperator>(&I);
    if (!d || d->getOpcode() != Instruction::FDiv) continue;
    if (d->hasAllowReciprocal() || d->hasApproxFunc()) continue;
    Type *st = d->getType()->getScalarType();
    if (!st->isFloatTy() && !st->isHalfTy()) continue;
    IRBuilder<> B(d);
    Value *num = d->getOperand(0), *den = d->getOperand(1), *r = nullptr;
    if (auto *c = dyn_cast_or_null<ConstantFP>(isa<Constant>(den) ? cast<Constant>(den)->getSplatValue() : nullptr)) {
      APFloat inv(1.0); bool lost = false;
      inv.convert(c->getValueAPF().getSemantics(), APFloat::rmNearestTiesToEven, &lost);
      if (c->getValueAPF().isFiniteNonZero() && inv.divide(c->getValueAPF(), APFloat::rmNearestTiesToEven) == APFloat::opOK &&
          inv.isNormal())  // exact reciprocal: a power of two
        r = B.CreateFMul(num, ConstantFP::get(d->getType(), inv));
    }
    if (!r) {
      auto *one = dyn_cast_or_null<ConstantFP>(isa<Constant>(num) ? cast<Constant>(num)->getSplatValue() : nullptr);
      r = one && one->isExactlyValue(1.0) ? mmCall(X, B, "recip_p", {den}) : mmCall(X, B, "div_p", {num, den});
    }
    d->replaceAllUsesWith(r);
    d->eraseFromParent();
  }
}

// Links the __mm_* functions the shader calls from the embedded library and inlines them into the entry. The library's
// approximation hooks become the intrinsics NVIDIA's graphics compiler lowers (MUFU.RCP/RSQ/EX2/LG2, .ftz) and its
// rounding-to-half hook fptrunc + fpext (cvtHalf then keeps the rounding); llvm.is.fpclass and llvm.fshl, which clang
// 18 writes and NVIDIA's NVVM reader predates, are expanded to integer code.
void expandForNvvm(Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *ii = dyn_cast<IntrinsicInst>(&I);
    if (!ii) continue;
    IRBuilder<> B(ii);
    Value *r = nullptr;
    if (ii->getIntrinsicID() == Intrinsic::is_fpclass && ii->getArgOperand(0)->getType()->isFloatTy()) {
      unsigned m = cast<ConstantInt>(ii->getArgOperand(1))->getZExtValue();
      Value *b = B.CreateBitCast(ii->getArgOperand(0), B.getInt32Ty());
      Value *a = B.CreateAnd(b, 0x7fffffffu), *neg = B.CreateICmpSLT(b, B.getInt32(0));
      Value *cls[5] = {
        B.CreateICmpUGT(a, B.getInt32(0x7f800000)),                                          // nan
        B.CreateICmpEQ(a, B.getInt32(0x7f800000)),                                           // inf
        B.CreateICmpULT(B.CreateSub(a, B.getInt32(0x00800000)), B.getInt32(0x7f000000)),    // normal
        B.CreateICmpULT(B.CreateSub(a, B.getInt32(1)), B.getInt32(0x007fffff)),             // subnormal
        B.CreateICmpEQ(a, B.getInt32(0))};                                                   // zero
      Value *qn = B.CreateICmpUGE(a, B.getInt32(0x7fc00000));
      r = B.getFalse();
      if (m & 1) r = B.CreateOr(r, B.CreateAnd(cls[0], B.CreateNot(qn)));
      if (m & 2) r = B.CreateOr(r, B.CreateAnd(cls[0], qn));
      // fcNegInf 4, NegNormal 8, NegSubnormal 16, NegZero 32 / PosZero 64, PosSubnormal 128, PosNormal 256, PosInf 512
      const unsigned negBit[4] = {4, 8, 16, 32}, posBit[4] = {512, 256, 128, 64};
      for (int k = 0; k < 4; ++k) {
        bool n = m & negBit[k], p = m & posBit[k];
        if (n && p) r = B.CreateOr(r, cls[k + 1]);
        else if (n) r = B.CreateOr(r, B.CreateAnd(cls[k + 1], neg));
        else if (p) r = B.CreateOr(r, B.CreateAnd(cls[k + 1], B.CreateNot(neg)));
      }
    } else if (ii->getIntrinsicID() == Intrinsic::fshl && ii->getType()->isIntegerTy(32)) {
      Value *s = B.CreateAnd(ii->getArgOperand(2), 31u);
      Value *hi = B.CreateShl(ii->getArgOperand(0), s);
      Value *lo = B.CreateLShr(ii->getArgOperand(1), B.CreateAnd(B.CreateSub(B.getInt32(32), s), 31u));
      r = B.CreateSelect(B.CreateICmpEQ(s, B.getInt32(0)), ii->getArgOperand(0), B.CreateOr(hi, lo));
    } else if (ii->getIntrinsicID() == Intrinsic::is_fpclass || ii->getIntrinsicID() == Intrinsic::fshl ||
               ii->getIntrinsicID() == Intrinsic::fshr) {
      fail("legalization", "metal_math: unexpanded " + ii->getCalledFunction()->getName());
    }
    if (r) { ii->replaceAllUsesWith(r); ii->eraseFromParent(); }
  }
}

// Before the library is inlined: a call to __mm_<fn> whose operands equal those of a dominating call of the same
// function is that call (they are pure); sin_p and cos_p of the same operand, one dominating the other, become one
// sincos_p (one argument reduction, both polynomials). Operands compare through the per-element extractelement and
// half-to-float fpext that mmCall writes.
void fuseMathCalls(Ctx &X, Function *F) {
  auto key = [](Value *v) -> std::pair<Value *, int64_t> {
    if (auto *e = dyn_cast<ExtractElementInst>(v))
      if (auto *ci = dyn_cast<ConstantInt>(e->getIndexOperand())) return {e->getVectorOperand(), ci->getSExtValue()};
    if (auto *x = dyn_cast<FPExtInst>(v)) return {x->getOperand(0), -2};
    return {v, -1};
  };
  DominatorTree DT(*F);
  std::vector<CallInst *> calls;
  for (Instruction &I : instructions(F))
    if (auto *ci = dyn_cast<CallInst>(&I))
      if (Function *f = ci->getCalledFunction(); f && f->getName().starts_with("__mm_")) calls.push_back(ci);
  std::set<CallInst *> gone;
  // the pairs compared: every pair (in program order, operands read as they are at that moment, so a duplicate found
  // makes its users' operands equal too); past 2048 calls (a large ML kernel: n^2 pairs, seconds) only the pairs of
  // one function with the same operands at the start, which finds the same duplicates but those such a replacement
  // makes. Below the bound the result is the one every validated shader was compiled with.
  bool big = calls.size() > 2048;
  using Key = std::pair<Function *, std::vector<std::pair<Value *, int64_t>>>;
  std::map<Key, std::vector<CallInst *>> groups;
  auto keyOf = [&](CallInst *c) {
    Key k{c->getCalledFunction(), {}};
    for (unsigned i = 0; i < c->arg_size(); ++i) k.second.push_back(key(c->getArgOperand(i)));
    return k;
  };
  if (big) for (CallInst *c : calls) groups[keyOf(c)].push_back(c);
  auto dups = [&](const std::vector<CallInst *> &cs) {
    for (size_t i = 0; i < cs.size(); ++i) {
      if (gone.count(cs[i])) continue;
      for (size_t j = 0; j < cs.size(); ++j) {
        CallInst *a = cs[i], *b = cs[j];
        if (i == j || gone.count(b) || a->getCalledFunction() != b->getCalledFunction() || !DT.dominates(a, b)) continue;
        bool same = true;
        for (unsigned k = 0; k < a->arg_size(); ++k) same &= key(a->getArgOperand(k)) == key(b->getArgOperand(k));
        if (!same) continue;
        b->replaceAllUsesWith(a); gone.insert(b);
      }
    }
  };
  // duplicates
  if (big) for (auto &kv : groups) dups(kv.second);
  else dups(calls);
  for (CallInst *c : gone) c->eraseFromParent();
  // sin/cos pairs
  std::vector<CallInst *> sins, coss;
  for (CallInst *c : calls) if (!gone.count(c)) {
    StringRef n = c->getCalledFunction()->getName();
    if (n == "__mm_sin_p") sins.push_back(c); else if (n == "__mm_cos_p") coss.push_back(c);
  }
  std::set<CallInst *> used;
  std::map<std::pair<Value *, int64_t>, std::vector<CallInst *>> cosOf;   // past the bound: the cos_p of each operand
  if (big) for (CallInst *cc : coss) cosOf[key(cc->getArgOperand(0))].push_back(cc);
  for (CallInst *sc : sins)
    for (CallInst *cc : big ? cosOf[key(sc->getArgOperand(0))] : coss) {
      if (used.count(cc) || key(sc->getArgOperand(0)) != key(cc->getArgOperand(0))) continue;
      CallInst *first = DT.dominates(sc, cc) ? sc : DT.dominates(cc, sc) ? cc : nullptr;
      if (!first) continue;
      IRBuilder<> B(first);
      auto *v2 = FixedVectorType::get(B.getFloatTy(), 2);
      Value *both = B.CreateCall(X.decl("__mm_sincos_p", v2, {B.getFloatTy()}, true), {first->getArgOperand(0)});
      Value *sv = B.CreateExtractElement(both, uint64_t(0)), *cv = B.CreateExtractElement(both, uint64_t(1));
      sc->replaceAllUsesWith(sv); cc->replaceAllUsesWith(cv);
      sc->eraseFromParent(); cc->eraseFromParent();
      used.insert(cc);
      break;
    }
}

// inlined into their callers: NVIDIA's compiler gives no NVuc with these functions left in the module
static void inlineRtHelpers(Module &M) {
  for (const char *n : {"__nvg_curve", "__nvg_motion", "__nvg_minstance", "__nvg_prim_data"}) {
    Function *def = M.getFunction(n);
    if (!def || def->isDeclaration()) continue;
    SmallVector<CallInst *, 4> calls;
    for (User *u : def->users())
      if (auto *ci = dyn_cast<CallInst>(u)) calls.push_back(ci);
    for (CallInst *ci : calls) {
      InlineFunctionInfo ifi;
      if (!InlineFunction(*ci, ifi).isSuccess()) fail("legalization", std::string("cannot inline ") + n);
    }
    def->eraseFromParent();
  }
}

static void linkHelper(Ctx &X, const char *name, const unsigned char *bc, size_t len) {
  Module &M = X.M;
  Function *d = M.getFunction(name);
  if (!d || !d->isDeclaration() || d->use_empty()) return;
  Expected<std::unique_ptr<Module>> lib = parseBitcodeFile(MemoryBufferRef(StringRef((const char *)bc, len), name), X.C);
  if (!lib) fail("legalization", std::string(name) + " bitcode: " + toString(lib.takeError()));
  Module &L = **lib;
  L.setDataLayout(M.getDataLayout()); L.setTargetTriple(M.getTargetTriple());
  for (Function &F : L) {
    for (const char *a : {"target-cpu", "target-features", "frame-pointer", "no-builtins", "stack-protector-buffer-size"}) F.removeFnAttr(a);
    F.removeFnAttr(Attribute::NoBuiltin);
  }
  if (Linker::linkModules(M, std::move(*lib), Linker::LinkOnlyNeeded)) fail("legalization", std::string(name) + ": link failed");
}
// the ray tracing helpers the lowering calls (curves, moving triangles), then everything of theirs inlined
void linkCurveLib(Ctx &X) {
  linkHelper(X, "__nvg_curve", kCurveBC, sizeof kCurveBC);
  // one link of motion_rt.c brings both of its entries (a second would define them twice)
  Function *mt = X.M.getFunction("__nvg_motion");
  linkHelper(X, mt && mt->isDeclaration() && !mt->use_empty() ? "__nvg_motion" : "__nvg_minstance", kMotionBC, sizeof kMotionBC);
  inlineRtHelpers(X.M);
}

void linkMathLib(Ctx &X, Function *entry) {
  Module &M = X.M;
  fuseMathCalls(X, entry);
  std::string used;
  for (Function &F : M)
    if (F.isDeclaration() && F.getName().starts_with("__mm_") && !F.use_empty())
      used += (used.empty() ? "" : " ") + F.getName().drop_front(5).str() + "x" + std::to_string(F.getNumUses());
  if (used.empty()) return;
  X.notes.push_back("metal_math: " + used);
  // lazily (PA9, 19-dic): only the functions the link needs are read from the library's bitcode, not all of it for every
  // shader that calls one; kMetalMathBC is static, so the buffer outlives the module
  Expected<std::unique_ptr<Module>> lib =
      getLazyBitcodeModule(MemoryBufferRef(StringRef((const char *)kMetalMathBC, sizeof kMetalMathBC), "metal_math"), X.C);
  if (!lib) fail("legalization", "metal_math bitcode: " + toString(lib.takeError()));
  Module &L = **lib;
  if (GlobalVariable *u = L.getGlobalVariable("llvm.compiler.used")) u->eraseFromParent();
  L.setDataLayout(M.getDataLayout()); L.setTargetTriple(M.getTargetTriple());
  for (Function &F : L) {
    for (const char *a : {"target-cpu", "target-features", "frame-pointer", "no-builtins", "stack-protector-buffer-size"}) F.removeFnAttr(a);
    F.removeFnAttr(Attribute::NoBuiltin);
  }
  if (Linker::linkModules(M, std::move(*lib), Linker::LinkOnlyNeeded)) fail("legalization", "metal_math: link failed");
  // approximation hooks -> NVIDIA's intrinsics; mm_half -> fptrunc + fpext
  auto hook = [&](const char *n, const char *nv) {
    Function *f = M.getFunction(n);
    if (!f) return;
    FunctionCallee c = X.decl(nv, X.f32(), {X.f32()}, true);
    for (User *u : make_early_inc_range(f->users())) {
      auto *ci = cast<CallInst>(u);
      IRBuilder<> B(ci);
      ci->replaceAllUsesWith(B.CreateCall(c, {ci->getArgOperand(0)}));
      ci->eraseFromParent();
    }
    f->eraseFromParent();
  };
  hook("mm_rcp", "llvm.nvvm.rcp.approx.ftz.f32");
  hook("mm_rsq", "llvm.nvvm.rsqrt.approx.ftz.f32");
  hook("mm_ex2", "llvm.nvvm.ex2.approx.ftz.f32");
  hook("mm_lg2", "llvm.nvvm.lg2.approx.ftz.f32");
  if (Function *h = M.getFunction("mm_half"); h && h->isDeclaration()) {
    IRBuilder<> B(BasicBlock::Create(X.C, "", h));
    B.CreateRet(B.CreateFPExt(B.CreateFPTrunc(h->getArg(0), B.getHalfTy()), B.getFloatTy()));
    h->setLinkage(GlobalValue::InternalLinkage);
  }
  for (bool again = true; again;) {
    again = false;
    std::vector<CallInst *> calls;
    for (Instruction &I : instructions(entry))
      if (auto *ci = dyn_cast<CallInst>(&I)) if (Function *f = ci->getCalledFunction(); f && !f->isDeclaration()) calls.push_back(ci);
    // inlining splits the call's block and moves what follows the call into the new block: in program order, n calls
    // in one block move O(n^2) instructions (a large ML kernel: 8000 library calls, 8 s). Past 1024 calls the last is
    // inlined first, so each split moves only the few instructions up to the next call; below, the order (and so the
    // names of the copies, and the bitcode of every validated shader) stays as it was
    if (calls.size() > 1024) std::reverse(calls.begin(), calls.end());
    for (CallInst *ci : calls) {
      InlineFunctionInfo ifi;
      if (!InlineFunction(*ci, ifi).isSuccess()) fail("legalization", "cannot inline " + ci->getCalledFunction()->getName());
      again = true;
    }
  }
  for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration()) F.dropAllReferences();
  for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration()) F.eraseFromParent();
  expandForNvvm(entry);
  for (Function &F : make_early_inc_range(M))
    if (F.isDeclaration() && F.use_empty() && (F.getName().starts_with("__mm_") || F.getName().starts_with("llvm.is.fpclass") || F.getName().starts_with("llvm.fshl")))
      F.eraseFromParent();
}

// float -> half: NVIDIA's NVVM optimizer folds fpext(fptrunc float to half) back to the float (MetalTest's
// half_conversion_math got -299.852753 for half(-299.852753) on the RTX 5050, window n8). The driver's own bitcode for
// the same SPIR-V converts with llvm.nvvm.cvt.f16.f32(i32 4, x) (n7g halfOracle), which keeps the rounding: use it.
void cvtHalf(Ctx &X, Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *t = dyn_cast<FPTruncInst>(&I);
    if (!t || !t->getType()->getScalarType()->isHalfTy() || !t->getSrcTy()->getScalarType()->isFloatTy()) continue;
    IRBuilder<> B(t);
    auto f = X.decl("llvm.nvvm.cvt.f16.f32", B.getHalfTy(), {B.getInt32Ty(), B.getFloatTy()}, true);
    Value *v = t->getOperand(0), *r;
    if (auto *vt = dyn_cast<FixedVectorType>(v->getType())) {
      r = UndefValue::get(t->getType());
      for (unsigned i = 0; i < vt->getNumElements(); ++i)
        r = B.CreateInsertElement(r, B.CreateCall(f, {B.getInt32(4), B.CreateExtractElement(v, i)}), i);
    } else {
      r = B.CreateCall(f, {B.getInt32(4), v});
    }
    t->replaceAllUsesWith(r);
    t->eraseFromParent();
  }
}

}  // namespace a2n
