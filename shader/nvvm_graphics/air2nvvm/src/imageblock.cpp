// Explicit imageblocks in compute kernels (S11): their cells become threadgroup memory.
//
// Method from the driver of reference (translator/src/native/imageblock.rs, native/ir/mod.rs infer_imageblock_cell_scale
// and TileCoordinates, native/emitter/body/calls.rs emit_imageblock_data_call, passes/air_calls/dispatch_texture.rs
// lower_get_imageblock_extent; commit 9b26f25, GPL-3.0-only, Copyright (C) NullMoth Systems), rewritten over LLVM IR:
//   - every air.imageblock_data(coord, ...) is cell coord.y * W + coord.x of one threadgroup array, W the threadgroup's
//     width times the cell scale;
//   - the cell scale is how many threadgroups a coordinate spans: 1 for the thread position, k_max + 1 for MPS's Lanczos
//     form k * threads_per_threadgroup + thread_position with k a loop counter below a constant;
//   - the array holds min(1024 * scale^2, 16384 / cell bytes) cells, the tile budget of Apple's GPUs;
//   - air.get_imageblock_width / height are the threadgroup's width and height.
// No RTX 5050 has tile memory, but a kernel's imageblock is only threadgroup-scoped storage with a 2D index; render
// passes' imageblocks (tile functions) are module.cpp's.
#include "translation.h"

namespace a2n {
namespace {

constexpr unsigned kMaxThreads = 1024, kTileBytes = 16384;

bool callsNamed(const Value *v, StringRef name) {
  auto *ci = dyn_cast<CallInst>(v);
  Function *f = ci ? ci->getCalledFunction() : nullptr;
  return f && f->getName() == name;
}

// whether v depends on the thread's position in the threadgroup (nv.glv.adjust_local_id, input_builtins.cpp)
bool reachesLocalId(Value *v, SmallPtrSetImpl<Value *> &seen) {
  if (!seen.insert(v).second) return false;
  if (callsNamed(v, "nv.glv.adjust_local_id")) return true;
  auto *I = dyn_cast<Instruction>(v);
  if (!I || isa<CallInst>(I) || isa<LoadInst>(I)) return false;
  for (Value *op : I->operands()) if (reachesLocalId(op, seen)) return true;
  return false;
}
bool reachesLocalId(Value *v) { SmallPtrSet<Value *, 16> seen; return reachesLocalId(v, seen); }

// whether v is threads_per_threadgroup (nv.glv.adjust_workgroup_size) through lane moves and integer casts only
bool isWorkgroupSize(Value *v, unsigned depth = 8) {
  if (!depth) return false;
  if (callsNamed(v, "nv.glv.adjust_workgroup_size")) return true;
  if (auto *c = dyn_cast<CastInst>(v)) return c->isIntegerCast() && isWorkgroupSize(c->getOperand(0), depth - 1);
  if (auto *e = dyn_cast<ExtractElementInst>(v)) return isWorkgroupSize(e->getVectorOperand(), depth - 1);
  if (auto *s = dyn_cast<ShuffleVectorInst>(v)) return isWorkgroupSize(s->getOperand(0), depth - 1) && (isa<UndefValue>(s->getOperand(1)) || isa<PoisonValue>(s->getOperand(1)) || isWorkgroupSize(s->getOperand(1), depth - 1));
  if (auto *ie = dyn_cast<InsertElementInst>(v))
    return isWorkgroupSize(ie->getOperand(1), depth - 1) && (isa<UndefValue>(ie->getOperand(0)) || isWorkgroupSize(ie->getOperand(0), depth - 1));
  return false;
}

std::optional<uint64_t> constMax(Value *v) {
  if (auto *c = dyn_cast<ConstantInt>(v)) return c->getZExtValue();
  if (auto *c = dyn_cast<Constant>(v); c && c->getType()->isVectorTy()) {
    if (isa<ConstantAggregateZero>(c)) return 0;
    uint64_t m = 0;
    for (unsigned i = 0, n = cast<FixedVectorType>(c->getType())->getNumElements(); i < n; ++i) {
      auto *e = dyn_cast_or_null<ConstantInt>(c->getAggregateElement(i));
      if (!e) { if (c->getAggregateElement(i) && isa<UndefValue>(c->getAggregateElement(i))) continue; return std::nullopt; }
      m = std::max(m, e->getZExtValue());
    }
    return m;
  }
  if (isa<UndefValue>(v)) return 0;
  return std::nullopt;
}

// the largest value v takes: a constant, a lane move or integer cast of bounded values, or a loop counter that starts at
// 0, steps by 1 and leaves the loop once it reaches a constant
std::optional<uint64_t> maxValue(Value *v, unsigned depth) {
  if (!depth) return std::nullopt;
  if (auto m = constMax(v)) return m;
  if (auto *c = dyn_cast<CastInst>(v); c && (isa<ZExtInst>(c) || isa<TruncInst>(c))) return maxValue(c->getOperand(0), depth - 1);
  if (auto *ie = dyn_cast<InsertElementInst>(v)) {
    auto a = maxValue(ie->getOperand(0), depth - 1), b = maxValue(ie->getOperand(1), depth - 1);
    if (a && b) return std::max(*a, *b);
    return std::nullopt;
  }
  if (auto *s = dyn_cast<ShuffleVectorInst>(v)) {
    auto a = maxValue(s->getOperand(0), depth - 1), b = maxValue(s->getOperand(1), depth - 1);
    if (a && b) return std::max(*a, *b);
    return std::nullopt;
  }
  auto *phi = dyn_cast<PHINode>(v);
  if (!phi || phi->getNumIncomingValues() != 2) return std::nullopt;
  Value *step = nullptr; bool zero = false;
  for (Value *in : phi->incoming_values()) {
    if (auto *c = dyn_cast<ConstantInt>(in); c && c->isZero()) { zero = true; continue; }
    auto *add = dyn_cast<BinaryOperator>(in);
    auto *one = add ? dyn_cast<ConstantInt>(add->getOperand(1)) : nullptr;
    if (add && add->getOpcode() == Instruction::Add && add->getOperand(0) == phi && one && one->isOne()) step = add;
  }
  if (!zero || !step) return std::nullopt;
  // the loop's exit test: next == C or next < C leaves (or stays) with the counter below C
  for (User *u : step->users()) {
    auto *cmp = dyn_cast<ICmpInst>(u);
    auto *c = cmp ? dyn_cast<ConstantInt>(cmp->getOperand(1)) : nullptr;
    if (!cmp || cmp->getOperand(0) != step || !c || c->isZero()) continue;
    if (cmp->getPredicate() == ICmpInst::ICMP_EQ || cmp->getPredicate() == ICmpInst::ICMP_NE ||
        cmp->getPredicate() == ICmpInst::ICMP_ULT || cmp->getPredicate() == ICmpInst::ICMP_SLT)
      return c->getZExtValue() - 1;
  }
  return std::nullopt;
}

// how many threadgroups a coordinate spans (TileCoordinates::scale); nullopt when it cannot be bounded
std::optional<uint64_t> cellScale(Value *v, unsigned depth) {
  if (!depth) return std::nullopt;
  // k * threads_per_threadgroup with k bounded: k_max whole threadgroups (it does not read the thread position itself)
  if (auto *bo = dyn_cast<BinaryOperator>(v); bo && bo->getOpcode() == Instruction::Mul) {
    Value *a = bo->getOperand(0), *b = bo->getOperand(1);
    if (Value *k = isWorkgroupSize(a) ? b : isWorkgroupSize(b) ? a : nullptr) {
      if (reachesLocalId(k)) return std::nullopt;
      return maxValue(k, depth - 1);
    }
  }
  if (!reachesLocalId(v)) return 0;
  if (callsNamed(v, "nv.glv.adjust_local_id")) return 1;
  auto *I = dyn_cast<Instruction>(v);
  if (!I) return std::nullopt;
  if (auto *bo = dyn_cast<BinaryOperator>(I)) {
    Value *a = bo->getOperand(0), *b = bo->getOperand(1);
    switch (bo->getOpcode()) {
    case Instruction::Add: case Instruction::Or: case Instruction::Sub: {
      auto x = cellScale(a, depth - 1), y = cellScale(b, depth - 1);
      if (x && y) return *x + *y;
      return std::nullopt;
    }
    case Instruction::Shl: case Instruction::Mul: {
      auto ca = constMax(a), cb = constMax(b);
      if (cb || (ca && bo->getOpcode() == Instruction::Mul)) {
        Value *val = cb ? a : b; uint64_t f = cb ? *cb : *ca;
        if (bo->getOpcode() == Instruction::Shl) { if (f >= 16) return std::nullopt; f = 1ull << f; }
        auto s = cellScale(val, depth - 1);
        if (s) return *s * f;
        return std::nullopt;
      }
      return std::nullopt;   // a product of two thread-dependent values
    }
    default: return std::nullopt;
    }
  }
  // lane moves and casts: the thread position or nothing per operand
  if (isa<CastInst>(I) || isa<ExtractElementInst>(I) || isa<InsertElementInst>(I) || isa<ShuffleVectorInst>(I)) {
    uint64_t m = 0;
    for (Value *op : I->operands()) {
      if (isa<Constant>(op)) continue;
      auto s = cellScale(op, depth - 1);
      if (!s || *s > 1) { if (s) { m = std::max(m, *s); continue; } return std::nullopt; }
      m = std::max(m, *s);
    }
    return m;
  }
  return std::nullopt;
}

// the pointers derived from an imageblock cell move from AIR's addrspace(4) to the threadgroup one
void retype(Instruction *root, Ctx &X) {
  auto *p3 = PointerType::get(X.C, 3);
  std::vector<Instruction *> work{root};
  SmallPtrSet<Instruction *, 16> seen;
  while (!work.empty()) {
    Instruction *I = work.back(); work.pop_back();
    if (!seen.insert(I).second) continue;
    for (User *u : I->users()) {
      auto *U = cast<Instruction>(u);
      if (isa<LoadInst>(U)) continue;
      if (auto *st = dyn_cast<StoreInst>(U)) {
        if (st->getValueOperand() == I) fail("unsupported", "an imageblock cell's address is stored to memory");
        continue;
      }
      if (isa<GetElementPtrInst>(U) || isa<PHINode>(U) || isa<SelectInst>(U)) {
        if (auto *pt = dyn_cast<PointerType>(U->getType()); pt && pt->getAddressSpace() == 4) {
          for (Value *op : U->operands())
            if (op->getType()->isPointerTy() && op->getType()->getPointerAddressSpace() == 4 && !isa<Instruction>(op) && !isa<UndefValue>(op))
              fail("unsupported", "an imageblock cell's address mixed with another pointer");
          U->mutateType(p3);
          work.push_back(U);
        }
        continue;
      }
      if (auto *mi = dyn_cast<MemIntrinsic>(U)) {
        SmallVector<Type *, 3> tys;
        Intrinsic::ID id = mi->getIntrinsicID();
        if (id == Intrinsic::memcpy || id == Intrinsic::memmove)
          tys = {mi->getArgOperand(0)->getType(), mi->getArgOperand(1)->getType(), mi->getArgOperand(2)->getType()};
        else if (id == Intrinsic::memset) tys = {mi->getArgOperand(0)->getType(), mi->getArgOperand(2)->getType()};
        else fail("unsupported", "an imageblock cell passed to " + mi->getCalledFunction()->getName());
        mi->setCalledFunction(Intrinsic::getOrInsertDeclaration(&X.M, id, tys));
        continue;
      }
      if (auto *ci = dyn_cast<CallInst>(U); ci && ci->getCalledFunction() && ci->getCalledFunction()->isIntrinsic() &&
                                              (ci->getIntrinsicID() == Intrinsic::lifetime_start || ci->getIntrinsicID() == Intrinsic::lifetime_end)) {
        ci->eraseFromParent();
        continue;
      }
      fail("unsupported", std::string("an imageblock cell's address used by ") + U->getOpcodeName());
    }
  }
}

}  // namespace

void Translation::lowerImageblocks() {
  if (!kernel) return;
  std::vector<CallInst *> data, extent;
  for (Instruction &I : instructions(entry))
    if (auto *ci = dyn_cast<CallInst>(&I))
      if (Function *f = ci->getCalledFunction()) {
        StringRef n = f->getName();
        if (n == "air.imageblock_data") data.push_back(ci);
        else if (n == "air.get_imageblock_width" || n == "air.get_imageblock_height") extent.push_back(ci);
        else if (n.contains("imageblock_slice") || n.contains("imageblock"))
          fail("unsupported", "kernel imageblock call " + n.str() + " is not carried yet (only imageblock_data, get_imageblock_width/height)");
      }
  if (data.empty() && extent.empty()) return;

  // the cell: air.imageblock_data_size of the kernel's explicit imageblock argument
  uint64_t cellBytes = 0;
  for (const MDOperand &op : cast<MDNode>(desc->getOperand(2))->operands()) {
    auto *n = cast<MDNode>(op);
    bool ib = false;
    for (unsigned i = 1; i < n->getNumOperands(); ++i) {
      auto *s = dyn_cast<MDString>(n->getOperand(i));
      if (s && s->getString() == "air.imageblock") ib = true;
      if (s && s->getString() == "air.imageblock_data_size" && i + 1 < n->getNumOperands())
        if (auto *c = mdconst::dyn_extract<ConstantInt>(n->getOperand(i + 1))) cellBytes = c->getZExtValue();
    }
    if (ib && !cellBytes) fail("unsupported", "kernel imageblock without air.imageblock_data_size");
  }
  if (!data.empty() && !cellBytes) fail("unsupported", "air.imageblock_data in a kernel without an explicit imageblock argument");

  IRBuilder<>::InsertPointGuard g(B);
  Value *size = X.sreg3(41, "nv.glv.adjust_workgroup_size");
  B.SetInsertPoint(cast<Instruction>(size)->getNextNode());
  Value *wx = B.CreateExtractElement(size, (uint64_t)0), *wy = B.CreateExtractElement(size, (uint64_t)1);
  for (CallInst *ci : extent) {
    B.SetInsertPoint(ci);
    Value *v = ci->getCalledFunction()->getName().ends_with("height") ? wy : wx;
    ci->replaceAllUsesWith(B.CreateZExtOrTrunc(v, ci->getType()));
    ci->eraseFromParent();
  }
  if (data.empty()) return;

  uint64_t scale = 1;
  for (CallInst *ci : data) {
    auto s = cellScale(ci->getArgOperand(0), 16);
    if (!s) fail("unsupported", "an imageblock cell coordinate is not a bounded linear function of the thread position, "
                                "so its cells have no row stride inside the tile");
    scale = std::max(scale, *s);
  }
  if (scale > 32) fail("unsupported", "an imageblock coordinate spans " + std::to_string(scale) + " threadgroups");
  const uint64_t cells = std::max<uint64_t>(1, std::min<uint64_t>(kMaxThreads * scale * scale, kTileBytes / cellBytes));
  auto *at = ArrayType::get(B.getInt8Ty(), cells * cellBytes);
  auto *gv = new GlobalVariable(M, at, false, GlobalValue::InternalLinkage, UndefValue::get(at), "nvmtl.imageblock", nullptr,
                                GlobalValue::NotThreadLocal, 3);
  gv->setAlignment(Align(16));
  B.SetInsertPoint(cast<Instruction>(wy)->getNextNode());
  Value *w = scale == 1 ? wx : B.CreateMul(wx, B.getInt32((uint32_t)scale), "imageblock.stride");
  for (CallInst *ci : data) {
    B.SetInsertPoint(ci);
    Value *c = ci->getArgOperand(0);
    auto *vt = dyn_cast<FixedVectorType>(c->getType());
    if (!vt || vt->getNumElements() < 2 || !vt->getElementType()->isIntegerTy())
      fail("unsupported", "imageblock_data coordinate is not an integer vector");
    Value *x = B.CreateZExtOrTrunc(B.CreateExtractElement(c, (uint64_t)0), B.getInt32Ty());
    Value *y = B.CreateZExtOrTrunc(B.CreateExtractElement(c, (uint64_t)1), B.getInt32Ty());
    // a cell past the array (a coordinate outside the tile, which Metal leaves undefined) stays in it
    Value *idx = B.CreateBinaryIntrinsic(Intrinsic::umin, B.CreateAdd(B.CreateMul(y, w), x), B.getInt32((uint32_t)cells - 1));
    auto *p = cast<Instruction>(B.CreateGEP(B.getInt8Ty(), gv, B.CreateMul(idx, B.getInt32((uint32_t)cellBytes)), "imageblock.cell"));
    for (Use &u : make_early_inc_range(ci->uses())) u.set(p);   // addrspace(4) -> (3): retype() fixes the users' types
    ci->eraseFromParent();
    retype(p, X);
  }
}

}  // namespace a2n
