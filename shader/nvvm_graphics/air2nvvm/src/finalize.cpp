// Drop AIR, set the NVVM target, the GLVC metadata and the kernel-only fixes.
#include "translation.h"

namespace a2n {

void Translation::dropAir() {
  // ---- drop AIR, set the NVVM target ----
  std::vector<Function *> dead;
  for (Function &F : M) if (&F != entry && (F.use_empty() || F.getName().starts_with("air."))) dead.push_back(&F);
  for (Function *F : dead) { if (!F->use_empty()) fail("legalization", "unlowered use of " + F->getName()); F->eraseFromParent(); }
  for (GlobalVariable &g : make_early_inc_range(M.globals())) if (g.use_empty() && g.getName() != "llvm.used") g.eraseFromParent();
  if (GlobalVariable *u = M.getGlobalVariable("llvm.used")) u->eraseFromParent();
  if (GlobalVariable *u = M.getGlobalVariable("llvm.compiler.used")) u->eraseFromParent();
  std::vector<NamedMDNode *> mds;
  for (NamedMDNode &N : M.named_metadata()) mds.push_back(&N);
  for (NamedMDNode *N : mds) N->eraseFromParent();
  std::vector<Instruction *> hints;
  for (Instruction &I : instructions(entry)) {  // AIR's tbaa/alias scopes/loop hints are left as they are; strip debug locs
    I.setDebugLoc(DebugLoc());
    // llvm.experimental.noalias.scope.decl (LLVM's inliner writes it for the noalias arguments of the AIR of macOS 12
    // and 13): only a hint, and NVIDIA's compiler gives no NVuc for a stage that has one, on every generation
    if (auto *ii = dyn_cast<IntrinsicInst>(&I))
      if (ii->getIntrinsicID() == Intrinsic::experimental_noalias_scope_decl) hints.push_back(ii);
  }
  for (Instruction *I : hints) I->eraseFromParent();
  for (GlobalVariable &g : M.globals()) {
    unsigned as = g.getAddressSpace();
    // 5: a ray query (nvmtl.rq, the private global NVIDIA's frontend gives rayQueryEXT)
    if (as != 1 && as != 3 && as != 4 && !(as == 5 && g.getName().starts_with("nvmtl.rq"))) fail("legalization", "global " + g.getName() + " in address space " + Twine(as));
  }
  M.setDataLayout(kDataLayout); M.setTargetTriple(kTriple); M.setSourceFileName("AIR");
}

void Translation::emitMetadata() {
// !glvc.bindings: one entry per GLVC type record, the global at a variable's first record
  std::vector<Metadata *> binds, ifaces;
  // a texture, image or sampler argument the function never uses (QuartzCore's variable_blur_downsample takes a
  // sampler and samples with a constexpr one): its handle global is gone with its uses, and there is nothing to bind
  X.res.erase(std::remove_if(X.res.begin(), X.res.end(), [&](const Res &r) {
    if ((r.kind != "texture" && r.kind != "image" && r.kind != "sampler") || M.getGlobalVariable(r.glob, true)) return false;
    X.notes.push_back(r.kind + " " + std::to_string(r.slot) + " is never used: not bound");
    return true;
  }), X.res.end());
  for (Res &r : X.res) {
    GlobalVariable *g = M.getGlobalVariable(r.glob, true);
    if (!g) fail("legalization", "lost global " + r.glob);
    binds.push_back(ValueAsMetadata::get(g)); ifaces.push_back(ValueAsMetadata::get(g));
    for (unsigned k = 1; k < r.records(); ++k) binds.push_back(nullptr);
  }
  M.getOrInsertNamedMetadata("glvc.epi")->addOperand(MDNode::get(C, {ValueAsMetadata::get(entry)}));
  M.getOrInsertNamedMetadata("glvc.bindings")->addOperand(MDNode::get(C, binds));
  M.getOrInsertNamedMetadata("glvc.interfaces")->addOperand(MDNode::get(C, ifaces));
  // a tessellation evaluation stage's control-point inputs: NVIDIA's props for such a slot add 4,1 and 5,1 to the
  // slot's own (n7 capture 080: {19, 3, 2, 4, 1, 5, 1} for location 0, read per vertex and written as color)
  for (unsigned s : X.patchInSlots) {
    bool merged = false;
    for (Metadata *&m : X.attrProps) {
      auto *pn = cast<MDNode>(m);
      if (mdint(pn->getOperand(0)) != (int64_t)s) continue;
      SmallVector<Metadata *, 8> ops(pn->op_begin(), pn->op_end());
      for (int x : {4, 1, 5, 1}) ops.push_back(ConstantAsMetadata::get(B.getInt32(x)));
      m = MDNode::get(C, ops); merged = true;
    }
    if (!merged) X.prop({(int)s, 4, 1, 5, 1});
  }
  if (X.stage == "mesh")  // NVIDIA lists them by slot
    std::stable_sort(X.attrProps.begin(), X.attrProps.end(), [](Metadata *a, Metadata *b) {
      return mdint(cast<MDNode>(a)->getOperand(0)) < mdint(cast<MDNode>(b)->getOperand(0)); });
  if (!X.attrProps.empty())
    M.getOrInsertNamedMetadata("nvvm.annotations")->addOperand(MDNode::get(C,
        {ValueAsMetadata::get(entry), MDString::get(C, "attribute_properties"), MDNode::get(C, X.attrProps)}));
}

void Translation::finishKernel() {
  if (X.preBlackwell || (X.stage != "kernel" && X.stage != "fragment"))   // the stages before the rasteriser; all before the RTX 50
    for (Function &f : M)
      if (!f.isDeclaration()) expandRounding(f);

// a kernel's switch becomes compare-and-branch: NVIDIA's compiler turns a dense one into a BRX jump table, whose
  // NVuc sections (16, 0x1210) the S3 writer has measured in fragment stages only (kind_known)
  if (X.stage == "kernel") {
    LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
    PassBuilder pb;
    pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
    FunctionPassManager fpm; fpm.addPass(LowerSwitchPass());
    for (Function &f : M)
      if (!f.isDeclaration()) fpm.run(f, fam);
  }

  // PB7: MPSGraph's conv2D wrote 0 on the RTX 5050 where its two float4 accumulators leave the loop through a merge
  // with zero from the guard that skips the loop (phi [acc, exit], [zeroinitializer, guard]): the accumulators were
  // right at the stores (instrumented) and the same IR computes right with that merge through volatile private
  // memory, without the skip path or without contraction (NVIDIA's compiler, its FFMA chain). Such a merge of a
  // float vector from inside a loop with a constant goes through a volatile private slot: one store on each
  // incoming edge, one load where the phi was.
  if (X.stage == "kernel")
    for (Function &f : M) {
      if (f.isDeclaration()) continue;
      DominatorTree dt(f); LoopInfo li(dt);
      std::vector<PHINode *> merges;
      for (BasicBlock &bb : f)
        for (PHINode &p : bb.phis()) {
          auto *vt = dyn_cast<FixedVectorType>(p.getType());
          if (!vt || !vt->getElementType()->isFloatingPointTy() || li.isLoopHeader(&bb)) continue;
          bool cst = false, fromLoop = false;
          for (Value *v : p.incoming_values()) {
            if (isa<Constant>(v)) cst = true;
            else if (auto *I = dyn_cast<Instruction>(v))
              if (Loop *l = li.getLoopFor(I->getParent()); l && !l->contains(&bb)) fromLoop = true;
          }
          if (cst && fromLoop) merges.push_back(&p);
        }
      for (PHINode *p : merges) {
        IRBuilder<> eb(&*f.getEntryBlock().getFirstInsertionPt());
        AllocaInst *slot = eb.CreateAlloca(p->getType(), nullptr, "nvmtl.loopmerge");
        SmallPtrSet<BasicBlock *, 4> seen;
        for (unsigned i = 0; i < p->getNumIncomingValues(); i++)
          if (seen.insert(p->getIncomingBlock(i)).second)
            IRBuilder<>(p->getIncomingBlock(i)->getTerminator()).CreateStore(p->getIncomingValue(i), slot, true);
        IRBuilder<> lb(&*p->getParent()->getFirstInsertionPt());
        LoadInst *ld = lb.CreateLoad(p->getType(), slot, true);
        ld->takeName(p); p->replaceAllUsesWith(ld); p->eraseFromParent();
      }
    }

  retypeAllocaGeps();
  exactIntExp2();

  // NVIDIA's compiler (every generation) reads through a null pointer on the address of an alloca stored into memory
  // (SceneKit's commonprofile: SCNShaderLightingContribution keeps a pointer to the SCNShaderSurface beside it). SROA
  // at this point forwards such a pointer and the allocas go; only a function that stores one runs it, so no other
  // shader's IR changes
  for (Function &f : M) {
    if (f.isDeclaration()) continue;
    bool escapes = false;
    for (BasicBlock &bb : f)
      for (Instruction &I : bb)
        if (auto *st = dyn_cast<StoreInst>(&I))
          if (st->getValueOperand()->getType()->isPointerTy() && isa<AllocaInst>(getUnderlyingObject(st->getValueOperand()))) escapes = true;
    if (!escapes) continue;
    LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
    PassBuilder pb;
    pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
    FunctionPassManager fpm;
    fpm.addPass(SROAPass(SROAOptions::PreserveCFG)); fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
    fpm.run(f, fam);
  }

  std::string verr; raw_string_ostream vos(verr);
  if (verifyModule(M, &vos)) fail("legalization", "verifier: " + vos.str().substr(0, 400));
}

// NVIDIA's compiler (620.85.02, RTX 50 fragments, where exp2 stays llvm.exp2) stops with an illegal instruction on
// exp2 of an integer that feeds a texel read whose value is then differentiated (SceneKit's scn_ssao_compute:
// pow(2.0, mip) as exp2(float(mip) * log2(2.0)), the size of a mip level). 2^n of an int32 is written from its bits
// instead, exactly: 0 below 2^-149, a denormal down to 2^-126, inf from 2^128.
void Translation::exactIntExp2() {
  const DataLayout &dl = M.getDataLayout();
  std::vector<CallInst *> calls;
  for (Function &f : M)
    for (BasicBlock &bb : f)
      for (Instruction &I : bb)
        if (auto *ci = dyn_cast<CallInst>(&I))
          if (ci->getIntrinsicID() == Intrinsic::exp2 && ci->getType()->isFloatTy()) calls.push_back(ci);
  for (CallInst *ci : calls) {
    Value *v = ci->getArgOperand(0);
    if (auto *m = dyn_cast<BinaryOperator>(v); m && m->getOpcode() == Instruction::FMul)
      for (int k = 0; k < 2; k++) {
        Constant *c = dyn_cast<Constant>(m->getOperand(k));
        if (!c) if (auto *I = dyn_cast<Instruction>(m->getOperand(k))) c = ConstantFoldInstruction(I, dl);
        if (auto *cf = dyn_cast_or_null<ConstantFP>(c); cf && cf->isExactlyValue(1.0)) { v = m->getOperand(1 - k); break; }
      }
    auto *cv = dyn_cast<CastInst>(v);
    if (!cv || !(isa<SIToFPInst>(cv) || isa<UIToFPInst>(cv)) || !cv->getSrcTy()->isIntegerTy(32)) continue;
    IRBuilder<> b(ci);
    Type *i32 = b.getInt32Ty();
    Value *n = cv->getOperand(0);
    n = isa<UIToFPInst>(cv) ? b.CreateBinaryIntrinsic(Intrinsic::umin, n, b.getInt32(128))
                            : b.CreateBinaryIntrinsic(Intrinsic::smax, b.CreateBinaryIntrinsic(Intrinsic::smin, n, b.getInt32(128)), b.getInt32(-150));
    Value *normal = b.CreateShl(b.CreateAdd(n, b.getInt32(127)), 23);
    Value *denorm = b.CreateShl(ConstantInt::get(i32, 1), b.CreateAdd(n, b.getInt32(149)));
    Value *bits = b.CreateSelect(b.CreateICmpSGE(n, b.getInt32(-126)), normal,
                                 b.CreateSelect(b.CreateICmpSGE(n, b.getInt32(-149)), denorm, b.getInt32(0)));
    Value *r = b.CreateBitCast(bits, ci->getType());
    r->takeName(ci); ci->replaceAllUsesWith(r); ci->eraseFromParent();
  }
}

// NVIDIA's compiler (620.85.02, every generation) reads through a null pointer on a GEP straight on an alloca whose
// source element type is a leading member of the alloca's type instead of that type itself (LLVM drops the leading
// zero indices): RealityKit's fsRealityPbr, fsSimpleWater, fsMeshSoftShadowReceiver* and fsRealityShadowReceiver
// (CoreRE, macOS 12 to 27) took the process with them. Such a GEP is written again from the alloca's own type: the
// leading zeros back when the source type is that member, else a byte offset when every index is constant.
void Translation::retypeAllocaGeps() {
  const DataLayout &dl = M.getDataLayout();
  Type *i32 = Type::getInt32Ty(C), *i64 = Type::getInt64Ty(C);
  for (Function &f : M) {
    if (f.isDeclaration()) continue;
    std::vector<GetElementPtrInst *> geps;
    for (BasicBlock &bb : f)
      for (Instruction &I : bb)
        if (auto *g = dyn_cast<GetElementPtrInst>(&I))
          if (auto *a = dyn_cast<AllocaInst>(g->getPointerOperand()))
            if (g->getSourceElementType() != a->getAllocatedType() && !a->isArrayAllocation()) geps.push_back(g);
    for (GetElementPtrInst *g : geps) {
      auto *a = cast<AllocaInst>(g->getPointerOperand());
      Type *t = a->getAllocatedType(), *src = g->getSourceElementType();
      SmallVector<Value *, 8> idx{ConstantInt::get(i64, 0)};
      while (t != src) {
        if (auto *st = dyn_cast<StructType>(t); st && st->getNumElements()) { t = st->getElementType(0); idx.push_back(ConstantInt::get(i32, 0)); }
        else if (auto *at = dyn_cast<ArrayType>(t); at && at->getNumElements()) { t = at->getElementType(); idx.push_back(ConstantInt::get(i64, 0)); }
        else break;
      }
      Value *n = nullptr;
      auto *first = dyn_cast<ConstantInt>(g->getOperand(1));
      if (t == src && first && first->isZero()) {
        for (unsigned i = 2; i < g->getNumOperands(); i++) idx.push_back(g->getOperand(i));
        n = GetElementPtrInst::Create(a->getAllocatedType(), a, idx, "", g->getIterator());
        cast<GetElementPtrInst>(n)->setNoWrapFlags(g->getNoWrapFlags());
      } else {
        APInt off(dl.getIndexTypeSizeInBits(g->getType()), 0);
        if (!g->accumulateConstantOffset(dl, off)) continue;
        n = GetElementPtrInst::Create(Type::getInt8Ty(C), a, {ConstantInt::get(i64, off.getSExtValue())}, "", g->getIterator());
      }
      n->takeName(g); g->replaceAllUsesWith(n); g->eraseFromParent();
    }
  }
}

}  // namespace a2n
