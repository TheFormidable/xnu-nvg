// constexpr samplers and tables of them.
#include "translation.h"

namespace a2n {

void Translation::lowerStaticSamplers() {
  // a module-local global nobody reads whose initializer names a sampler state (QuartzCore of macOS 12 and 13:
  // @_ZL14unused_sampler = internal constant %"struct.metal::sampler" { ptr addrspace(2) @__air_sampler_state }) is
  // the only constant expression over that state: dead, so it goes, and with it what it alone kept alive
  std::function<bool(const Constant *)> namesState = [&](const Constant *c) {
    if (auto *gv = dyn_cast<GlobalVariable>(c)) return gv->getName().starts_with("__air_sampler_state");
    for (const Use &o : c->operands()) if (auto *k = dyn_cast<Constant>(o.get()); k && namesState(k)) return true;
    return false;
  };
  bool dead = false;
  for (GlobalVariable &g : make_early_inc_range(M.globals()))
    if (g.hasLocalLinkage() && g.use_empty() && g.hasInitializer() && namesState(g.getInitializer())) { g.eraseFromParent(); dead = true; }
  if (dead) for (GlobalVariable &g : M.globals()) if (g.getName().starts_with("__air_sampler_state")) g.removeDeadConstantUsers();
  // a program-scope table of constexpr samplers (constant sampler t[n] = {...}): each load of an entry becomes the
  // selection of its sampler state by the index, so every use below is an instruction (S10, audit3 s10_samplers)
  for (GlobalVariable &g : make_early_inc_range(M.globals())) {
    if (g.getAddressSpace() != 2 || !g.hasInitializer() || g.getName().starts_with("__air_sampler_state")) continue;
    auto *ca = dyn_cast<ConstantArray>(g.getInitializer());
    if (!ca || !ca->getNumOperands()) continue;
    std::vector<Constant *> st;   // each entry's sampler state
    for (Use &e : ca->operands()) {
      Constant *c = cast<Constant>(e.get());
      if (auto *cs = dyn_cast<ConstantStruct>(c); cs && cs->getNumOperands() == 1) c = cs->getOperand(0);
      auto *sg = dyn_cast<GlobalVariable>(c->stripPointerCasts());
      if (!sg || !sg->getName().starts_with("__air_sampler_state")) { st.clear(); break; }
      st.push_back(sg);
    }
    if (st.empty()) continue;
    std::vector<GetElementPtrInst *> geps;
    for (User *u : make_early_inc_range(g.users())) {
      if (auto *ce = dyn_cast<ConstantExpr>(u))
        for (User *cu : make_early_inc_range(ce->users()))
          if (auto *ci = dyn_cast<Instruction>(cu)) {
            Instruction *ni = ce->getAsInstruction(); ni->insertBefore(ci); ci->replaceUsesOfWith(ce, ni);
            if (auto *gi = dyn_cast<GetElementPtrInst>(ni)) geps.push_back(gi);
          }
      if (auto *gi = dyn_cast<GetElementPtrInst>(u)) geps.push_back(gi);
    }
    for (GetElementPtrInst *gi : geps) {
      if (gi->getPointerOperand() != &g) continue;
      // [n x {ptr}] at (0, i[, 0]) or [n x ptr] at (0, i)
      if (gi->getNumIndices() < 2 || gi->getNumIndices() > 3 || !isa<ConstantInt>(gi->getOperand(1)) || !cast<ConstantInt>(gi->getOperand(1))->isZero()) continue;
      if (gi->getNumIndices() == 3 && (!isa<ConstantInt>(gi->getOperand(3)) || !cast<ConstantInt>(gi->getOperand(3))->isZero())) continue;
      Value *idx = gi->getOperand(2);
      for (User *lu : make_early_inc_range(gi->users())) {
        auto *li = dyn_cast<LoadInst>(lu);
        if (!li || !li->getType()->isPointerTy()) fail("legalization", "a constexpr sampler table entry used other than loaded");
        IRBuilder<> lb(li);
        Value *v = ConstantExpr::getPointerCast(st.back(), li->getType());
        for (size_t k = st.size() - 1; k-- > 0;)
          v = lb.CreateSelect(lb.CreateICmpEQ(idx, ConstantInt::get(idx->getType(), k)),
                              ConstantExpr::getPointerCast(st[k], li->getType()), v);
        li->replaceAllUsesWith(v); li->eraseFromParent();
      }
      if (gi->use_empty()) gi->eraseFromParent();
    }
    g.removeDeadConstantUsers();
    if (g.use_empty()) g.eraseFromParent();
  }
  // constexpr samplers: each __air_sampler_state global becomes a static sampler slot
  {
    unsigned k = 0;
    for (GlobalVariable &g : make_early_inc_range(M.globals())) {
      if (!g.getName().starts_with("__air_sampler_state")) continue;
      g.removeDeadConstantUsers();   // the entries of a sampler table erased above
      bool inEntry = false;
      for (User *u : g.users()) if (auto *ui = dyn_cast<Instruction>(u); ui && ui->getFunction() == entry) inEntry = true;
      if (!inEntry) continue;
      TexInfo s; s.slot = 16 + k++; s.dim = "sampler";
      s.handleGlobal = X.handleGlobal(X.smpG, "sampler", s.slot, nullptr);
      // the state words: [2 x i64] (Apple's compiler today), or a lone i64 / a struct or array of integers (other
      // toolchains' spellings, C-113): its integers in order, as 64-bit words
      if (g.hasInitializer()) {
        std::vector<uint64_t> ws;
        std::function<void(Constant *)> flat = [&](Constant *c) {
          if (auto *ci = dyn_cast<ConstantInt>(c)) ws.push_back(ci->getZExtValue());
          else if (auto *cd = dyn_cast<ConstantDataSequential>(c)) { if (cd->getElementType()->isIntegerTy()) for (unsigned k = 0; k < cd->getNumElements(); ++k) ws.push_back(cd->getElementAsInteger(k)); }
          else if (isa<ConstantAggregate>(c)) for (Use &o : c->operands()) flat(cast<Constant>(o.get()));
        };
        flat(g.getInitializer());
        for (unsigned w = 0; w < 2 && w < ws.size(); ++w) X.res.back().words[w] = ws[w];
      }
      int id = nextId++; X.resById[id] = s;
      for (Use &u : make_early_inc_range(g.uses())) {
        if (auto *ui = dyn_cast<Instruction>(u.getUser()); ui && ui->getFunction() != entry) continue;
        auto *I = dyn_cast<Instruction>(u.getUser());
        if (!I) fail("legalization", "a constexpr sampler used in a constant expression");
        IRBuilder<>::InsertPointGuard gd(B);
        if (auto *phi = dyn_cast<PHINode>(I)) B.SetInsertPoint(phi->getIncomingBlock(u)->getTerminator()); else B.SetInsertPoint(I);
        u.set(X.placeholderFor(id, g.getType()));
      }
      if (g.use_empty()) g.eraseFromParent();
    }
  }
}

}  // namespace a2n
