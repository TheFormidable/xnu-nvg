// Explicit imageblocks of kernels (docs/reescritura/imageblock.md). Metal keeps them in tile memory; here they are a
// threadgroup array "nvmtl.imageblock": the cell at coordinate (x, y) is y * stride + x, stride = threadgroup width
// times the multiples of the threadgroup size in the coordinates (k * size + position counts k's largest value + 1).
// An offset below one size (position + 1, say) does not widen the stride: the shader has to keep it inside.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 TheFormidable
#include "translation.h"
#include "llvm/Analysis/AssumptionCache.h"
#include "llvm/Analysis/ScalarEvolution.h"
#include "llvm/Analysis/TargetLibraryInfo.h"

namespace a2n {
namespace {

constexpr uint64_t kTileBytes = 16384, kMaxCellsPerGroup = 1024, kMaxSpan = 32, kHuge = 1 << 15;

// Upper bound of one lane of a coordinate as m * T + c, T = the threadgroup's size in that axis.
struct Bound {
  bool known = false, ofThread = false;   // ofThread: it depends on T or on the thread's position
  int64_t m = 0, c = 0;
};

struct Bounds {
  ScalarEvolution &SE;

  Bound of(Value *v, unsigned lane, unsigned depth = 0) {
    Bound unknown;
    if (depth > 16) return unknown;
    auto next = [&](Value *x, unsigned l) { return of(x, l, depth + 1); };
    if (auto *k = dyn_cast<Constant>(v)) {
      if (k->getType()->isVectorTy()) k = k->getAggregateElement(lane);
      if (k && isa<UndefValue>(k)) return {true, false, 0, 0};
      auto *i = dyn_cast_or_null<ConstantInt>(k);
      return i && i->getValue().ult(kHuge) ? Bound{true, false, 0, (int64_t)i->getZExtValue()} : unknown;
    }
    auto *I = dyn_cast<Instruction>(v);
    if (!I) return unknown;
    if (auto *call = dyn_cast<CallInst>(I)) {
      Function *f = call->getCalledFunction();
      if (f && f->getName() == "nv.glv.adjust_local_id") return {true, true, 1, -1};
      if (f && f->getName() == "nv.glv.adjust_workgroup_size") return {true, true, 1, 0};
      return unknown;
    }
    if (isa<ZExtInst, SExtInst, TruncInst, FreezeInst>(I)) return next(I->getOperand(0), lane);
    if (auto *e = dyn_cast<ExtractElementInst>(I)) {
      auto *at = dyn_cast<ConstantInt>(e->getIndexOperand());
      return at ? next(e->getVectorOperand(), at->getZExtValue()) : unknown;
    }
    if (auto *ins = dyn_cast<InsertElementInst>(I)) {
      auto *at = dyn_cast<ConstantInt>(ins->getOperand(2));
      if (!at) return unknown;
      return at->getZExtValue() == lane ? next(ins->getOperand(1), 0) : next(ins->getOperand(0), lane);
    }
    if (auto *s = dyn_cast<ShuffleVectorInst>(I)) {
      int from = s->getMaskValue(lane);
      if (from < 0) return {true, false, 0, 0};
      int width = cast<FixedVectorType>(s->getOperand(0)->getType())->getNumElements();
      return next(s->getOperand(from < width ? 0 : 1), from % width);
    }
    if (isa<PHINode>(I)) {   // a loop counter: what scalar evolution can prove about it
      if (I->getType()->isVectorTy() || !SE.isSCEVable(I->getType())) return unknown;
      APInt top = SE.getUnsignedRangeMax(SE.getSCEV(I));
      return top.ult(kHuge) ? Bound{true, false, 0, (int64_t)top.getZExtValue()} : unknown;
    }
    auto *op = dyn_cast<BinaryOperator>(I);
    if (!op) return unknown;
    Bound a = next(op->getOperand(0), lane), b = next(op->getOperand(1), lane);
    Bound mixed{false, a.ofThread || b.ofThread, 0, 0};
    switch (op->getOpcode()) {
    case Instruction::Add:
    case Instruction::Or:
      return a.known && b.known ? Bound{true, mixed.ofThread, a.m + b.m, a.c + b.c} : mixed;
    case Instruction::Sub:   // coordinates are unsigned: a difference does not exceed what it is taken from
      return a.known ? Bound{true, mixed.ofThread, a.m, a.c} : mixed;
    case Instruction::UDiv:
    case Instruction::LShr:
      return a;
    case Instruction::Shl: {
      if (b.known && !b.ofThread && b.c < 15) b = {true, false, 0, int64_t(1) << b.c};
      else b = {false, b.ofThread, 0, 0};
      [[fallthrough]];
    }
    case Instruction::Mul: {
      if (a.ofThread && b.ofThread) refuse();
      if (b.ofThread) std::swap(a, b);
      if (a.ofThread && !(b.known && !b.m)) refuse();
      if (!a.known || !b.known || b.m || a.m * b.c > (int64_t)kHuge || a.c * b.c > (int64_t)kHuge * (int64_t)kHuge)
        return mixed;
      return Bound{true, mixed.ofThread, a.m * b.c, a.c * b.c};
    }
    default:
      return mixed;
    }
  }

  [[noreturn]] static void refuse() {
    fail("unsupported", "an imageblock cell coordinate is not a bounded linear function of the thread position, "
                        "so its cells have no row stride inside the tile");
  }
};

uint64_t cellBytes(MDNode *arguments) {
  for (const MDOperand &a : arguments->operands()) {
    auto *n = cast<MDNode>(a);
    if (!has(n, "air.imageblock") || !has(n, "explicit")) continue;
    for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i)
      if (auto *s = dyn_cast<MDString>(n->getOperand(i)); s && s->getString() == "air.imageblock_data_size")
        if (int64_t size = mdint(n->getOperand(i + 1)); size > 0) return size;
  }
  fail("unsupported", "kernel imageblock without air.imageblock_data_size");
}

// Moves a cell's address, and every address computed from it, to the threadgroup address space.
void retype(Instruction *root, PointerType *to) {
  SetVector<Instruction *> addresses;
  addresses.insert(root);
  for (unsigned i = 0; i < addresses.size(); ++i)
    for (User *u : addresses[i]->users()) {
      auto *I = cast<Instruction>(u);
      if (isa<GetElementPtrInst, SelectInst, PHINode>(I)) addresses.insert(I);
      else if (auto *s = dyn_cast<StoreInst>(I); s && s->getValueOperand() == addresses[i])
        fail("unsupported", "an imageblock cell's address is stored to memory");
      else if (!isa<LoadInst, StoreInst>(I))
        fail("unsupported", "an imageblock cell's address used by " + Twine(I->getOpcodeName()));
    }
  for (Instruction *I : addresses) {
    if (isa<SelectInst, PHINode>(I))
      for (Value *in : I->operands())
        if (in->getType()->isPointerTy() && !isa<UndefValue>(in) && !addresses.contains(dyn_cast<Instruction>(in)) &&
            in->getType() != to)
          fail("unsupported", "an imageblock cell's address mixed with another pointer");
  }
  for (Instruction *I : addresses) {
    I->mutateType(to);
    if (isa<SelectInst, PHINode>(I))
      for (Use &in : I->operands())
        if (isa<UndefValue>(in.get()) && in->getType()->isPointerTy()) in.set(UndefValue::get(to));
  }
}

}  // namespace

void Translation::lowerImageblocks() {
  if (!kernel) return;
  SmallVector<CallInst *, 8> data, sizes;
  for (Instruction &I : instructions(*entry))
    if (auto *call = dyn_cast<CallInst>(&I))
      if (Function *f = call->getCalledFunction()) {
        if (f->getName().starts_with("air.imageblock_data")) data.push_back(call);
        else if (f->getName().starts_with("air.get_imageblock_width") || f->getName().starts_with("air.get_imageblock_height"))
          sizes.push_back(call);
      }
  if (data.empty() && sizes.empty()) return;

  uint64_t span = 1, size = 0;
  if (!data.empty()) {
    size = cellBytes(cast<MDNode>(desc->getOperand(2)));
    DominatorTree DT(*entry);
    LoopInfo LI(DT);
    AssumptionCache AC(*entry);
    TargetLibraryInfoImpl tlii{Triple(M.getTargetTriple())};
    TargetLibraryInfo TLI(tlii);
    ScalarEvolution SE(*entry, TLI, AC, DT, LI);
    Bounds bounds{SE};
    for (CallInst *call : data)
      for (unsigned lane = 0; lane < 2; ++lane) {
        Bound b = bounds.of(call->getArgOperand(0), lane);
        if (b.known) span = std::max<uint64_t>(span, b.m);
      }
    if (span > kMaxSpan) fail("unsupported", "an imageblock coordinate spans " + Twine(span) + " threadgroups");
  }

  B.SetInsertPoint(&*entry->getEntryBlock().getFirstInsertionPt());
  Value *group = X.sreg3(41, "nv.glv.adjust_workgroup_size");
  // the shader may have read it already: what follows must come after that read
  if (auto *read = dyn_cast<Instruction>(group)) B.SetInsertPoint(read->getNextNode());
  Value *width = B.CreateExtractElement(group, uint64_t(0)), *height = B.CreateExtractElement(group, uint64_t(1));

  if (!data.empty()) {
    Value *stride = span > 1 ? B.CreateMul(width, B.getInt32(span), "imageblock.stride") : width;
    uint64_t cells = std::max<uint64_t>(1, std::min(kMaxCellsPerGroup * span * span, kTileBytes / size));
    auto *type = ArrayType::get(B.getInt8Ty(), cells * size);
    auto *tile = new GlobalVariable(M, type, false, GlobalValue::InternalLinkage, UndefValue::get(type), "nvmtl.imageblock",
                                    nullptr, GlobalValue::NotThreadLocal, 3);
    tile->setAlignment(Align(16));
    for (CallInst *call : data) {
      B.SetInsertPoint(call);
      auto lane = [&](uint64_t i) {
        return B.CreateZExtOrTrunc(B.CreateExtractElement(call->getArgOperand(0), i), B.getInt32Ty());
      };
      Value *x = lane(0), *y = lane(1);
      Value *index = B.CreateAdd(B.CreateMul(y, stride), x);
      index = B.CreateBinaryIntrinsic(Intrinsic::umin, index, B.getInt32(cells - 1));
      Value *cell = B.CreateGEP(B.getInt8Ty(), tile, B.CreateMul(index, B.getInt32(size)), "imageblock.cell");
      retype(call, cast<PointerType>(cell->getType()));
      call->replaceAllUsesWith(cell);
      call->eraseFromParent();
    }
  }
  for (CallInst *call : sizes) {
    B.SetInsertPoint(call);
    bool wide = call->getCalledFunction()->getName().starts_with("air.get_imageblock_width");
    call->replaceAllUsesWith(B.CreateZExtOrTrunc(wide ? width : height, call->getType()));
    call->eraseFromParent();
  }
}

}  // namespace a2n
