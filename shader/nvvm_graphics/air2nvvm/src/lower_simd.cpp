// air.simd_* and air.quad_* (docs/reescritura/lower_simd.md) on NVIDIA's warp intrinsics: a SIMD group is the warp of
// 32 lanes, a quad group four consecutive lanes of it.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 TheFormidable
#include "lower.h"

namespace a2n {
namespace {

constexpr unsigned kWarp = 32, kVoteAll = 0, kVoteAny = 1, kVoteBallot = 3, kLaneRegister = 12;
// shfl's last operand: how far a lane may reach
constexpr unsigned kShflWarp = 31, kShflQuad = 0x1c1f, kShflUpWarp = 0, kShflUpQuad = 0x1c00;

// llvm.nvvm.redux's operation, for the reductions of a whole warp of i32 that use it (-1: none)
int reduxKind(StringRef op, bool sgn) {
  if (op == "sum") return 0;
  if (op == "min") return sgn ? 3 : 2;
  if (op == "max") return sgn ? 5 : 4;
  if (op == "or") return 8;
  if (op == "xor") return 10;
  return -1;
}

}  // namespace

Value *Lower::vote(unsigned mode, Value *p) {
  X.usesSubgroup = true;
  auto *both = StructType::get(X.C, {X.i32(), B.getInt1Ty()});
  Value *r = B.CreateCall(X.decl("llvm.nvvm.vote", both, {X.i32(), B.getInt1Ty()}), {B.getInt32(mode), p});
  return B.CreateExtractValue(r, mode == kVoteBallot ? 0 : 1);
}

Value *Lower::ballot(Value *p) { return vote(kVoteBallot, p); }

// Apple's simdgroup matrix multiply-add, llvm.agx2.<t>matmad<n>x<n>(a, b, c) = a * b + c, on n x n matrices held two
// elements to a lane. Element (row, col) is component col & 1 of the lane whose bits are, from bit 0:
// col bit 1, row bit 0, row bit 1, col bit 2, row bit 2. (A warp holds four independent 4 x 4 matrices.)
Value *Lower::agxMatmad(CallInst *ci, StringRef name) {
  const bool half = name.starts_with("llvm.agx2.f16matmad");
  StringRef rest = name;
  unsigned n = 0;
  if (rest.consume_front(half ? "llvm.agx2.f16matmad" : "llvm.agx2.f32matmad"))
    n = rest.starts_with("4x4.") ? 4 : rest.starts_with("8x8.") ? 8 : 0;
  auto *pair = FixedVectorType::get(half ? B.getHalfTy() : B.getFloatTy(), 2);
  if (!n || ci->arg_size() != 3 || ci->getType() != pair) fail("unsupported", "Apple GPU intrinsic " + name);
  X.usesSubgroup = true;

  // the lane bits that say a column's and a row's place
  auto columnBits = [](unsigned col) { return ((col >> 1) & 1) | ((col >> 2) << 3); };
  auto rowBits = [](unsigned row) { return ((row & 3) << 1) | ((row >> 2) << 4); };
  const unsigned columns = columnBits(n - 1), rows = rowBits(n - 1);

  Value *a = ci->getArgOperand(0), *b = ci->getArgOperand(1), *sum = ci->getArgOperand(2);
  Value *lane = X.sreg(kLaneRegister);
  Value *myRow = B.CreateAnd(lane, B.getInt32(31 & ~columns)), *myColumn = B.CreateAnd(lane, B.getInt32(31 & ~rows));
  for (unsigned k = 0; k < n; ++k) {
    Value *fromA = B.CreateOr(myRow, B.getInt32(columnBits(k)));
    Value *ak = shfl("idx", B.CreateExtractElement(a, uint64_t(k & 1)), fromA, kShflWarp);   // a[my row][k]
    Value *bk = shfl("idx", b, B.CreateOr(myColumn, B.getInt32(rowBits(k))), kShflWarp);     // b[k][my columns]
    for (uint64_t j = 0; j < 2; ++j) {
      Value *term = B.CreateIntrinsic(Intrinsic::fma, {pair->getElementType()},
                                      {ak, B.CreateExtractElement(bk, j), B.CreateExtractElement(sum, j)});
      sum = B.CreateInsertElement(sum, term, j);
    }
  }
  return sum;
}

// The value v holds in another lane. shfl moves 32 bits: narrower values are widened, wider ones and vectors go in parts.
Value *Lower::shfl(const char *kind, Value *v, Value *lane, unsigned c) {
  X.usesSubgroup = true;
  Type *type = v->getType();
  if (auto *vec = dyn_cast<FixedVectorType>(type)) {
    Value *r = UndefValue::get(type);
    for (unsigned i = 0; i < vec->getNumElements(); ++i)
      r = B.CreateInsertElement(r, shfl(kind, B.CreateExtractElement(v, uint64_t(i)), lane, c), uint64_t(i));
    return r;
  }
  const unsigned bits = type->getPrimitiveSizeInBits();
  if (bits == 64) {
    Value *halves = shfl(kind, B.CreateBitCast(v, FixedVectorType::get(X.i32(), 2)), lane, c);
    return B.CreateBitCast(halves, type);
  }
  if (!bits || bits > 32) fail("intrinsic", "SIMD value of an unsupported type");
  Type *raw = B.getIntNTy(bits);
  auto *both = StructType::get(X.C, {X.i32(), B.getInt1Ty()});
  auto f = X.decl(std::string("llvm.nvvm.shfl.") + kind + ".i32p", both, {X.i32(), X.i32(), X.i32()});
  Value *word = B.CreateZExt(B.CreateBitCast(v, raw), X.i32());
  Value *r = B.CreateExtractValue(B.CreateCall(f, {word, lane, B.getInt32(c)}), 0);
  return B.CreateBitCast(B.CreateTrunc(r, raw), type);
}

Value *Lower::combine(StringRef op, Value *a, Value *b, bool sgn) {
  const bool real = a->getType()->isFPOrFPVectorTy();
  if (op == "sum") return real ? B.CreateFAdd(a, b) : B.CreateAdd(a, b);
  if (op == "product") return real ? B.CreateFMul(a, b) : B.CreateMul(a, b);
  if (op == "max") return B.CreateBinaryIntrinsic(real ? Intrinsic::maxnum : sgn ? Intrinsic::smax : Intrinsic::umax, a, b);
  if (op == "min") return B.CreateBinaryIntrinsic(real ? Intrinsic::minnum : sgn ? Intrinsic::smin : Intrinsic::umin, a, b);
  if (!real && op == "and") return B.CreateAnd(a, b);
  if (!real && op == "or") return B.CreateOr(a, b);
  if (!real && op == "xor") return B.CreateXor(a, b);
  fail("intrinsic", "SIMD reduction " + op + " of this type");
}

// Reduction (scan 0) or prefix (1 inclusive, 2 exclusive) over the active lanes of the group of `width` lanes: a loop
// that reads them one by one, in lane order. A whole warp of i32 has an instruction for some reductions.
Value *Lower::reduce(StringRef op, Value *x, bool sgn, unsigned width, int scan) {
  Type *type = x->getType();
  Value *identity = nullptr;
  if (scan == 2) {
    if (op != "sum" && op != "product") fail("intrinsic", "exclusive SIMD scan of " + op);
    double unit = op == "sum" ? 0 : 1;
    identity = type->isFPOrFPVectorTy() ? ConstantFP::get(type, unit) : ConstantInt::get(type, (uint64_t)unit);
  }
  Value *active = ballot(B.getTrue()), *lane = X.sreg(kLaneRegister);
  if (width < kWarp) {
    Value *first = B.CreateAnd(lane, B.getInt32(~(width - 1)));
    Value *group = B.CreateAnd(B.CreateLShr(active, first), B.getInt32((1u << width) - 1));
    active = B.CreateShl(group, first);
  }
  const int redux = width == kWarp && !scan && type->isIntegerTy(32) ? reduxKind(op, sgn) : -1;

  Instruction *at = &*B.GetInsertPoint();
  BasicBlock *head = at->getParent(), *done = head->splitBasicBlock(at->getIterator(), "simd.done");
  Function *F = head->getParent();
  BasicBlock *loop = BasicBlock::Create(X.C, "simd.loop", F, done), *body = BasicBlock::Create(X.C, "simd.body", F, done);
  head->getTerminator()->eraseFromParent();
  B.SetInsertPoint(head);
  Value *whole = nullptr;
  BasicBlock *fast = nullptr;
  if (redux >= 0) {
    fast = BasicBlock::Create(X.C, "simd.redux", F, done);
    B.CreateCondBr(B.CreateICmpEQ(active, B.getInt32(~0u)), fast, loop);
    B.SetInsertPoint(fast);
    FunctionCallee sync = X.decl("llvm.nvvm.syncwarp", B.getVoidTy(), {X.i32(), X.i32()});
    cast<Function>(sync.getCallee())->setConvergent();   // the lanes meet here: no pass may move or clone it
    B.CreateCall(sync, {B.getInt32(0), active});
    whole = B.CreateCall(X.decl("llvm.nvvm.redux", X.i32(), {X.i32(), X.i32()}), {B.getInt32(redux), x});
    B.CreateBr(done);
  } else
    B.CreateBr(loop);

  B.SetInsertPoint(loop);
  PHINode *left = B.CreatePHI(X.i32(), 2), *sum = B.CreatePHI(type, 2), *any = B.CreatePHI(B.getInt1Ty(), 2);
  B.CreateCondBr(B.CreateICmpEQ(left, B.getInt32(0)), done, body);
  B.SetInsertPoint(body);
  Value *from = B.CreateBinaryIntrinsic(Intrinsic::cttz, left, B.getTrue());
  Value *other = shfl("idx", x, from, kShflWarp);
  Value *take = !scan ? B.getTrue() : scan == 1 ? B.CreateICmpULE(from, lane) : B.CreateICmpULT(from, lane);
  Value *joined = B.CreateSelect(any, combine(op, sum, other, sgn), other);
  Value *nextSum = B.CreateSelect(take, joined, sum), *nextAny = B.CreateOr(any, take);
  Value *nextLeft = B.CreateAnd(left, B.CreateSub(left, B.getInt32(1)));
  BasicBlock *latch = B.GetInsertBlock();
  B.CreateBr(loop);
  left->addIncoming(active, head);
  left->addIncoming(nextLeft, latch);
  sum->addIncoming(UndefValue::get(type), head);
  sum->addIncoming(nextSum, latch);
  any->addIncoming(B.getFalse(), head);
  any->addIncoming(nextAny, latch);

  B.SetInsertPoint(done, done->begin());
  Value *r = sum;
  if (fast) {
    PHINode *either = B.CreatePHI(type, 2);
    either->addIncoming(sum, loop);
    either->addIncoming(whole, fast);
    r = either;
  }
  B.SetInsertPoint(at);
  if (scan == 2) r = B.CreateSelect(any, r, identity);   // nothing before this lane
  return r;
}

Value *Lower::simd(CallInst *ci, StringRef name) {
  X.usesSubgroup = true;
  StringRef op = name.drop_front(4);   // "air."
  const bool quad = op.consume_front("quad_");
  if (!quad) op.consume_front("simd_");
  op = op.split('.').first;
  const bool sgn = name.contains(".s.");
  const unsigned width = quad ? 4 : kWarp;

  auto arg = [&](unsigned i) { return ci->getArgOperand(i); };
  auto word = [&](unsigned i) { return B.CreateZExtOrTrunc(arg(i), X.i32()); };
  auto lane = [&] { return X.sreg(kLaneRegister); };
  // a mask of the warp as the group's own: bit 0 is its first lane
  auto own = [&](Value *mask) -> Value * {
    if (!quad) return mask;
    Value *first = B.CreateAnd(lane(), B.getInt32(~3u));
    return B.CreateAnd(B.CreateLShr(mask, first), B.getInt32(15));
  };
  auto lowest = [&](Value *mask) { return B.CreateBinaryIntrinsic(Intrinsic::cttz, mask, B.getTrue()); };
  auto result = [&](Value *v) { return B.CreateZExtOrTrunc(v, ci->getType()); };

  if (op == "any" || op == "all") {
    if (!quad) return result(vote(op == "any" ? kVoteAny : kVoteAll, arg(0)));
    Value *yes = own(ballot(arg(0)));
    if (op == "any") return result(B.CreateICmpNE(yes, B.getInt32(0)));
    return result(B.CreateICmpEQ(yes, own(ballot(B.getTrue()))));
  }
  if (op == "ballot") return result(own(ballot(arg(0))));
  if (op == "active_threads_mask") return result(own(ballot(B.getTrue())));
  if (op == "is_first") {
    Value *first = lowest(own(ballot(B.getTrue())));
    Value *me = quad ? B.CreateAnd(lane(), B.getInt32(3)) : lane();
    return result(B.CreateICmpEQ(me, first));
  }

  const unsigned reach = quad ? kShflQuad : kShflWarp;
  if (op == "broadcast_first") return shfl("idx", arg(0), lowest(own(ballot(B.getTrue()))), reach);
  if (op == "broadcast" || op == "shuffle") return shfl("idx", arg(0), word(1), reach);
  if (op == "shuffle_down") return shfl("down", arg(0), word(1), reach);
  if (op == "shuffle_up") return shfl("up", arg(0), word(1), quad ? kShflUpQuad : kShflUpWarp);
  if (op == "shuffle_xor") return shfl("bfly", arg(0), word(1), reach);

  if (op == "shuffle_rotate_down" || op == "shuffle_rotate_up") {
    Value *me = lane(), *mask = B.getInt32(width - 1);
    Value *by = B.CreateAnd(word(1), mask), *in = B.CreateAnd(me, mask);
    Value *to = B.CreateAnd(op.ends_with("down") ? B.CreateAdd(in, by) : B.CreateSub(in, by), mask);
    return shfl("idx", arg(0), B.CreateOr(B.CreateAnd(me, B.getInt32(~(width - 1))), to), kShflWarp);
  }

  if (op == "shuffle_and_fill_down" || op == "shuffle_and_fill_up") {
    // (data, filling, delta[, modulus]): each run of `modulus` lanes shifts on its own, the gap taken from filling
    Value *me = lane(), *delta = word(2), *run = B.getInt32(width);
    if (ci->arg_size() > 3) {
      Value *m = word(3);
      Value *bad = B.CreateOr(B.CreateICmpEQ(m, B.getInt32(0)), B.CreateICmpUGT(m, run));
      run = B.CreateSelect(bad, run, m);
    }
    Value *in = B.CreateAnd(me, B.getInt32(width - 1)), *at = B.CreateURem(in, run);
    Value *start = B.CreateAdd(B.CreateAnd(me, B.getInt32(~(width - 1))), B.CreateSub(in, at));
    Value *to, *fromData;
    if (op.ends_with("down")) {
      Value *j = B.CreateAdd(at, delta);
      fromData = B.CreateICmpULT(j, run);
      to = B.CreateSelect(fromData, j, B.CreateSub(j, run));
    } else {
      fromData = B.CreateICmpUGE(at, delta);
      Value *j = B.CreateSub(at, delta);
      to = B.CreateSelect(fromData, j, B.CreateAdd(j, run));
    }
    Value *source = B.CreateAnd(B.CreateAdd(start, to), B.getInt32(kWarp - 1));
    Value *data = shfl("idx", arg(0), source, kShflWarp), *filling = shfl("idx", arg(1), source, kShflWarp);
    return B.CreateSelect(fromData, data, filling);
  }

  int scan = 0;
  if (op.consume_front("prefix_inclusive_")) scan = 1;
  else if (op.consume_front("prefix_exclusive_")) scan = 2;
  if (op != "sum" && op != "product" && op != "max" && op != "min" && op != "and" && op != "or" && op != "xor")
    fail("intrinsic", name.str() + " is not translated");
  return reduce(op, arg(0), sgn, width, scan);
}

}  // namespace a2n
