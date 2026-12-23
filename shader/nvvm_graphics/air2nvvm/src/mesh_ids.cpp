// Mesh/object thread ids and arguments gated by function constants.
#include "translation.h"

namespace a2n {

// a mesh or object (task) stage's thread ids, as NVIDIA's lowering reads them (CPU lowerings with the driver's
// request: b.mesh in pb30, task shaders of 2x1x1, 2x2x1, 64x1x1, 8x8x1 and 4x1x4 threads in pb37): local id
// component i is sreg 38 + i when the local size has more than one thread along i, else 0, made 3D by
// nv.glv.adjust_local_id (enableEXTMeshMultiDimCTAEmulation); the local index is the lane (sreg 12) when the
// threadgroup is one warp, else (z * sy + y) * sx + x over adjust_workgroup_size; the threadgroup id is linear sreg 90
// split by the dispatch size in driver constant bank 0 at offsets 32, 36 and 40
Value * Translation::meshLocal() {
  if (X.cache.count("mesh.lid")) return X.cache["mesh.lid"];
  IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
  Value *v = ConstantAggregateZero::get(FixedVectorType::get(X.i32(), 3));
  for (unsigned i = 0; i < 3; ++i) if (i == 0 || X.local[i] > 1) v = B.CreateInsertElement(v, X.sreg(38 + i), uint64_t(i));
  return X.cache["mesh.lid"] = B.CreateCall(X.decl("nv.glv.adjust_local_id", v->getType(), {v->getType()}), {v});
}

Value * Translation::meshIndex() {
  if (X.cache.count("mesh.lidx")) return X.cache["mesh.lidx"];
  if (X.local[0] * X.local[1] * X.local[2] <= 32) {
    IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
    return X.cache["mesh.lidx"] = X.sreg(12);
  }
  Value *l = meshLocal(), *s = X.sreg3(41, "nv.glv.adjust_workgroup_size");   // at B: the entry block, before the call
  auto e = [&](Value *x, unsigned i) { return B.CreateExtractElement(x, i); };
  return X.cache["mesh.lidx"] = B.CreateAdd(B.CreateMul(B.CreateAdd(B.CreateMul(e(l, 2), e(s, 1)), e(l, 1)), e(s, 0)), e(l, 0));
}

Value * Translation::meshGroups() {
  if (X.cache.count("mesh.ngroups")) return X.cache["mesh.ngroups"];
  IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
  auto lc = [&](unsigned off) { return B.CreateCall(X.decl("llvm.nvvm.load.constant.i32.i32", X.i32(), {X.i32(), X.i32(), X.i32()}, true),
                                                    {B.getInt32(0), B.getInt32(0), B.getInt32(off)}); };
  Value *v = ConstantAggregateZero::get(FixedVectorType::get(X.i32(), 3));
  for (unsigned i = 0; i < 3; ++i) v = B.CreateInsertElement(v, lc(32 + 4 * i), uint64_t(i));
  return X.cache["mesh.ngroups"] = v;
}

Value * Translation::meshGroup() {
  if (X.cache.count("mesh.gid")) return X.cache["mesh.gid"];
  Value *n = meshGroups();
  IRBuilder<>::InsertPointGuard g(B); auto *ni = cast<Instruction>(n); B.SetInsertPoint(ni->getParent(), std::next(ni->getIterator()));
  Value *nx = B.CreateExtractElement(n, uint64_t(0)), *ny = B.CreateExtractElement(n, 1), *id = X.sreg(90), *nxy = B.CreateMul(nx, ny);
  Value *v = ConstantAggregateZero::get(FixedVectorType::get(X.i32(), 3));
  v = B.CreateInsertElement(v, B.CreateURem(id, nx), uint64_t(0));
  v = B.CreateInsertElement(v, B.CreateUDiv(B.CreateURem(id, nxy), nx), 1);
  v = B.CreateInsertElement(v, B.CreateUDiv(id, nxy), 2);
  return X.cache["mesh.gid"] = v;
}

// an argument or output that exists only under a function constant: {[idx,] "air.function_constant", !{pred global,
// type, name}, kind, ...}. The predicate's value (a function constant, or a static initializer's result folded above)
// decides; the node without the pair is handled as any other.
MDNode * Translation::fcGate(MDNode *n, unsigned at, bool &present) {
  present = true;
  if (n->getNumOperands() <= at + 1 || mdstr(n->getOperand(at)) != "air.function_constant") return n;
  auto *pn = dyn_cast<MDNode>(n->getOperand(at + 1));
  auto *g = pn ? dyn_cast_or_null<GlobalVariable>(cast<ValueAsMetadata>(pn->getOperand(0))->getValue()->stripPointerCasts()) : nullptr;
  ConstantInt *c = nullptr;
  if (g) {
    if (fcIndex.count(g)) {
      auto it = X.fcVal.find(fcIndex[g]);
      if (it != X.fcVal.end()) c = ConstantInt::get(Type::getInt64Ty(C), std::stoll(it->second, nullptr, 0));
    } else if (g->hasInitializer()) c = dyn_cast<ConstantInt>(g->getInitializer());
  }
  if (!c) fail("metadata", "an argument or output under a function constant whose value is not known (" + (pn ? mdstr(pn->getOperand(2)) : std::string("?")) + ")");
  present = !c->isZero();
  SmallVector<Metadata *, 16> ops;
  for (unsigned i = 0; i < n->getNumOperands(); ++i) if (i != at && i != at + 1) ops.push_back(n->getOperand(i));
  return MDNode::get(C, ops);
}

}  // namespace a2n
