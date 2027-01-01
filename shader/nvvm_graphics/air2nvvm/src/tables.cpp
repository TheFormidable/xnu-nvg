// Visible and intersection function tables, expanded before inlining.
#include "lower.h"
#include "translation.h"

namespace a2n {

void Translation::lowerVisibleTables() {
  auto &visibleArg = o.visibleArg;
  // ---- visible function tables ----
  // air.get_function_pointer_visible_function_table(table, i) gives a pointer the caller calls indirectly. NVIDIA's
  // compiler gets one function with no function pointers, so (as MetalTest's SPIR-V translator does, n7 capture
  // 099) the table is a buffer of 64-bit entries holding a function's id, 1 + its position among the visible
  // functions linked into the pipeline (--visible f,g,..; by default every !air.visible function in module order),
  // and each indirect call becomes a switch over those ids with a direct call per case, inlined later. An id that
  // names no linked function (an empty or foreign entry: undefined in Metal) gives the zero value, as there.
  if (Function *gfp = M.getFunction("air.get_function_pointer_visible_function_table")) {
    std::vector<Function *> vis;
    if (!visibleArg.empty()) {
      for (StringRef rest = visibleArg; !rest.empty();) {
        auto [item, tail] = rest.split(','); rest = tail;
        Function *f = M.getFunction(item);
        if (!f || f->isDeclaration()) fail("metadata", "--visible names no function defined here: " + item.str());
        vis.push_back(f);
      }
    } else if (NamedMDNode *nm = M.getNamedMetadata("air.visible")) {
      for (MDNode *n : nm->operands())
        if (auto *f = n->getNumOperands() && n->getOperand(0) ? dyn_cast<Function>(cast<ValueAsMetadata>(n->getOperand(0))->getValue()->stripPointerCasts()) : nullptr) vis.push_back(f);
    }
    // a pointer given to another function (RenderBox's uber_fragment: custom_effect_color takes the effect as an
    // argument): that function comes into its caller first, so that the call it makes is the pointer's own
    for (bool again = true; again;) {
      again = false;
      SmallVector<Value *, 16> reach(gfp->user_begin(), gfp->user_end());
      for (size_t i = 0; i < reach.size() && !again; ++i)
        for (User *u : reach[i]->users()) {
          if (isa<BitCastInst>(u) || isa<AddrSpaceCastInst>(u)) { reach.push_back(u); continue; }
          auto *c = dyn_cast<CallInst>(u);
          Function *callee = c ? c->getCalledFunction() : nullptr;
          if (!callee || callee->isDeclaration()) continue;
          InlineFunctionInfo info;
          if (!InlineFunction(*c, info).isSuccess()) fail("legalization", "cannot inline " + callee->getName());
          again = true;
          break;
        }
    }
    IRBuilder<> VB(C);
    for (User *u : make_early_inc_range(gfp->users())) {
      auto *ci = dyn_cast<CallInst>(u);
      if (!ci) fail("metadata", "visible function table accessor used other than by a call");
      VB.SetInsertPoint(ci);
      Value *tbl = ci->getArgOperand(0), *idx = VB.CreateZExtOrTrunc(ci->getArgOperand(1), VB.getInt64Ty());
      Value *ent = VB.CreateInBoundsGEP(VB.getInt64Ty(), tbl, idx);
      Value *id = VB.CreateTrunc(VB.CreateAlignedLoad(VB.getInt64Ty(), ent, Align(8)), VB.getInt32Ty(), "visible.id");
      std::vector<Value *> work(ci->user_begin(), ci->user_end());  // the pointer's casts and calls (calls: nulled)
      std::vector<CallInst *> calls;
      for (size_t w = 0; w < work.size(); ++w) {
        Value *x = work[w];
        if (auto *c = dyn_cast<CallInst>(x); c && c->isIndirectCall() && (c->getCalledOperand() == ci || std::find(work.begin(), work.end(), c->getCalledOperand()) != work.end())) { calls.push_back(c); work[w] = nullptr; continue; }
        if (isa<BitCastInst>(x) || isa<AddrSpaceCastInst>(x)) { for (User *uu : x->users()) work.push_back(uu); continue; }
        if (x != ci) fail("metadata", "a visible function pointer used other than to call it");
      }
      work.insert(work.begin(), ci);
      for (CallInst *c : calls) {
        // split at the call: a switch over the ids, a block per linked function of this signature, a phi
        BasicBlock *bb = c->getParent();
        BasicBlock *after = bb->splitBasicBlock(c, "visible.after");
        bb->getTerminator()->eraseFromParent();
        VB.SetInsertPoint(bb);
        BasicBlock *def = BasicBlock::Create(C, "visible.none", bb->getParent(), after);
        SwitchInst *sw = VB.CreateSwitch(id, def);
        Type *rt = c->getType();
        PHINode *phi = nullptr;
        if (!rt->isVoidTy()) { VB.SetInsertPoint(&*after->begin()); phi = VB.CreatePHI(rt, vis.size() + 1, "visible.ret"); }
        VB.SetInsertPoint(def); VB.CreateBr(after);
        if (phi) phi->addIncoming(Constant::getNullValue(rt), def);
        std::vector<Value *> args(c->arg_begin(), c->arg_end());
        for (size_t k = 0; k < vis.size(); ++k) {
          if (vis[k]->getFunctionType() != c->getFunctionType()) continue;  // another signature: never this call's target
          BasicBlock *cb = BasicBlock::Create(C, "visible." + vis[k]->getName(), bb->getParent(), after);
          VB.SetInsertPoint(cb);
          CallInst *dc = VB.CreateCall(vis[k], args);
          VB.CreateBr(after);
          sw->addCase(VB.getInt32(k + 1), cb);
          if (phi) phi->addIncoming(dc, cb);
        }
        if (phi) c->replaceAllUsesWith(phi);
        c->eraseFromParent();
      }
      for (auto it = work.rbegin(); it != work.rend(); ++it)
        if (auto *I = dyn_cast_or_null<Instruction>(*it); I && I->use_empty()) I->eraseFromParent();
    }
    if (!gfp->use_empty()) fail("metadata", "visible function table accessor still used");
    gfp->eraseFromParent();
  }
}

void Translation::lowerIntersectionTables() {
// ---- intersection function tables (M36): intersect() with a table is expanded here (intersectTable) ----
  {
    std::vector<CallInst *> withTable;
    for (Function &F : M)
      for (Instruction &I : instructions(F)) {
        auto *ci = dyn_cast<CallInst>(&I);
        Function *f = ci ? ci->getCalledFunction() : nullptr;
        if (!f || (f->getName() != "air.intersect" && !f->getName().starts_with("air.intersect."))) continue;
        unsigned t = f->getName().contains(".instancing") ? 6 : 5;
        if (ci->arg_size() <= t) continue;
        Value *a = ci->getArgOperand(t)->stripPointerCasts();
        auto *g = dyn_cast<CallInst>(a);
        if (isa<ConstantPointerNull>(a) || (g && g->getCalledFunction() && g->getCalledFunction()->getName() == "air.get_null_intersection_function_table")) continue;
        withTable.push_back(ci);
      }
    if (!withTable.empty()) {
      Lower L(X);
      for (CallInst *ci : withTable) {
        X.B.SetInsertPoint(ci);
        Value *r = L.intersect(ci, ci->getCalledFunction()->getName());
        ci->replaceAllUsesWith(r);
        ci->eraseFromParent();
      }
    }
  }
}

}  // namespace a2n
