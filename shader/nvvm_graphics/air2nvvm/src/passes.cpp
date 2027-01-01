#include "common.h"

namespace a2n {

// every air.* intrinsic the entry can reach, for the classifier's "pending intrinsic" list
std::set<std::string> reachableAir(Function *root) {
  std::set<std::string> out; std::set<Function *> seen; std::vector<Function *> work{root};
  while (!work.empty()) {
    Function *f = work.back(); work.pop_back();
    if (!seen.insert(f).second) continue;
    for (Instruction &I : instructions(f))
      if (auto *cb = dyn_cast<CallBase>(&I))
        if (Function *g = cb->getCalledFunction()) {
          if (g->getName().starts_with("air.")) out.insert(g->getName().str());
          else if (!g->isDeclaration()) work.push_back(g);
        }
  }
  return out;
}

// NVIDIA's compiler returns success without an NVuc for llvm.rint and llvm.round in vertex shaders (Maps' marker
// shadow, pack_unorm4x8: "nvg_s3_compile 4"; 620.85.02 in the cloud, same with round; fragment and compute compile on the RTX 50, and
// on no card before it: CoreImage's computeHoughHistogram on sm_75, sm_86 and sm_89, 1-ene-2027).
// Both are written out over llvm.trunc, which it takes: x - trunc(x) is exact, and a half goes away from zero (round)
// or to the even neighbour (rint). NaN, infinities and the sign of zero come out as from the intrinsic.
void expandRounding(Function &F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *ii = dyn_cast<IntrinsicInst>(&I);
    if (!ii) continue;
    Intrinsic::ID id = ii->getIntrinsicID();
    if (id != Intrinsic::rint && id != Intrinsic::roundeven && id != Intrinsic::nearbyint && id != Intrinsic::round) continue;
    IRBuilder<> B(ii);
    Value *x = ii->getArgOperand(0);
    Type *ty = x->getType();
    Value *half = ConstantFP::get(ty, 0.5), *zero = ConstantFP::get(ty, 0.0);
    Value *t = B.CreateUnaryIntrinsic(Intrinsic::trunc, x);
    Value *f = B.CreateUnaryIntrinsic(Intrinsic::fabs, B.CreateFSub(x, t));
    Value *away;
    if (id == Intrinsic::round) away = B.CreateFCmpOGE(f, half);
    else {
      Value *h = B.CreateFMul(t, half);
      Value *odd = B.CreateFCmpONE(h, B.CreateUnaryIntrinsic(Intrinsic::trunc, h));
      away = B.CreateOr(B.CreateFCmpOGT(f, half), B.CreateAnd(B.CreateFCmpOEQ(f, half), odd));
    }
    Value *one = B.CreateSelect(B.CreateFCmpOLT(x, zero), ConstantFP::get(ty, -1.0), ConstantFP::get(ty, 1.0));
    ii->replaceAllUsesWith(B.CreateSelect(away, B.CreateFAdd(t, one), t));
    ii->eraseFromParent();
  }
}

// llvm.vector.reduce.* (integer) -> a left-to-right chain of extractelement + the scalar operation. NVIDIA's NVVM reader
// accepts the intrinsic, but its optimizer crashed (gpucomp+0x376ebf3 in r620) on MetalTest's geometry vertex shader,
// whose any() over a float3 test became llvm.vector.reduce.or.v3i1; with the same reduction written as scalar ors the
// shader compiles. NVIDIA's own SPIR-V path never hands it the intrinsic (OpAny/OpAll arrive as scalar code).
void scalarizeReductions(Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *ii = dyn_cast<IntrinsicInst>(&I);
    if (!ii) continue;
    Instruction::BinaryOps op; int cmp = -1;
    switch (ii->getIntrinsicID()) {
    case Intrinsic::vector_reduce_or: op = Instruction::Or; break;
    case Intrinsic::vector_reduce_and: op = Instruction::And; break;
    case Intrinsic::vector_reduce_xor: op = Instruction::Xor; break;
    case Intrinsic::vector_reduce_add: op = Instruction::Add; break;
    case Intrinsic::vector_reduce_mul: op = Instruction::Mul; break;
    case Intrinsic::vector_reduce_smax: op = Instruction::Or; cmp = CmpInst::ICMP_SGT; break;
    case Intrinsic::vector_reduce_smin: op = Instruction::Or; cmp = CmpInst::ICMP_SLT; break;
    case Intrinsic::vector_reduce_umax: op = Instruction::Or; cmp = CmpInst::ICMP_UGT; break;
    case Intrinsic::vector_reduce_umin: op = Instruction::Or; cmp = CmpInst::ICMP_ULT; break;
    default: continue;
    }
    Value *v = ii->getArgOperand(0);
    auto *vt = dyn_cast<FixedVectorType>(v->getType());
    if (!vt) fail("intrinsic", "a vector reduction over a scalable vector");
    IRBuilder<> B(ii);
    Value *acc = B.CreateExtractElement(v, B.getInt64(0));
    for (unsigned k = 1; k < vt->getNumElements(); ++k) {
      Value *e = B.CreateExtractElement(v, B.getInt64(k));
      acc = cmp < 0 ? B.CreateBinOp(op, acc, e) : B.CreateSelect(B.CreateICmp((CmpInst::Predicate)cmp, acc, e), acc, e);
    }
    ii->replaceAllUsesWith(acc);
    ii->eraseFromParent();
  }
}

// NVIDIA's NVVM optimizer (opt level >= 1, gpucomp+0x1765059 in r620) dereferences a null use list when a scalar load or
// store addresses an aggregate alloca directly: with opaque pointers LLVM folds the zero GEP that typed-pointer IR always
// had (`getelementptr [4 x float], ptr %a, 0, 0`). Measured on the corpus (agg_ops, nvconv{3,4,5}_{s,t,k}) and reduced to
// `%a = alloca [4 x float]` + `store float 0.0, ptr %a`; the same store through a GEP compiles. So every scalar access to
// the start of an aggregate alloca goes through an explicit inbounds GEP down to the first scalar member (same address).
void gepAggregateAllocas(Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *A = dyn_cast<AllocaInst>(&I);
    if (!A || !A->getAllocatedType()->isAggregateType()) continue;
    Value *leaf = nullptr;
    for (Use &U : make_early_inc_range(A->uses())) {
      auto *ld = dyn_cast<LoadInst>(U.getUser());
      auto *st = dyn_cast<StoreInst>(U.getUser());
      auto *rmw = dyn_cast<AtomicRMWInst>(U.getUser());
      auto *cx = dyn_cast<AtomicCmpXchgInst>(U.getUser());
      Type *acc = ld ? ld->getType() : st && U.getOperandNo() == StoreInst::getPointerOperandIndex() ? st->getValueOperand()->getType()
                : rmw ? rmw->getValOperand()->getType() : cx ? cx->getNewValOperand()->getType() : nullptr;
      if (!acc || acc->isAggregateType()) continue;
      if (!leaf) {
        IRBuilder<> B(A->getNextNode());
        std::vector<Value *> idx{B.getInt32(0)};
        for (Type *t = A->getAllocatedType(); t->isAggregateType();) {
          idx.push_back(B.getInt32(0));
          t = isa<StructType>(t) ? cast<StructType>(t)->getElementType(0) : t->isArrayTy() ? t->getArrayElementType() : nullptr;
          if (!t) break;
        }
        leaf = B.CreateInBoundsGEP(A->getAllocatedType(), A, idx, A->getName() + ".first");
      }
      U.set(leaf);
    }
  }
}

// How many zeros lead from aggregate t down to its first member of type s, one per level; 0 when t does not begin with an s.
static unsigned zerosToFirst(Type *t, Type *s) {
  for (unsigned n = 1; t && t->isAggregateType(); ++n) {
    if (auto *st = dyn_cast<StructType>(t)) t = st->getNumElements() ? st->getElementType(0) : nullptr;
    else t = t->getArrayElementType();
    if (t == s) return n;
  }
  return 0;
}

// The same optimizer faults too (gpucomp+0x176d25c in r620) on a variable index written from a struct that is not what
// its pointer points to, only what that begins with. Inlining a function that takes `thread T &` over `T a[n]` leaves
// exactly that, `getelementptr %T, ptr %a, 0, 0, %i` on `alloca [n x %T]`, and constant tables have it too. 20 of the
// kernels llama.cpp ships for Metal; reduced in fixtures/metal-src/address_forms.ll (constantTable, localArray). The same
// address written from the type its pointer has compiles, so that is how it is written; as bytes where that type does not
// begin with the struct.
void indexFromOwnType(Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *g = dyn_cast<GetElementPtrInst>(&I);
    if (!g || !g->getSourceElementType()->isStructTy() || g->hasAllConstantIndices()) continue;
    auto *first = dyn_cast<ConstantInt>(g->getOperand(1));
    if (!first || !first->isZero()) continue;
    Value *p = g->getPointerOperand();   // behind the ones that do not move it: the optimizer looks through them
    for (auto *z = dyn_cast<GEPOperator>(p); z && z->hasAllZeroIndices(); z = dyn_cast<GEPOperator>(p)) p = z->getPointerOperand();
    const Value *root = getUnderlyingObject(p);
    if (!isa<AllocaInst>(root) && !isa<GlobalVariable>(root)) continue;
    Type *t = nullptr;
    if (auto *a = dyn_cast<AllocaInst>(p)) t = a->getAllocatedType();
    else if (auto *v = dyn_cast<GlobalVariable>(p)) t = v->getValueType();
    else if (auto *q = dyn_cast<GEPOperator>(p)) t = q->getResultElementType();
    if (!t || t == g->getSourceElementType()) continue;
    IRBuilder<> B(g);
    Value *r;
    if (unsigned n = zerosToFirst(t, g->getSourceElementType())) {
      SmallVector<Value *, 8> idx(n + 1, B.getInt32(0));
      idx.append(g->idx_begin() + 1, g->idx_end());
      r = B.CreateGEP(t, p, idx, "", g->isInBounds());
    } else r = B.CreateGEP(B.getInt8Ty(), p, emitGEPOffset(&B, F->getParent()->getDataLayout(), g), "", g->isInBounds());
    r->takeName(g);
    g->replaceAllUsesWith(r);
    g->eraseFromParent();
  }
}

// And it never ends (r620, seen past 170 s) on an address taken in two steps with a variable index in each, `%p = &b->q[i]`
// then `p + j` with i and j the sign and zero extension of one counter, in a loop that carries what it loads
// (kernel_mul_mv_ext_q2_K_f32 in llama.cpp; fixtures/metal-src/address_forms.ll, twoIndices). The same address in one step
// compiles at once, so an access whose way to it has more than one variable index gets it in bytes from the start.
void oneStepAddresses(Function *F) {
  const DataLayout &DL = F->getParent()->getDataLayout();
  std::vector<GetElementPtrInst *> all;
  for (Instruction &I : instructions(F)) if (auto *g = dyn_cast<GetElementPtrInst>(&I)) all.push_back(g);
  for (GetElementPtrInst *g : all) {
    if (g->hasAllConstantIndices() || g->getType()->isVectorTy()) continue;
    SmallVector<GEPOperator *, 4> way;   // from g back to where the address starts
    unsigned variable = 0;
    bool inBounds = true;
    Value *p = g;
    for (auto *q = dyn_cast<GEPOperator>(p); q; q = dyn_cast<GEPOperator>(p)) {
      way.push_back(q);
      variable += !q->hasAllConstantIndices();
      inBounds &= q->isInBounds();
      p = q->getPointerOperand();
    }
    if (variable < 2) continue;
    IRBuilder<> B(g);
    Value *off = nullptr;
    for (GEPOperator *q : reverse(way)) {
      Value *o = emitGEPOffset(&B, DL, q);
      off = off ? B.CreateAdd(off, o) : o;
    }
    Value *r = B.CreateGEP(B.getInt8Ty(), p, off, "", inBounds);
    r->takeName(g);
    g->replaceAllUsesWith(r);
  }
  for (GetElementPtrInst *g : reverse(all)) if (g->use_empty()) g->eraseFromParent();
}

// agg with v written at byte offset off (a static initializer storing one field of a struct global); NULL when v does
// not land on one element exactly
Constant *insertAt(Constant *agg, uint64_t off, Constant *v, const DataLayout &DL) {
  Type *t = agg->getType();
  if (t == v->getType()) return off == 0 ? v : nullptr;
  SmallVector<Constant *, 16> el; uint64_t at = 0; unsigned i = 0;
  if (auto *st = dyn_cast<StructType>(t)) {
    const StructLayout *sl = DL.getStructLayout(st);
    if (off >= sl->getSizeInBytes()) return nullptr;
    i = sl->getElementContainingOffset(off); at = sl->getElementOffset(i);
  } else if (isa<ArrayType>(t) || isa<FixedVectorType>(t)) {
    Type *e = isa<ArrayType>(t) ? t->getArrayElementType() : cast<FixedVectorType>(t)->getElementType();
    uint64_t es = DL.getTypeAllocSize(e);
    if (!es) return nullptr;
    i = (unsigned)(off / es); at = (uint64_t)i * es;
  } else return nullptr;
  unsigned n = isa<StructType>(t) ? t->getStructNumElements() : isa<ArrayType>(t) ? (unsigned)t->getArrayNumElements() : cast<FixedVectorType>(t)->getNumElements();
  if (i >= n) return nullptr;
  for (unsigned k = 0; k < n; ++k) el.push_back(agg->getAggregateElement(k));
  Constant *ne = insertAt(el[i], off - at, v, DL);
  if (!ne) return nullptr;
  el[i] = ne;
  if (auto *st = dyn_cast<StructType>(t)) return ConstantStruct::get(st, el);
  if (auto *at2 = dyn_cast<ArrayType>(t)) return ConstantArray::get(at2, el);
  return ConstantVector::get(el);
}

// move the uses of an as2 pointer to a private (as0) one, retyping the pointer arithmetic that follows it
void retarget(Value *old, Value *nw) {
  auto *p0 = nw->getType();
  // the pointer arithmetic that follows, transitively (a select of two GEPs of two tables, a phi of a GEP of a GEP):
  // retyping only the direct users left a select in as2 over as0 operands, which normalizeAddressSpaces then made as1
  // ("Select values must have same type", No Man's Sky's BC1 kernel, 17-dic)
  std::vector<Instruction *> work, joins;
  std::set<Instruction *> done;
  for (Use &U : make_early_inc_range(old->uses())) {
    auto *I = dyn_cast<Instruction>(U.getUser());
    if (!I) {
      std::string u; raw_string_ostream os(u); U.getUser()->print(os);
      fail("legalization", "constant data " + old->getName() + " used by a constant expression: " + StringRef(u).trim().substr(0, 160));
    }
    U.set(nw);
    work.push_back(I);
  }
  while (!work.empty()) {
    Instruction *I = work.back(); work.pop_back();
    if (!(isa<GetElementPtrInst>(I) || isa<CastInst>(I) || isa<PHINode>(I) || isa<SelectInst>(I)) || !I->getType()->isPointerTy() ||
        I->getType()->getPointerAddressSpace() != 2 || !done.insert(I).second) continue;
    I->mutateType(p0);
    if (isa<PHINode>(I) || isa<SelectInst>(I)) joins.push_back(I);
    for (User *u : I->users()) if (auto *J = dyn_cast<Instruction>(u)) work.push_back(J);
  }
  // a join of a private table and a real as2 pointer (a buffer): the other one goes generic too, by a cast
  for (Instruction *I : joins)
    for (Use &U : I->operands()) {
      Value *v = U.get();
      if (!v->getType()->isPointerTy() || v->getType()->getPointerAddressSpace() == p0->getPointerAddressSpace()) continue;
      Instruction *at = isa<PHINode>(I) ? cast<PHINode>(I)->getIncomingBlock(U)->getTerminator() : I;
      U.set(new AddrSpaceCastInst(v, p0, "", at->getIterator()));
    }
}

// the [[payload]] argument (addrspace 6, a cast of the addrspace(3) payload global): its uses take the global itself,
// and the pointer arithmetic, phis and selects that follow are retyped to addrspace(3), where the threadgroup word
// lowering (lowerWordAccess) takes them
void retypePayload(GlobalVariable *g) {
  convertUsersOfConstantsToInstructions({g});
  auto *p3 = g->getType();
  std::vector<Instruction *> casts;
  for (User *u : g->users()) if (auto *ac = dyn_cast<AddrSpaceCastInst>(u)) casts.push_back(ac);
  std::set<Instruction *> done;
  for (Instruction *ac : casts) {
    std::vector<Instruction *> work{ac};
    while (!work.empty()) {
      Instruction *I = work.back(); work.pop_back();
      for (User *u : I->users())
        if (auto *J = dyn_cast<Instruction>(u); J && (isa<GetElementPtrInst>(J) || isa<PHINode>(J) || isa<SelectInst>(J)) &&
                                                J->getType()->isPointerTy() && J->getType()->getPointerAddressSpace() != 3 && done.insert(J).second) {
          J->mutateType(p3); work.push_back(J);
        }
    }
    for (Use &U : make_early_inc_range(ac->uses())) U.set(g);
    ac->eraseFromParent();
  }
}

// as2 (Metal constant) values become as1 (global): NVVM has no as2; constant buffers are read through LDG
void normalizeAddressSpaces(Ctx &X, Function *F) {
  auto *p1 = PointerType::get(X.C, 1);
  std::vector<Instruction *> fix;
  for (Instruction &I : instructions(F)) {
    for (Use &U : I.operands()) {
      Value *v = U.get();
      if (auto *pt = dyn_cast<PointerType>(v->getType()))
        if (pt->getAddressSpace() == 2 && isa<Constant>(v)) {
          auto *c = cast<Constant>(v);
          if (c->isNullValue()) U.set(ConstantPointerNull::get(p1));
          else if (isa<UndefValue>(c)) U.set(UndefValue::get(p1));
          else fail("legalization", "a constant pointer into the constant address space");
        }
    }
    if (auto *pt = dyn_cast<PointerType>(I.getType()); pt && pt->getAddressSpace() == 2) I.mutateType(p1);
    if (auto *ci = dyn_cast<CallInst>(&I))
      if (Function *g = ci->getCalledFunction(); g && g->isIntrinsic()) fix.push_back(ci);
  }
  // casts that the retyping made no-ops (a storage buffer's addrspace(1) base cast to the constant space)
  std::vector<Instruction *> noop;
  for (Instruction &I : instructions(F))
    if (auto *ac = dyn_cast<AddrSpaceCastInst>(&I); ac && ac->getSrcTy() == ac->getDestTy()) noop.push_back(ac);
  for (Instruction *I : noop) { I->replaceAllUsesWith(I->getOperand(0)); I->eraseFromParent(); }
  // overloaded intrinsics (memcpy/memset/lifetime ...) whose pointer operands changed space: re-declare
  for (Instruction *I : fix) {
    auto *ci = cast<CallInst>(I); Function *g = ci->getCalledFunction();
    SmallVector<Type *, 4> tys;
    if (!Intrinsic::getIntrinsicSignature(g, tys)) continue;
    bool changed = false;
    SmallVector<Type *, 4> nt;
    for (Type *t : tys) { if (auto *pt = dyn_cast<PointerType>(t); pt && pt->getAddressSpace() == 2) { nt.push_back(p1); changed = true; } else nt.push_back(t); }
    // the operand types already changed: derive the overload from the operands instead
    if (!changed) {
      bool opChanged = false;
      for (Value *a : ci->args()) if (auto *pt = dyn_cast<PointerType>(a->getType()); pt && pt->getAddressSpace() == 1) opChanged = true;
      if (!opChanged) continue;
    }
    Intrinsic::ID id = g->getIntrinsicID();
    if (id == Intrinsic::memcpy || id == Intrinsic::memmove) nt = {ci->getArgOperand(0)->getType(), ci->getArgOperand(1)->getType(), ci->getArgOperand(2)->getType()};
    else if (id == Intrinsic::memset) nt = {ci->getArgOperand(0)->getType(), ci->getArgOperand(2)->getType()};
    else if (id == Intrinsic::lifetime_start || id == Intrinsic::lifetime_end) nt = {ci->getArgOperand(1)->getType()};
    else continue;
    ci->setCalledFunction(Intrinsic::getOrInsertDeclaration(&X.M, id, nt));
  }
}
// roots: pointer values that point at byte 0 of a block (the storage-buffer base GEPs, the original threadgroup
// globals); every pointer derived from them through GEP/phi/select is tracked
void lowerWordAccess(Ctx &X, Function *F, const std::map<Value *, WordBlock> &roots) {
  if (roots.empty()) return;
  const DataLayout &DL = F->getParent()->getDataLayout();
  IRBuilder<> &B = X.B;
  Type *i32 = B.getInt32Ty();
  std::map<Value *, const WordBlock *> buf;  // tracked pointer -> its block
  std::map<Value *, Value *> off;            // tracked pointer -> i32 byte offset into its block
  std::vector<Value *> work;
  std::vector<ICmpInst *> cmps;              // comparisons of tracked pointers
  for (auto &kv : roots) { buf[kv.first] = &kv.second; off[kv.first] = B.getInt32(0); work.push_back(kv.first); }
  auto bad = [](Instruction *I, const Twine &why) {
    std::string t; raw_string_ostream os(t); I->print(os);
    fail("resource", "storage-buffer or threadgroup pointer " + why + ": " + StringRef(os.str()).trim().substr(0, 160));
  };
  while (!work.empty()) {
    Value *p = work.back(); work.pop_back();
    for (User *u : p->users()) {
      auto *I = dyn_cast<Instruction>(u);
      if (!I) fail("resource", "storage-buffer or threadgroup pointer used by a constant");
      if (I->getFunction() != F) bad(I, "used outside the entry point");
      bool ptrResult = isa<GetElementPtrInst>(I) || isa<PHINode>(I) || isa<SelectInst>(I);
      if (auto *sel = dyn_cast<SelectInst>(I); sel && sel->getCondition() == p) bad(I, "used as a condition");
      if (auto *g = dyn_cast<GetElementPtrInst>(I); g && g->getPointerOperand() != p) bad(I, "used as a GEP index");
      if (ptrResult) {
        auto it = buf.find(I);
        if (it != buf.end()) { if (it->second != buf[p]) bad(I, "mixes two blocks"); continue; }
        buf[I] = buf[p]; work.push_back(I);
      } else if (auto *ld = dyn_cast<LoadInst>(I)) {
        if (ld->isAtomic() && buf[p]->as != 3) bad(I, "with an atomic load");
      } else if (auto *st = dyn_cast<StoreInst>(I)) {
        if (st->getValueOperand() == p) bad(I, "stored to memory");
        if (st->isAtomic() && buf[p]->as != 3) bad(I, "with an atomic store");
      } else if (auto *rmw = dyn_cast<AtomicRMWInst>(I); rmw && buf[p]->as == 3) {
        // threadgroup atomics on an aligned word (see below); an op without a measured form is refused where it is lowered
        if (rmw->getValOperand() == p) bad(I, "stored to memory");
      } else if (auto *cx = dyn_cast<AtomicCmpXchgInst>(I); cx && buf[p]->as == 3) {
        if (cx->getNewValOperand() == p || cx->getCompareOperand() == p) bad(I, "stored to memory");
      } else if (auto *cmp = dyn_cast<ICmpInst>(I)) {
        // a comparison of two pointers (a select of pointers compared with another, Apple's compiler keeps these):
        // their offsets, once every operand is known (below)
        if (std::find(cmps.begin(), cmps.end(), cmp) == cmps.end()) cmps.push_back(cmp);
      } else bad(I, "used by an unsupported instruction");
    }
  }
  // every incoming value of a tracked phi/select must itself be tracked (one buffer)
  for (auto &kv : buf) {
    if (auto *phi = dyn_cast<PHINode>(kv.first)) {
      for (Value *v : phi->incoming_values()) if (!buf.count(v) || buf[v] != kv.second) bad(phi, "merged with another pointer");
    } else if (auto *sel = dyn_cast<SelectInst>(kv.first)) {
      for (Value *v : {sel->getTrueValue(), sel->getFalseValue()}) if (!buf.count(v) || buf[v] != kv.second) bad(sel, "selected with another pointer");
    }
  }
  // byte offsets: phis first (empty), then GEPs/selects in reverse post-order, then the phis' incoming offsets
  for (auto &kv : buf)
    if (auto *phi = dyn_cast<PHINode>(kv.first)) {
      B.SetInsertPoint(phi);
      off[phi] = B.CreatePHI(i32, phi->getNumIncomingValues(), phi->getName() + ".off");
    }
  ReversePostOrderTraversal<Function *> rpo(F);
  for (BasicBlock *BB : rpo)
    for (Instruction &I : *BB) {
      if (!buf.count(&I) || isa<PHINode>(&I) || roots.count(&I)) continue;
      B.SetInsertPoint(&I);
      if (auto *g = dyn_cast<GetElementPtrInst>(&I)) {
        Value *base = off.at(g->getPointerOperand());
        Value *d = B.CreateTrunc(emitGEPOffset(&B, DL, g), i32);
        off[g] = B.CreateAdd(base, d, g->getName() + ".off");
      } else if (auto *sel = dyn_cast<SelectInst>(&I)) {
        off[sel] = B.CreateSelect(sel->getCondition(), off.at(sel->getTrueValue()), off.at(sel->getFalseValue()), sel->getName() + ".off");
      }
    }
  for (auto &kv : buf)
    if (auto *phi = dyn_cast<PHINode>(kv.first))
      for (unsigned i = 0; i < phi->getNumIncomingValues(); ++i)
        cast<PHINode>(off[phi])->addIncoming(off.at(phi->getIncomingValue(i)), phi->getIncomingBlock(i));
  // pointer comparisons: in one block, the same comparison of the byte offsets (pointer predicates are unsigned, and
  // so are offsets into one block); two distinct blocks, or a block and null, are different objects
  for (ICmpInst *cmp : cmps) {
    Value *l = cmp->getOperand(0), *r = cmp->getOperand(1), *v = nullptr;
    bool lt = buf.count(l), rt = buf.count(r);
    B.SetInsertPoint(cmp);
    if (lt && rt && buf[l] == buf[r]) v = B.CreateICmp(cmp->getPredicate(), off.at(l), off.at(r));
    else if (cmp->isEquality() && ((lt && rt) || (lt && isa<ConstantPointerNull>(r)) || (rt && isa<ConstantPointerNull>(l))))
      v = B.getInt1(cmp->getPredicate() == ICmpInst::ICMP_NE);
    else bad(cmp, "compared with a pointer outside its block");
    if (auto *vt = dyn_cast<VectorType>(cmp->getType())) v = B.CreateVectorSplat(vt->getElementCount(), v);
    cmp->replaceAllUsesWith(v); cmp->eraseFromParent();
  }
  // the typed accesses, in the forms NVIDIA's own lowering emits (seen in its GLSL/SPIR-V GLVCs):
  //   storage buffer: accesschain._p1_i._p1.<S>.3_i(@b, %S undef, 0, 0, i), load_i_p1_i, store_p1_i_i
  //   threadgroup:    accesschain._p3_i._p3._a<N>_i.2_i(@g, [N x i32] undef, 0, i), load_i_p3_i, store_p3_i_i
  auto word = [&](const WordBlock *w, Value *idx) -> Value * {
    GlobalVariable *g = w->g; Type *T = g->getValueType();
    if (w->as == 1) {
      auto *st = cast<StructType>(T);
      auto f = X.decl("nv.glv.accesschain._p1_i._p1." + st->getName().str() + ".3_i", g->getType(), {g->getType(), st, i32, i32, i32});
      return B.CreateCall(f, {g, UndefValue::get(st), B.getInt32(0), B.getInt32(0), w->half ? B.CreateShl(idx, 1) : idx});
    }
    std::string n = "nv.glv.accesschain._p3_i._p3._a" + std::to_string(cast<ArrayType>(T)->getNumElements()) + "_i.2_i";
    auto f = X.decl(n, g->getType(), {g->getType(), T, i32, i32});
    return B.CreateCall(f, {g, UndefValue::get(T), B.getInt32(0), idx});
  };
  auto loadWord = [&](const WordBlock *w, Value *idx) -> Value * {
    Value *p = word(w, idx);
    auto f = X.decl("nv.glv.load_i_p" + std::to_string(w->as) + "_i", i32, {p->getType(), i32, i32, i32, i32, i32});
    return B.CreateCall(f, {p, B.getInt32(0), B.getInt32(0x7fffffff), B.getInt32(0), B.getInt32(0), UndefValue::get(i32)});
  };
  auto storeWord = [&](const WordBlock *w, Value *idx, Value *v) {
    Value *p = word(w, idx);
    auto f = X.decl("nv.glv.store_p" + std::to_string(w->as) + "_i_i", B.getVoidTy(), {p->getType(), i32, i32, i32, i32, i32, i32});
    B.CreateCall(f, {p, v, B.getInt32(0), B.getInt32(0x7fffffff), B.getInt32(0), B.getInt32(0), UndefValue::get(i32)});
  };
  // an aligned halfword store (MetalTest's tessFactors: half tessellation factors) in the form NVIDIA's own lowering
  // gives 16-bit storage (n7 capture 078, the same shader through SPIR-V): an access chain to a half element, then
  //   store_p1_h_h_i(ptr, half v, 2, INT_MAX, 2, 0, undef)
  // The compiler places an element by the stride of the global's own type, not by the type operand of the chain (a
  // { [0 x half] } operand on the { [0 x i32] } block stored at 4 bytes per index), so a block with a halfword store
  // is retyped { [0 x half] } below and its word chains index 2 * word: same bytes, same 32-bit accesses.
  auto storeHalf = [&](const WordBlock *w, Value *hidx, Value *v) {
    GlobalVariable *g = w->g; auto *st = cast<StructType>(g->getValueType()); Type *h = B.getHalfTy();
    auto f = X.decl("nv.glv.accesschain._p1_h._p1." + st->getName().str() + ".3_i", g->getType(), {g->getType(), st, i32, i32, i32});
    Value *p = B.CreateCall(f, {g, UndefValue::get(st), B.getInt32(0), B.getInt32(0), hidx});
    Value *hv = v->getType()->isHalfTy() ? v : B.CreateBitCast(v->getType()->isIntegerTy(16) ? v : B.CreateBitCast(v, B.getInt16Ty()), h);
    auto fs = X.decl("nv.glv.store_p1_h_h_i", B.getVoidTy(), {p->getType(), h, i32, i32, i32, i32, i32});
    B.CreateCall(fs, {p, hv, B.getInt32(2), B.getInt32(0x7fffffff), B.getInt32(2), B.getInt32(0), UndefValue::get(i32)});
  };
  auto wordsType = [&](Type *t, Instruction *I) -> unsigned {
    if (t->isPointerTy() || t->isAggregateType() || (t->isVectorTy() && t->getScalarType()->isPointerTy())) bad(I, "loads or stores a pointer or aggregate");
    uint64_t n = DL.getTypeStoreSize(t);
    if (DL.getTypeSizeInBits(t) != n * 8) bad(I, "accesses a type with padding bits");
    return (unsigned)n;
  };
  auto fromWords = [&](std::vector<Value *> &w, Type *t) -> Value * {
    if (w.size() == 1) return t == i32 ? w[0] : B.CreateBitCast(w[0], t);
    Value *v = UndefValue::get(FixedVectorType::get(i32, w.size()));
    for (unsigned k = 0; k < w.size(); ++k) v = B.CreateInsertElement(v, w[k], k);
    return B.CreateBitCast(v, t);
  };
  // in program order (not the pointer-keyed map's), so that the output is the same on every run
  std::vector<Instruction *> mem;
  for (Instruction &I : instructions(F))
    if ((isa<LoadInst>(&I) && buf.count(cast<LoadInst>(&I)->getPointerOperand())) ||
        (isa<StoreInst>(&I) && buf.count(cast<StoreInst>(&I)->getPointerOperand())))
      mem.push_back(&I);
  // storage buffers with a halfword store: retype the block { [0 x half] } (see storeHalf)
  for (Instruction *I : mem) {
    auto *st = dyn_cast<StoreInst>(I);
    if (!st) continue;
    const WordBlock *w = buf[st->getPointerOperand()];
    if (DL.getTypeStoreSize(st->getValueOperand()->getType()) != 2 || st->getAlign().value() < 2 || w->half) continue;
    if (w->as != 1) continue;   // threadgroup: retyped to 16/8-bit units below
    GlobalVariable *old = w->g;
    auto *ht = StructType::create(X.C, {ArrayType::get(B.getHalfTy(), 0)}, cast<StructType>(old->getValueType())->getName().str() + "H");
    auto *ng = new GlobalVariable(*F->getParent(), ht, false, old->getLinkage(), UndefValue::get(ht), "", old, GlobalValue::NotThreadLocal, 1);
    ng->takeName(old); ng->setAlignment(old->getAlign());
    old->replaceAllUsesWith(ng);
    for (auto &kv : X.ssboG) if (kv.second == old) kv.second = ng;
    for (Res &r : X.res) if (r.glob == ng->getName()) r.comp = "f16";  // records: half elements, stride 2
    old->eraseFromParent();
    for (auto &kv : buf) if (kv.second->g == old) { kv.second->g = ng; kv.second->half = true; }
  }
  // threadgroup blocks with a store narrower than an aligned word (Metal threadgroup half/short/char data): NVIDIA's own
  // lowering of shared float16_t / uint16_t / uint8_t arrays (its GLSL GLVC, 2026-12-04) types them [N x half|i16|i8]
  // and reaches them by accesschain._p3_i8._p3._a<N>_i8.2_i + load_i8_p3_i / store_p3_i8_i (i16 likewise), and the
  // compiler strides a chain by the global's own element type: so such a block is retyped to the smallest unit any of
  // its accesses needs (the least of size and alignment) and every access becomes whole units of it: STS.U8/U16,
  // never a read-modify-write of a word another thread may be writing.
  std::map<const WordBlock *, unsigned> unit;
  auto accType = [](Instruction *I) { return isa<LoadInst>(I) ? I->getType() : cast<StoreInst>(I)->getValueOperand()->getType(); };
  auto accPtr = [](Instruction *I) { return isa<LoadInst>(I) ? cast<LoadInst>(I)->getPointerOperand() : cast<StoreInst>(I)->getPointerOperand(); };
  auto accAlign = [](Instruction *I) { return isa<LoadInst>(I) ? cast<LoadInst>(I)->getAlign().value() : cast<StoreInst>(I)->getAlign().value(); };
  auto unitOf = [&](Instruction *I) -> unsigned {
    uint64_t m = std::min<uint64_t>(DL.getTypeStoreSize(accType(I)), accAlign(I));
    return m >= 4 ? 4 : m >= 2 ? 2 : 1;
  };
  for (Instruction *I : mem)
    if (isa<StoreInst>(I) && buf[accPtr(I)]->as == 3 && unitOf(I) < 4) unit[buf[accPtr(I)]] = 4;
  for (Instruction *I : mem)
    if (auto it = unit.find(buf[accPtr(I)]); it != unit.end()) it->second = std::min(it->second, unitOf(I));
  for (auto &[w, u] : unit) {
    GlobalVariable *old = w->g;
    uint64_t bytes = DL.getTypeAllocSize(old->getValueType());
    auto *at = ArrayType::get(B.getIntNTy(8 * u), bytes / u);
    auto *ng = new GlobalVariable(*F->getParent(), at, false, old->getLinkage(), UndefValue::get(at), "", old,
                                  GlobalValue::NotThreadLocal, 3);
    ng->takeName(old); ng->setAlignment(old->getAlign());
    old->replaceAllUsesWith(ng); old->eraseFromParent();
    w->g = ng; w->unit = u;
  }
  auto unitPtr = [&](const WordBlock *w, Value *idx) -> Value * {
    GlobalVariable *g = w->g; auto *T = cast<ArrayType>(g->getValueType()); std::string e = "i" + std::to_string(8 * w->unit);
    auto f = X.decl("nv.glv.accesschain._p3_" + e + "._p3._a" + std::to_string(T->getNumElements()) + "_" + e + ".2_i", g->getType(),
                    {g->getType(), T, i32, i32});
    return B.CreateCall(f, {g, UndefValue::get(T), B.getInt32(0), idx});
  };
  // the accesses of a retyped threadgroup block, in units
  auto unitAccess = [&](Instruction *I, const WordBlock *w, Value *o) {
    Type *t = accType(I); unsigned n = wordsType(t, I), u = w->unit;
    if (n % u) bad(I, "accesses a size that is not whole units of its threadgroup block");
    Type *ut = B.getIntNTy(8 * u); std::string e = "i" + std::to_string(8 * u);
    Value *idx = u == 1 ? o : B.CreateLShr(o, 1);
    unsigned k = n / u;
    if (auto *ld = dyn_cast<LoadInst>(I)) {
      auto f = X.decl("nv.glv.load_" + e + "_p3_i", ut, {w->g->getType(), i32, i32, i32, i32, i32});
      std::vector<Value *> v;
      for (unsigned j = 0; j < k; ++j)
        v.push_back(B.CreateCall(f, {unitPtr(w, B.CreateAdd(idx, B.getInt32(j))), B.getInt32(0), B.getInt32(0x7fffffff),
                                     B.getInt32(0), B.getInt32(0), UndefValue::get(i32)}));
      Value *r = v[0];
      if (k > 1) { r = UndefValue::get(FixedVectorType::get(ut, k)); for (unsigned j = 0; j < k; ++j) r = B.CreateInsertElement(r, v[j], j); }
      r = B.CreateBitCast(r, t);
      ld->replaceAllUsesWith(r); ld->eraseFromParent();
    } else {
      auto *st = cast<StoreInst>(I);
      auto f = X.decl("nv.glv.store_p3_" + e + "_i", B.getVoidTy(), {w->g->getType(), ut, i32, i32, i32, i32, i32});
      Value *v = B.CreateBitCast(st->getValueOperand(), k > 1 ? (Type *)FixedVectorType::get(ut, k) : ut);
      for (unsigned j = 0; j < k; ++j)
        B.CreateCall(f, {unitPtr(w, B.CreateAdd(idx, B.getInt32(j))), k > 1 ? B.CreateExtractElement(v, j) : v, B.getInt32(0),
                         B.getInt32(0x7fffffff), B.getInt32(0), B.getInt32(0), UndefValue::get(i32)});
      st->eraseFromParent();
    }
  };
  // threadgroup atomics (Metal's atomic_uint / atomic_int in threadgroup memory): the form NVIDIA's own lowering gives a
  // GLSL atomic on shared (results/*/dialect/b_sh_atomic, and pb49 on 12-dic, K1 22:45: 52 shaders, buffer and shared give
  // the same words, a used and an ignored result give the same call): an access chain to the word and
  //   nv.glv.atomic_p3_i(ptr, value, (op << 16) | 1, undef)   -> the old value
  //   nv.glv.atomic_p3_i(ptr, new,   (14 << 16) | 1, compare) -> the old value                     (compare-and-swap)
  // op: xchg 0, add 1, and 3, or 5, xor 6, signed max 7, signed min 8, unsigned max 9, unsigned min 10, cas 14 (pb49).
  // Ops 2 and 4 were not seen and sub is an add of the negation; float and 64-bit forms are not measured for shared memory.
  // A relaxed atomic load or store of an aligned word is the word's plain load or store (a 32-bit shared access is
  // single-copy atomic). Only the forms measured are accepted.
  std::vector<AtomicRMWInst *> rmws;
  std::vector<AtomicCmpXchgInst *> cxs;
  for (Instruction &I : instructions(F)) {
    if (auto *r = dyn_cast<AtomicRMWInst>(&I); r && buf.count(r->getPointerOperand())) rmws.push_back(r);
    if (auto *c = dyn_cast<AtomicCmpXchgInst>(&I); c && buf.count(c->getPointerOperand())) cxs.push_back(c);
  }
  auto tgAtomic = [&](Instruction *r, Value *ptrOp, Value *v, unsigned op, Value *cmp) {
    const WordBlock *w = buf[ptrOp];
    B.SetInsertPoint(r);
    Value *pt = word(w, B.CreateLShr(off[ptrOp], 2));
    auto f = X.decl("nv.glv.atomic_p3_i", i32, {pt->getType(), i32, i32, i32});
    return B.CreateCall(f, {pt, v, B.getInt32(op << 16 | 1), cmp ? cmp : (Value *)UndefValue::get(i32)});
  };
  for (AtomicRMWInst *r : rmws) {
    const WordBlock *w = buf[r->getPointerOperand()];
    if (w->unit < 4) bad(r, "atomic on a threadgroup block that has sub-word accesses");
    if (!r->getType()->isIntegerTy(32) || r->getAlign().value() < 4) bad(r, "atomic that is not an aligned 32-bit integer");
    unsigned op;
    switch (r->getOperation()) {
      case AtomicRMWInst::Xchg: op = 0; break;
      case AtomicRMWInst::Add: case AtomicRMWInst::Sub: op = 1; break;
      case AtomicRMWInst::And: op = 3; break;
      case AtomicRMWInst::Or: op = 5; break;
      case AtomicRMWInst::Xor: op = 6; break;
      case AtomicRMWInst::Max: op = 7; break;
      case AtomicRMWInst::Min: op = 8; break;
      case AtomicRMWInst::UMax: op = 9; break;
      case AtomicRMWInst::UMin: op = 10; break;
      default: bad(r, "atomic op without a measured threadgroup form (add, sub, and, or, xor, xchg, min, max, cmpxchg on 32-bit integers)"); return;
    }
    B.SetInsertPoint(r);
    Value *v = r->getValOperand();
    if (r->getOperation() == AtomicRMWInst::Sub) v = B.CreateNeg(v);
    Value *old = tgAtomic(r, r->getPointerOperand(), v, op, nullptr);
    r->replaceAllUsesWith(old);
    r->eraseFromParent();
  }
  for (AtomicCmpXchgInst *c : cxs) {
    const WordBlock *w = buf[c->getPointerOperand()];
    if (w->unit < 4) bad(c, "atomic on a threadgroup block that has sub-word accesses");
    if (!c->getCompareOperand()->getType()->isIntegerTy(32) || c->getAlign().value() < 4) bad(c, "atomic that is not an aligned 32-bit integer");
    Value *old = tgAtomic(c, c->getPointerOperand(), c->getNewValOperand(), 14, c->getCompareOperand());
    Value *ok = B.CreateICmpEQ(old, c->getCompareOperand());
    Value *agg = B.CreateInsertValue(B.CreateInsertValue(UndefValue::get(c->getType()), old, 0), ok, 1);
    c->replaceAllUsesWith(agg);
    c->eraseFromParent();
  }
  for (Instruction *I : mem) {
    B.SetInsertPoint(I);
    if (const WordBlock *w = buf[accPtr(I)]; w->as == 3 && w->unit < 4) { unitAccess(I, w, off[accPtr(I)]); continue; }
    if (auto *ld = dyn_cast<LoadInst>(I)) {
      const WordBlock *g = buf[ld->getPointerOperand()]; Value *o = off[ld->getPointerOperand()];
      Type *t = ld->getType(); unsigned n = wordsType(t, I);
      Value *idx = B.CreateLShr(o, 2), *r;
      if (n < 4) {  // 1 or 2 bytes inside one word
        Value *w = loadWord(g, idx), *sh = B.CreateShl(B.CreateAnd(o, 3), 3);
        r = B.CreateTrunc(B.CreateLShr(w, sh), B.getIntNTy(n * 8));
        if (r->getType() != t) r = B.CreateBitCast(r, t);
      } else {
        if (n % 4) bad(I, "loads a size that is not a whole number of words");
        std::vector<Value *> w;
        bool aligned = ld->getAlign().value() >= 4;
        Value *sh = aligned ? nullptr : B.CreateShl(B.CreateAnd(o, 3), 3);
        Value *prev = aligned ? nullptr : loadWord(g, idx);
        for (unsigned k = 0; k < n / 4; ++k) {
          Value *ik = B.CreateAdd(idx, B.getInt32(k));
          if (aligned) { w.push_back(loadWord(g, ik)); continue; }
          Value *next = loadWord(g, B.CreateAdd(ik, B.getInt32(1)));
          w.push_back(B.CreateIntrinsic(Intrinsic::fshr, {i32}, {next, prev, sh}));  // bytes [o, o+4) of the pair
          prev = next;
        }
        r = fromWords(w, t);
      }
      ld->replaceAllUsesWith(r); ld->eraseFromParent();
    } else {
      auto *st = cast<StoreInst>(I);
      const WordBlock *g = buf[st->getPointerOperand()]; Value *o = off[st->getPointerOperand()];
      Value *v = st->getValueOperand(); unsigned n = wordsType(v->getType(), I);
      if (n == 2 && st->getAlign().value() >= 2) {  // one aligned halfword: the driver's 16-bit storage form
        storeHalf(g, B.CreateLShr(o, 1), v);
        st->eraseFromParent();
        continue;
      }
      if (n % 4 || st->getAlign().value() < 4) bad(I, "stores less than an aligned 32-bit word or halfword (needs 8-bit storage)");
      Value *idx = B.CreateLShr(o, 2);
      Value *wv = n == 4 ? (v->getType() == i32 ? v : B.CreateBitCast(v, i32)) : B.CreateBitCast(v, FixedVectorType::get(i32, n / 4));
      for (unsigned k = 0; k < n / 4; ++k)
        storeWord(g, B.CreateAdd(idx, B.getInt32(k)), n == 4 ? wv : B.CreateExtractElement(wv, k));
      st->eraseFromParent();
    }
  }
  // the pointer values are dead now (the roots that are globals are erased by the caller)
  std::vector<Instruction *> dead;
  for (auto &kv : buf) if (auto *I = dyn_cast<Instruction>(kv.first)) dead.push_back(I);
  for (Instruction *I : dead) I->replaceAllUsesWith(PoisonValue::get(I->getType()));
  for (Instruction *I : dead) I->eraseFromParent();
}

// ---- S3 graphics key twin (pb21-pb24) ----
// The driver takes a vertex binary's donated key only if it was made next to a fragment shader that reads, live, the
// very components this fragment reads. Which those are is read from an optimized clone of the module (the module that
// is written is not touched): each surviving llvm.nvvm.read.attribute call, and the components its users extract.
// elementwise: also follow lane-for-lane vector operations (the tessellation evaluation stage does its interpolation on whole
// control point vectors; a fragment shader's inputs are taken as before, where those operations count as reading everything)
bool elementwiseCall(const CallInst *c) {
  switch (c->getIntrinsicID()) {
  case Intrinsic::fma: case Intrinsic::fmuladd: case Intrinsic::fabs: case Intrinsic::minnum: case Intrinsic::maxnum:
  case Intrinsic::minimum: case Intrinsic::maximum: case Intrinsic::copysign: case Intrinsic::sqrt: case Intrinsic::floor:
  case Intrinsic::ceil: case Intrinsic::trunc: case Intrinsic::rint: case Intrinsic::round: case Intrinsic::exp2:
  case Intrinsic::log2: case Intrinsic::sin: case Intrinsic::cos: case Intrinsic::pow: return true;
  default: return false;
  }
}

unsigned usedComponents(Value *v, unsigned n, int depth, bool elementwise) {
  unsigned m = 0, all = (1u << n) - 1;
  for (User *u : v->users()) {
    if (elementwise && depth < 12 && u->getType()->isVectorTy() && cast<FixedVectorType>(u->getType())->getNumElements() == n &&
        (isa<BinaryOperator>(u) || isa<UnaryOperator>(u) || isa<CastInst>(u) || isa<FCmpInst>(u) || isa<ICmpInst>(u) ||
         isa<SelectInst>(u) ||
         (isa<CallInst>(u) && elementwiseCall(cast<CallInst>(u))))) {
      if (cast<Instruction>(u)->use_empty()) continue;
      m |= usedComponents(u, n, depth + 1, true);
      continue;
    }
    if (auto *ie = dyn_cast<InsertElementInst>(u); ie && elementwise && depth < 12 && ie->getOperand(0) == v) {
      // float4(v.xy, a, b): the lane written over is not read from v (tf1, research/webgl/msl fix)
      if (ie->use_empty()) continue;
      unsigned sub = usedComponents(ie, n, depth + 1, true);
      if (auto *ci = dyn_cast<ConstantInt>(ie->getOperand(2))) sub &= ~(1u << ci->getZExtValue());
      m |= sub;
      continue;
    }
    if (auto *ee = dyn_cast<ExtractElementInst>(u)) {
      if (ee->use_empty()) continue;
      if (auto *ci = dyn_cast<ConstantInt>(ee->getIndexOperand())) m |= 1u << ci->getZExtValue(); else return all;
    } else if (auto *sv = dyn_cast<ShuffleVectorInst>(u)) {
      if (sv->use_empty()) continue;
      unsigned sub = depth < 8 ? usedComponents(sv, cast<FixedVectorType>(sv->getType())->getNumElements(), depth + 1, elementwise) : ~0u;
      ArrayRef<int> mask = sv->getShuffleMask();
      for (unsigned i = 0; i < mask.size(); ++i)
        if ((sub >> i & 1) && mask[i] >= 0) { if (sv->getOperand(0) == v && (unsigned)mask[i] < n) m |= 1u << mask[i];
                                             else if (sv->getOperand(1) == v && (unsigned)mask[i] >= n) m |= 1u << (mask[i] - n); }
    } else if (isa<CastInst>(u) && u->getType()->isVectorTy() && depth < 8) {
      m |= usedComponents(u, n, depth + 1, elementwise);
    } else if (!cast<Instruction>(u)->use_empty() || cast<Instruction>(u)->mayHaveSideEffects()) return all;
  }
  return m & all;
}

}  // namespace a2n
