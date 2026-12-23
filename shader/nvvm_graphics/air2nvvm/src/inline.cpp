// Everything into main_4.
#include "translation.h"

namespace a2n {

void Translation::inlineAll() {
  // [[visible]] functions called through their reference (NAME.MTL_VISIBLE_FN_REF, a declaration in section
  // air.externally_defined: MPSNDArray's ndArrayConvolution2D calls prefixPrimary_f, postfixPrimary_f... of the library
  // MPSKernelDAG stitched, PB7 MPSGraph): once the pipeline's linked functions are in the module (--link), the
  // reference is the function NAME itself, as Apple's linker resolves it; then it inlines as any other call
  for (Function &d : make_early_inc_range(X.M)) {
    if (!d.isDeclaration() || !d.getName().ends_with(".MTL_VISIBLE_FN_REF")) continue;
    Function *def = X.M.getFunction(d.getName().drop_back(strlen(".MTL_VISIBLE_FN_REF")));
    if (!def || def->isDeclaration() || def->getFunctionType() != d.getFunctionType()) continue;   // one a constant turns off
    d.replaceAllUsesWith(def);
    d.eraseFromParent();
  }
  // ---- inline everything into main_4 ----
  for (bool again = true; again;) {
    again = false;
    std::vector<CallInst *> calls;
    for (Instruction &I : instructions(entry))
      if (auto *ci = dyn_cast<CallInst>(&I)) if (Function *f = ci->getCalledFunction(); f && !f->isDeclaration()) calls.push_back(ci);
    for (CallInst *ci : calls) {
      InlineFunctionInfo ifi;
      if (!InlineFunction(*ci, ifi).isSuccess()) fail("legalization", "cannot inline " + ci->getCalledFunction()->getName());
      again = true;
    }
  }
  // a resource kept in private memory (ANGLE's fragment shaders, Brave and ChatGPT's Chromium, ronda 59: main0 stores
  // the texture and the sampler into metal::texture2d / metal::sampler allocas and their addresses into an
  // ANGLE_TextureEnv it passes by reference): with everything inlined, SROA turns those allocas back into values, so
  // each load of a handle is the handle. Run only when a handle is stored, so no other shader's IR changes.
  {
    bool stored = false;
    for (Function *p : X.placeholder) if (p)
      for (User *u : p->users())
        for (User *uu : u->users()) if (auto *st = dyn_cast<StoreInst>(uu); st && st->getValueOperand() == u) stored = true;
    // not with array<sampler, n> arguments: their arrays (X.smpArrays) are allocas the sampler lowering reads later,
    // which SROA would rewrite or delete (audit3 s10_samplers crashed, ronda 60)
    if (stored && X.smpArrays.empty()) {
      LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
      PassBuilder pb;
      pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
      pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
      FunctionPassManager fpm;
      fpm.addPass(SROAPass(SROAOptions::PreserveCFG)); fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
      fpm.run(*entry, fam);
    }
  }
  // a resource passed through a struct (CoreImage's stitched kernels: airstitcher._ci_sampler_builder packs the
  // texture and sampler into a Sampler_h that the next function unpacks): each extractvalue of a value an insertvalue
  // chain built is that value, so the texture lowering below finds its argument
  for (bool again = true; again;) {
    again = false;
    for (Instruction &I : make_early_inc_range(instructions(entry)))
      if (auto *ev = dyn_cast<ExtractValueInst>(&I))
        if (Value *v = FindInsertedValue(ev->getAggregateOperand(), ev->getIndices()); v && v != ev && v->getType() == ev->getType()) {
          ev->replaceAllUsesWith(v); ev->eraseFromParent(); again = true;
        }
    // and the struct values left without users
    for (Instruction &I : make_early_inc_range(instructions(entry)))
      if ((isa<InsertValueInst>(I) || isa<ExtractValueInst>(I)) && I.use_empty()) { I.eraseFromParent(); again = true; }
  }
  // a fragment with raster order groups that reads or writes device memory: a system-scope acquire fence right after
  // begin.psi and a release fence right before end.psi (MEMBAR.ALL.SYS + CCTL.IVALL), so the next fragment of the
  // pixel, on another SM, sees what the previous one stored. Inside the interlock NVIDIA's compiler gives buffer
  // accesses only .STRONG.SM (volatile, atomic or GLSL `coherent` alike: CPU oracle 19-dic, buf_fsic and rogbuf), which
  // reads a stale L1 and loses increments in K1 (fsic/fsivram-20261219, rogbuf-20261219: 3232 of 4096). A
  // device-scope fence makes the compiler stop (SIGILL); storage images get their coherent mode in the surface lowering
  if (X.rog) {
    bool device = false;
    std::vector<CallInst *> psi;
    for (Instruction &I : instructions(entry)) {
      if (auto *ld = dyn_cast<LoadInst>(&I); ld && ld->getPointerAddressSpace() == 1) device = true;
      if (auto *st = dyn_cast<StoreInst>(&I); st && st->getPointerAddressSpace() == 1) device = true;
      if (auto *rmw = dyn_cast<AtomicRMWInst>(&I); rmw && rmw->getPointerAddressSpace() == 1) device = true;
      if (auto *cx = dyn_cast<AtomicCmpXchgInst>(&I); cx && cx->getPointerAddressSpace() == 1) device = true;
      if (auto *ci = dyn_cast<CallInst>(&I)) if (Function *f = ci->getCalledFunction())
        if (f->getName() == "llvm.nvvm.begin.psi" || f->getName() == "llvm.nvvm.end.psi") psi.push_back(ci);
    }
    if (device)
      for (CallInst *ci : psi) {
        if (ci->getCalledFunction()->getName() == "llvm.nvvm.begin.psi") new FenceInst(M.getContext(), AtomicOrdering::Acquire, SyncScope::System, ci->getNextNode());
        else new FenceInst(M.getContext(), AtomicOrdering::Release, SyncScope::System, ci);
      }
  }
  // the AIR functions are inlined: drop every other body (their uses of globals and placeholders go with them)
  for (Function &F : M) if (&F != entry && !F.isDeclaration()) F.dropAllReferences();
  for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration() && F.use_empty()) F.eraseFromParent();
  for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration()) { F.deleteBody(); }
}

}  // namespace a2n
