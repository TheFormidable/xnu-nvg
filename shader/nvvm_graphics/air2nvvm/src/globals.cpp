// Constant and threadgroup globals; branches the function constants decided.
#include "translation.h"

namespace a2n {

void Translation::prepareGlobals() {
  dropDyldTables(M);   // a dynamic library's import tables (air2nvvm_link already resolved the imports)
  // llvm.used / llvm.compiler.used only keep Apple's function-constant predicates alive
  for (const char *u : {"llvm.used", "llvm.compiler.used"}) if (GlobalVariable *g = M.getGlobalVariable(u)) g->eraseFromParent();
  // a scalar constant (a function constant's copy, a folded predicate): its loads become the value
  for (GlobalVariable &g : make_early_inc_range(M.globals())) {
    if (g.getAddressSpace() != 2 || !g.isConstant() || !g.hasInitializer() || g.getValueType()->isAggregateType()) continue;
    for (User *u : make_early_inc_range(g.users()))
      if (auto *li = dyn_cast<LoadInst>(u); li && li->getType() == g.getValueType()) { li->replaceAllUsesWith(g.getInitializer()); li->eraseFromParent(); }
    g.removeDeadConstantUsers();
    if (g.use_empty()) g.eraseFromParent();
  }
  // initialized constant-space data (lookup tables): a private copy, as NVIDIA's own lowering does for const arrays
  for (GlobalVariable &g : make_early_inc_range(M.globals())) {
    if (g.getAddressSpace() != 2 || g.use_empty()) continue;
    if (!g.hasInitializer() || isa<UndefValue>(g.getInitializer())) fail("legalization", "constant-space global without a value: " + g.getName());
    IRBuilder<> eb(&*entry->getEntryBlock().getFirstInsertionPt());
    AllocaInst *a = eb.CreateAlloca(g.getValueType(), nullptr, g.getName());
    a->setAlignment(g.getAlign().valueOrOne());
    eb.CreateStore(g.getInitializer(), a);
    // constant expressions over it (a GEP into the table, nested ones, ones a phi takes) as instructions first
    convertUsersOfConstantsToInstructions({&g});
    retarget(&g, a);
  }
  if (X.payload) retypePayload(X.payload);
  for (GlobalVariable &g : make_early_inc_range(M.globals())) {
    if (&g == X.payload) {   // the payload's record, not a threadgroup block's; it does not make the stage use shared memory
      Res r; r.kind = "payload"; r.glob = g.getName().str(); r.bytes = M.getDataLayout().getTypeAllocSize(g.getValueType()); X.res.push_back(r);
      continue;
    }
    // a constant expression left over from a function of the module that is not this entry's (gone) is no use
    if (g.getAddressSpace() == 3) g.removeDeadConstantUsers();
    if (g.getAddressSpace() == 3 && !g.use_empty()) {
      X.usesShared = true; X.sharedBytes += M.getDataLayout().getTypeAllocSize(g.getValueType());
      Res r; r.kind = "shared"; r.glob = g.getName().str(); r.bytes = M.getDataLayout().getTypeAllocSize(g.getValueType()); X.res.push_back(r);
    }
  }
}

void Translation::foldConstantBranches() {
// branches the function constants decided: fold them and drop the blocks they leave unreachable, so a texture
  // chosen by a constant (QuartzCore's fixed_frag: an attachment or Metal's null texture through a phi) is one value
  // before the texture lowering looks for its argument
  // (only where function constants exist: every other shader keeps the exact IR it was validated with)
  for (bool again = (bool)M.getNamedMetadata("air.function_constants"); again;) {
    again = false;
    for (BasicBlock &bb : *entry) again |= ConstantFoldTerminator(&bb, true);
    {   // blocks no branch reaches (not removeUnreachableBlocks: it also turns what follows a noreturn call, the
        // object stage's llvm.nvvm.exit, into unreachable, which changes every validated object stage)
      SmallPtrSet<BasicBlock *, 32> seen; SmallVector<BasicBlock *, 32> work{&entry->getEntryBlock()};
      while (!work.empty()) { BasicBlock *bb = work.pop_back_val(); if (seen.insert(bb).second) for (BasicBlock *s : successors(bb)) work.push_back(s); }
      SmallVector<BasicBlock *, 8> dead;
      for (BasicBlock &bb : *entry) if (!seen.count(&bb)) dead.push_back(&bb);
      if (!dead.empty()) { DeleteDeadBlocks(dead); again = true; }
    }
    for (BasicBlock &bb : *entry)
      for (PHINode &phi : make_early_inc_range(bb.phis()))
        if (Value *v = phi.hasConstantValue(); v && v != &phi) { phi.replaceAllUsesWith(v); phi.eraseFromParent(); again = true; }
    for (Instruction &I : make_early_inc_range(instructions(entry)))
      // not pointers: the buffer and push lowerings walk the GEPs and casts the arguments became
      if (!isa<PHINode>(I) && !I.mayHaveSideEffects() && !isa<CallInst>(I) && !I.getType()->isPtrOrPtrVectorTy())
        if (Constant *c = ConstantFoldInstruction(&I, M.getDataLayout())) { I.replaceAllUsesWith(c); I.eraseFromParent(); again = true; }
    for (Instruction &I : make_early_inc_range(instructions(entry)))
      if (auto *sel = dyn_cast<SelectInst>(&I))
        if (auto *c = dyn_cast<ConstantInt>(sel->getCondition())) {
          sel->replaceAllUsesWith(c->isZero() ? sel->getFalseValue() : sel->getTrueValue()); sel->eraseFromParent(); again = true;
        }
  }
}

}  // namespace a2n
