// Lowering of the air.* calls left in main_4, and what that leaves dead.
#include "lower.h"
#include "translation.h"

namespace a2n {

void Translation::lowerAirCalls() {
  // ---- lower air.* calls; refuse everything else that is not NVVM ----
  airNames = reachableAir(entry);
  if (X.metalMath && !X.mathKeep.count("div")) preciseDiv(X, entry);
  {
    Lower L(X);
    // array<sampler, n> arguments: a copy of one (memcpy into a local) reads the argument's array, and each load of an
    // entry becomes the selection of its sampler by the index
    for (auto &sa : X.smpArrays) {
      AllocaInst *A = sa.first; const std::vector<Value *> &el = sa.second;
      for (bool again = true; again;) {
        again = false;
        for (User *u : make_early_inc_range(A->users()))
          if (auto *mc = dyn_cast<MemCpyInst>(u); mc && mc->getRawSource()->stripPointerCasts() == A)
            if (auto *dst = dyn_cast<AllocaInst>(mc->getRawDest()->stripPointerCasts())) {
              mc->eraseFromParent(); dst->replaceAllUsesWith(A); dst->eraseFromParent(); again = true; break;
            }
      }
      std::vector<std::pair<Value *, Value *>> work{{A, nullptr}};   // (pointer, entry index or null for entry 0)
      for (size_t w = 0; w < work.size(); ++w) {
        auto [ptr, idx] = work[w];
        for (User *u : make_early_inc_range(ptr->users())) {
          if (auto *c = dyn_cast<CastInst>(u)) { work.push_back({c, idx}); continue; }
          if (auto *g = dyn_cast<GetElementPtrInst>(u); g && g->getPointerOperand() == ptr && !idx) {
            // (0, i[, 0]) over [n x ptr] or [n x {ptr}]
            auto zero = [&](unsigned o) { auto *c = dyn_cast<ConstantInt>(g->getOperand(o)); return c && c->isZero(); };
            if (g->getNumIndices() >= 2 && g->getNumIndices() <= 3 && zero(1) && (g->getNumIndices() == 2 || zero(3))) work.push_back({g, g->getOperand(2)});
            else if (g->getNumIndices() == 2 && zero(1) && zero(2)) work.push_back({g, nullptr});
            continue;
          }
          if (auto *li = dyn_cast<LoadInst>(u); li && li->getType()->isPointerTy()) {
            IRBuilder<> lb(li);
            Value *r = el.back();
            if (!idx) r = el[0];
            else if (auto *ki = dyn_cast<ConstantInt>(idx); ki && ki->getZExtValue() < el.size()) r = el[ki->getZExtValue()];
            else for (size_t k = el.size() - 1; k-- > 0;)
              r = lb.CreateSelect(lb.CreateICmpEQ(idx, ConstantInt::get(idx->getType(), k)), el[k], r);
            if (r->getType() != li->getType()) r = lb.CreatePointerCast(r, li->getType());
            li->replaceAllUsesWith(r); li->eraseFromParent();
          }
        }
      }
    }
    std::vector<CallInst *> calls;
    for (Instruction &I : instructions(entry)) if (auto *ci = dyn_cast<CallInst>(&I)) calls.push_back(ci);
    std::vector<std::string> pending;
    for (CallInst *ci : calls) {
      try { L.call(ci); } catch (Fail &f) { if (f.cat != "intrinsic") throw; pending.push_back(f.msg); }
    }
    for (bool again = true; again;) {   // the samplers' selects, now without users (nested ones last)
      again = false;
      for (auto &kv : L.selInfo)
        if (auto *si = dyn_cast_or_null<SelectInst>(kv.second.sel); si && si->getParent() && si->use_empty()) {
          si->eraseFromParent(); kv.second.sel = nullptr; again = true;
        }
    }
    for (auto &sa : X.smpArrays) {   // the arrays, only written now
      std::vector<Instruction *> dead;
      std::vector<Value *> ws{sa.first};
      bool other = false;
      for (size_t w = 0; w < ws.size(); ++w)
        for (User *u : ws[w]->users()) {
          auto *I = cast<Instruction>(u);
          if (isa<StoreInst>(I) && cast<StoreInst>(I)->getPointerOperand() == ws[w]) dead.push_back(I);
          else if (isa<GetElementPtrInst>(I) || isa<CastInst>(I)) { ws.push_back(I); dead.push_back(I); }
          else if (!isa<IntrinsicInst>(I)) other = true;
          else dead.push_back(I);   // lifetime markers
        }
      if (other) fail("resource", "an array<sampler, n> argument used other than to pick a sampler");
      for (auto it = dead.rbegin(); it != dead.rend(); ++it) (*it)->eraseFromParent();
      sa.first->eraseFromParent();
    }
    // a handle also stored into a local copy of its struct that nothing reads a handle back from (No Man's Sky passes
    // an argument-buffer struct by value; inlined, SROA cannot split the copy, indexed by a variable): dead stores
    auto deadCopy = [](Value *ptr) {
      auto *a = dyn_cast<AllocaInst>(getUnderlyingObject(ptr));
      if (!a) return false;
      SmallVector<Value *, 16> ws{a};
      for (size_t w = 0; w < ws.size(); ++w)
        for (User *u : ws[w]->users()) {
          if (isa<GetElementPtrInst>(u) || isa<CastInst>(u)) { ws.push_back(u); continue; }
          if (auto *l = dyn_cast<LoadInst>(u)) { if (l->getType()->isPointerTy()) return false; continue; }
          if (isa<StoreInst>(u) && cast<StoreInst>(u)->getPointerOperand() == ws[w]) continue;
          if (auto *ii = dyn_cast<IntrinsicInst>(u); ii && ii->isLifetimeStartOrEnd()) continue;
          return false;   // a call, a memcpy out of it, a pointer escaping: it may be read
        }
      return true;
    };
    for (LoadInst *ld : L.dynLoads)
      for (User *u : make_early_inc_range(ld->users()))
        if (auto *st = dyn_cast<StoreInst>(u); st && st->getValueOperand() == ld && deadCopy(st->getPointerOperand()))
          st->eraseFromParent();
    for (LoadInst *ld : L.dynLoads) {
      if (!ld->use_empty()) fail("resource", "a texture or sampler handle from an argument buffer used other than to sample");
      ld->eraseFromParent();
    }
    if (!pending.empty()) {
      std::set<std::string> u(pending.begin(), pending.end()); std::string all;
      for (auto &s : u) all += (all.empty() ? "" : "; ") + s;
      fail("intrinsic", all);
    }
  }
}

}  // namespace a2n
