#include "lower.h"

namespace a2n {
Value *Lower::shfl(const char *kind, Value *v, Value *lane, unsigned c) {
  // llvm.nvvm.shfl.<kind>.i32p(i32 v, i32 lane, i32 c) -> {i32, i1}; 32-bit values only, wider ones by halves
  Type *t = v->getType(); unsigned bits = t->getPrimitiveSizeInBits();
  if (auto *vt = dyn_cast<FixedVectorType>(t)) {
    Value *r = UndefValue::get(vt);
    for (unsigned i = 0; i < vt->getNumElements(); ++i) r = B.CreateInsertElement(r, shfl(kind, B.CreateExtractElement(v, i), lane, c), i);
    return r;
  }
  auto f = X.decl(std::string("llvm.nvvm.shfl.") + kind + ".i32p", StructType::get(X.C, {X.i32(), B.getInt1Ty()}), {X.i32(), X.i32(), X.i32()});
  auto one = [&](Value *w) { return B.CreateExtractValue(B.CreateCall(f, {w, lane, B.getInt32(c)}), 0); };
  if (bits == 64) {
    Value *w = B.CreateBitCast(v, FixedVectorType::get(X.i32(), 2));
    Value *lo = one(B.CreateExtractElement(w, uint64_t(0))), *hi = one(B.CreateExtractElement(w, 1));
    Value *r = B.CreateInsertElement(B.CreateInsertElement(UndefValue::get(w->getType()), lo, uint64_t(0)), hi, 1);
    return B.CreateBitCast(r, t);
  }
  if (bits > 32) fail("intrinsic", "SIMD shuffle of a value wider than 64 bits");
  Value *w = t->isIntegerTy(32) ? v : t->isFloatTy() ? B.CreateBitCast(v, X.i32()) : t->isHalfTy() ? B.CreateZExt(B.CreateBitCast(v, B.getInt16Ty()), X.i32()) : B.CreateZExtOrTrunc(v, X.i32());
  Value *r = one(w);
  if (t->isIntegerTy(32)) return r;
  if (t->isFloatTy()) return B.CreateBitCast(r, t);
  if (t->isHalfTy()) return B.CreateBitCast(B.CreateTrunc(r, B.getInt16Ty()), t);
  return B.CreateTrunc(r, t);
}
// llvm.agx2.{f16,f32}matmad{4x4,8x8}(a, b, c): the simdgroup's 4x4 or 8x8 c + a * b, two elements per lane (MPS's A14
// Winograd kernels, mediaanalysisd). Lane layout after metal2vulkan's translator (C) Anees Iqbal, LGPL-3.0-or-later:
// for step k a lane takes element k & 1 of the a held by lane (l & maskA) | ak and both elements of the b held by lane
// (l & maskB) | bk, inside its 32-lane group
Value *Lower::agxMatmad(CallInst *ci, StringRef n) {
  unsigned dim = n == "llvm.agx2.f16matmad4x4.v2f16" || n == "llvm.agx2.f32matmad4x4.v2f32" ? 4 :
                 n == "llvm.agx2.f16matmad8x8.v2f16" || n == "llvm.agx2.f32matmad8x8.v2f32" ? 8 : 0;
  auto *vt = dyn_cast<FixedVectorType>(ci->getType());
  if (!dim || X.stage != "kernel" || ci->arg_size() != 3 || !vt || vt->getNumElements() != 2)
    fail("unsupported", "Apple GPU intrinsic " + n.str());
  X.usesSubgroup = true;
  Value *lane = X.sreg(12), *r = ci->getArgOperand(2);
  Value *keyA = B.CreateAnd(lane, B.getInt32(dim == 4 ? 0x1e : 0x16));
  Value *keyB = B.CreateAnd(lane, B.getInt32(dim == 4 ? 0x19 : 0x09));
  Type *et = vt->getElementType();
  auto fma = X.decl(std::string("llvm.fma.") + (et->isHalfTy() ? "f16" : "f32"), et, {et, et, et});
  for (unsigned k = 0; k < dim; k++) {
    const unsigned ak = dim == 4 ? (k >> 1) & 1 : ((k & 4) << 1) | ((k >> 1) & 1);
    const unsigned bk = dim == 4 ? k << 1 : ((k & 3) << 1) | ((k & 4) << 2);
    Value *a = shfl("idx", B.CreateExtractElement(ci->getArgOperand(0), uint64_t(k & 1)), B.CreateOr(keyA, B.getInt32(ak)), 31);
    Value *b = shfl("idx", ci->getArgOperand(1), B.CreateOr(keyB, B.getInt32(bk)), 31);
    for (unsigned c = 0; c < 2; c++)
      r = B.CreateInsertElement(r, B.CreateCall(fma, {a, B.CreateExtractElement(b, uint64_t(c)), B.CreateExtractElement(r, uint64_t(c))}), uint64_t(c));
  }
  return r;
}
Value *Lower::ballot(Value *p) {
  auto f = X.decl("llvm.nvvm.vote", StructType::get(X.C, {X.i32(), B.getInt1Ty()}), {X.i32(), B.getInt1Ty()});
  return B.CreateExtractValue(B.CreateCall(f, {B.getInt32(3), p}), 0);
}
Value *Lower::vote(unsigned mode, Value *p) {
  auto f = X.decl("llvm.nvvm.vote", StructType::get(X.C, {X.i32(), B.getInt1Ty()}), {X.i32(), B.getInt1Ty()});
  return B.CreateExtractValue(B.CreateCall(f, {B.getInt32(mode), p}), 1);
}
Value *Lower::combine(StringRef op, Value *a, Value *b, bool sgn) {
  bool fp = a->getType()->getScalarType()->isFloatingPointTy();
  if (op == "sum") return fp ? B.CreateFAdd(a, b) : B.CreateAdd(a, b);
  if (op == "product") return fp ? B.CreateFMul(a, b) : B.CreateMul(a, b);
  if (op == "min") return fp ? B.CreateBinaryIntrinsic(Intrinsic::minnum, a, b) : B.CreateBinaryIntrinsic(sgn ? Intrinsic::smin : Intrinsic::umin, a, b);
  if (op == "max") return fp ? B.CreateBinaryIntrinsic(Intrinsic::maxnum, a, b) : B.CreateBinaryIntrinsic(sgn ? Intrinsic::smax : Intrinsic::umax, a, b);
  if (op == "and") return B.CreateAnd(a, b);
  if (op == "or") return B.CreateOr(a, b);
  if (op == "xor") return B.CreateXor(a, b);
  fail("intrinsic", "SIMD reduction " + op);
}
// reduction / scan over the active lanes of the SIMD group (or of a quad when width is 4): a loop over the lanes of the
// active mask, each value fetched with shfl.idx, so inactive lanes never contribute (Metal's semantics)
Value *Lower::reduce(StringRef op, Value *x, bool sgn, unsigned width, int scan /*0 none, 1 inclusive, 2 exclusive*/) {
  Function *F = B.GetInsertBlock()->getParent();
  Value *mask = ballot(B.getTrue());
  Value *lane = X.sreg(12);
  if (width == 4) {
    Value *quad = B.CreateAnd(lane, B.getInt32(~3u));
    mask = B.CreateAnd(B.CreateLShr(mask, quad), B.getInt32(0xf));
    mask = B.CreateShl(mask, quad);
  }
  BasicBlock *pre = B.GetInsertBlock();
  BasicBlock *loop = BasicBlock::Create(X.C, "simd.loop", F), *body = BasicBlock::Create(X.C, "simd.body", F),
             *done = BasicBlock::Create(X.C, "simd.done", F);
  // move what followed the insertion point into done
  Instruction *ip = &*B.GetInsertPoint();
  done->splice(done->end(), pre, ip->getIterator(), pre->end());
  for (BasicBlock *succ : successors(done)) for (PHINode &phi : succ->phis()) phi.replaceIncomingBlockWith(pre, done);
  // a whole-warp reduction of a 32-bit integer is one REDUX, as NVIDIA's own lowering does it (vote.ballot == all
  // lanes -> syncwarp + llvm.nvvm.redux(op)); opcodes checked with nvdisasm: 0 SUM, 1 SUM.S32, 2 MIN, 3 MIN.S32,
  // 4 MAX, 5 MAX.S32, 8 OR, 10 XOR (6/7 print as a bare REDUX and are left to the loop until confirmed)
  int rop = -1;
  if (scan == 0 && width == 32 && x->getType()->isIntegerTy(32)) {
    if (op == "sum") rop = 0; else if (op == "min") rop = sgn ? 3 : 2; else if (op == "max") rop = sgn ? 5 : 4;
    else if (op == "or") rop = 8; else if (op == "xor") rop = 10;
  }
  BasicBlock *fast = nullptr; Value *rfast = nullptr;
  B.SetInsertPoint(pre);
  if (rop >= 0) {
    fast = BasicBlock::Create(X.C, "simd.redux", F);
    // its own ballot: compared with the loop's mask, the two tests on one value become a switch, which NVIDIA's
    // compiler lowers to a BRX through a constant-bank jump table (NVuc sections 16 and 0x1210), which the driver's own
    // NVuc of this kernel does not have (build_payload requires the same sections)
    B.CreateCondBr(B.CreateICmpEQ(ballot(B.getTrue()), B.getInt32(-1)), fast, loop);
    B.SetInsertPoint(fast);
    auto sw = X.decl("llvm.nvvm.syncwarp", B.getVoidTy(), {X.i32(), X.i32()});
    cast<Function>(sw.getCallee())->addFnAttr(Attribute::Convergent);
    B.CreateCall(sw, {B.getInt32(0), mask});
    rfast = B.CreateCall(X.decl("llvm.nvvm.redux", X.i32(), {X.i32(), X.i32()}), {B.getInt32(rop), x});
    B.CreateBr(done);
  } else {
    B.CreateBr(loop);
  }
  B.SetInsertPoint(loop);
  PHINode *m = B.CreatePHI(X.i32(), 2), *acc = B.CreatePHI(x->getType(), 2), *have = B.CreatePHI(B.getInt1Ty(), 2);
  m->addIncoming(mask, pre); acc->addIncoming(UndefValue::get(x->getType()), pre); have->addIncoming(B.getFalse(), pre);
  B.CreateCondBr(B.CreateICmpEQ(m, B.getInt32(0)), done, body);
  B.SetInsertPoint(body);
  Value *j = B.CreateBinaryIntrinsic(Intrinsic::cttz, m, B.getTrue());
  Value *vj = shfl("idx", x, j, 31);
  Value *take = scan == 0 ? (Value *)B.getTrue() : scan == 1 ? B.CreateICmpULE(j, lane) : B.CreateICmpULT(j, lane);
  Value *nacc = B.CreateSelect(have, combine(op, acc, vj, sgn), vj);
  Value *acc2 = B.CreateSelect(take, nacc, acc), *have2 = B.CreateOr(have, take);
  Value *m2 = B.CreateAnd(m, B.CreateSub(m, B.getInt32(1)));
  m->addIncoming(m2, body); acc->addIncoming(acc2, body); have->addIncoming(have2, body);
  B.CreateBr(loop);
  B.SetInsertPoint(done, done->begin());
  Value *r = acc;
  if (fast) {
    PHINode *j = B.CreatePHI(x->getType(), 2);
    j->addIncoming(rfast, fast); j->addIncoming(acc, loop);
    r = j;
  }
  if (scan == 2) {  // the first lane's exclusive scan is the identity
    bool fp = x->getType()->getScalarType()->isFloatingPointTy();
    Constant *id = op == "sum" || op == "or" || op == "xor" ? Constant::getNullValue(x->getType())
                   : op == "product" ? (fp ? ConstantFP::get(x->getType(), 1.0) : ConstantInt::get(x->getType(), 1)) : nullptr;
    if (!id) fail("intrinsic", "exclusive SIMD scan of " + op);
    r = B.CreateSelect(have, acc, id);
  }
  return r;
}
Value *Lower::simd(CallInst *ci, StringRef name) {
  X.usesSubgroup = true;
  auto arg = [&](unsigned i) { return ci->getArgOperand(i); };
  StringRef s = name.drop_front(4);  // simd_sum.u.i32 / quad_shuffle.u.i32
  bool quad = s.starts_with("quad_");
  StringRef op = s.drop_front(5).split('.').first;
  bool sgn = s.contains(".s.");
  unsigned c = quad ? 0x1c1f : 31, w = quad ? 4 : 32;
  auto lane16 = [&](Value *v) { return B.CreateZExtOrTrunc(v, X.i32()); };
  if (op == "shuffle") return quad ? shfl("idx", arg(0), lane16(arg(1)), c) : shfl("idx", arg(0), lane16(arg(1)), 31);
  if (op == "broadcast") return shfl("idx", arg(0), lane16(arg(1)), c);
  if (op == "shuffle_xor") return shfl("bfly", arg(0), lane16(arg(1)), c);
  if (op == "shuffle_up") return shfl("up", arg(0), lane16(arg(1)), quad ? 0x1c00 : 0);
  if (op == "shuffle_down") return shfl("down", arg(0), lane16(arg(1)), c);
  if (op == "shuffle_rotate_down" || op == "shuffle_rotate_up") {
    // the lane (i ± delta) mod w of this simdgroup (w = 32) or quad (w = 4)
    Value *lane = X.sreg(12), *d = B.CreateAnd(lane16(arg(1)), B.getInt32(w - 1));
    Value *in = B.CreateAnd(lane, B.getInt32(w - 1));
    Value *j = B.CreateAnd(op == "shuffle_rotate_down" ? B.CreateAdd(in, d) : B.CreateSub(in, d), B.getInt32(w - 1));
    return shfl("idx", arg(0), B.CreateOr(B.CreateAnd(lane, B.getInt32(~(w - 1))), j), 31);
  }
  if (op == "shuffle_and_fill_down" || op == "shuffle_and_fill_up") {
    // (data, filling, delta[, modulo]): the simdgroup (quad) in segments of `modulo` lanes (the whole group when
    // absent, 0 or wider); lane i of a segment takes data from lane i ± delta of its segment, or, past the segment's
    // end (down) or before its start (up), filling from the lane delta wraps to
    Value *lane = X.sreg(12), *d = lane16(arg(2));
    Value *m = ci->arg_size() > 3 ? lane16(arg(3)) : B.getInt32(w);
    m = B.CreateSelect(B.CreateOr(B.CreateICmpEQ(m, B.getInt32(0)), B.CreateICmpUGT(m, B.getInt32(w))), B.getInt32(w), m);
    Value *grp = B.CreateAnd(lane, B.getInt32(~(w - 1))), *in = B.CreateAnd(lane, B.getInt32(w - 1));
    Value *li = B.CreateURem(in, m), *seg = B.CreateAdd(grp, B.CreateSub(in, li));
    Value *own, *src;
    if (op == "shuffle_and_fill_down") {
      Value *j = B.CreateAdd(li, d);
      own = B.CreateICmpULT(j, m);
      src = B.CreateSelect(own, j, B.CreateSub(j, m));
    } else {
      own = B.CreateICmpUGE(li, d);
      src = B.CreateSelect(own, B.CreateSub(li, d), B.CreateSub(B.CreateAdd(li, m), d));
    }
    src = B.CreateAnd(B.CreateAdd(seg, src), B.getInt32(31));
    Value *a = shfl("idx", arg(0), src, 31), *f = shfl("idx", arg(1), src, 31);
    return B.CreateSelect(own, a, f);
  }
  if (op == "broadcast_first") {
    Value *first = B.CreateBinaryIntrinsic(Intrinsic::cttz, ballot(B.getTrue()), B.getTrue());
    return shfl("idx", arg(0), first, 31);
  }
  if (op == "ballot") {
    Value *b = ballot(arg(0));
    if (quad) b = B.CreateAnd(B.CreateLShr(b, B.CreateAnd(X.sreg(12), B.getInt32(~3u))), B.getInt32(0xf));
    return B.CreateZExt(b, ci->getType());
  }
  if ((op == "all" || op == "any") && quad) {
    // the lanes of this thread's quad in the warp ballot: any = some active lane of the quad has it, all = every
    // active lane of the quad has it (the active ones are the quad's lanes of ballot(true))
    auto q = [&](Value *p) { return B.CreateAnd(B.CreateLShr(ballot(p), B.CreateAnd(X.sreg(12), B.getInt32(~3u))), B.getInt32(0xf)); };
    Value *p = B.CreateICmpNE(B.CreateZExt(arg(0), X.i32()), B.getInt32(0));
    Value *r = op == "any" ? B.CreateICmpNE(q(p), B.getInt32(0)) : B.CreateICmpEQ(q(p), q(B.getTrue()));
    return B.CreateZExtOrTrunc(r, ci->getType());
  }
  if (op == "all") return vote(0, arg(0));
  if (op == "any") return vote(1, arg(0));
  if (op == "is_first") {
    Value *first = B.CreateBinaryIntrinsic(Intrinsic::cttz, ballot(B.getTrue()), B.getTrue());
    return B.CreateICmpEQ(X.sreg(12), first);
  }
  if (op == "active_threads_mask") return B.CreateZExt(ballot(B.getTrue()), ci->getType());
  if (op.starts_with("prefix_inclusive_")) return reduce(op.drop_front(17), arg(0), sgn, w, 1);
  if (op.starts_with("prefix_exclusive_")) return reduce(op.drop_front(17), arg(0), sgn, w, 2);
  if (op == "sum" || op == "product" || op == "min" || op == "max" || op == "and" || op == "or" || op == "xor")
    return reduce(op, arg(0), sgn, w, 0);
  fail("intrinsic", name);
}

}  // namespace a2n
