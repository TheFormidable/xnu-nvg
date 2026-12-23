// Handles that escaped, buffer arrays, math libraries, address spaces and word access.
#include "translation.h"

namespace a2n {

void Translation::dropHandles() {
  // the placeholders were consumed by the texture lowering; anything left means a texture escaped into memory
  // a handle stored into a field of a private struct that nothing reads back (MPSNDArray's _MPSNDArrays keeps a null
  // texture2d beside its buffers, PB7 MPSGraph ndArrayConvolution2D; the other fields are read, so SROA keeps the
  // alloca): every access to the alloca is at a constant offset and none overlaps the handle's bytes, so the store is dead
  auto deadSlot = [&](StoreInst *st) {
    const DataLayout &DL = X.M.getDataLayout();
    APInt off(64, 0);
    Value *base = st->getPointerOperand()->stripAndAccumulateConstantOffsets(DL, off, true);
    auto *a = dyn_cast<AllocaInst>(base);
    if (!a) return false;
    int64_t lo = off.getSExtValue(), hi = lo + (int64_t)DL.getTypeStoreSize(st->getValueOperand()->getType());
    SmallVector<std::pair<Value *, int64_t>, 16> ws{{a, 0}};
    for (size_t w = 0; w < ws.size(); ++w)
      for (User *u : ws[w].first->users()) {
        int64_t at = ws[w].second;
        if (auto *g = dyn_cast<GetElementPtrInst>(u)) {
          APInt o(64, 0);
          if (!g->accumulateConstantOffset(DL, o)) return false;
          ws.push_back({g, at + o.getSExtValue()}); continue;
        }
        if (isa<BitCastInst>(u) || isa<AddrSpaceCastInst>(u)) { ws.push_back({u, at}); continue; }
        if (auto *ii = dyn_cast<IntrinsicInst>(u); ii && ii->isLifetimeStartOrEnd()) continue;
        Type *t = nullptr;
        if (auto *l = dyn_cast<LoadInst>(u)) t = l->getType();
        else if (auto *s2 = dyn_cast<StoreInst>(u); s2 && s2->getPointerOperand() == ws[w].first) { if (s2 == st) continue; t = nullptr; }
        else return false;   // a call, a memcpy, the address escaping: it may be read
        if (t) { int64_t e = at + (int64_t)DL.getTypeStoreSize(t); if (at < hi && lo < e) return false; }
      }
    return true;
  };
  for (Function *p : X.placeholder) if (p) {
    for (User *u : make_early_inc_range(p->users())) {
      auto *ci = cast<CallInst>(u);
      for (User *uu : make_early_inc_range(ci->users()))
        if (auto *st = dyn_cast<StoreInst>(uu); st && st->getValueOperand() == ci && deadSlot(st)) st->eraseFromParent();
      if (!ci->use_empty()) {
        bool deadOnly = true;
        for (User *uu : ci->users()) if (!isa<Instruction>(uu) || !cast<Instruction>(uu)->use_empty() || !isa<CastInst>(uu)) deadOnly = false;
        if (!deadOnly) fail("resource", "a texture or sampler handle used as data (argument buffer or stored pointer)");
      }
      for (User *uu : make_early_inc_range(ci->users())) cast<Instruction>(uu)->eraseFromParent();
      ci->eraseFromParent();
    }
    p->eraseFromParent();
  }
}

void Translation::resolveBufferArrays() {
  // a buffer array (nvmtl.bufarr) reaches its loads through private memory: with the dead handle stores gone, SROA
  // turns the arrays back into the table's values, so no generic pointer to private memory reaches NVIDIA's compiler
  // (ndArrayConvolution2D kept one in _MPSNDArrays and the GLV compiler faulted on it)
  if (X.bufArr) {
    LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
    PassBuilder pb;
    pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
    FunctionPassManager fpm;
    fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
    fpm.run(*entry, fam);
    for (Instruction &I : instructions(entry))
      if (auto *ci = dyn_cast<CallInst>(&I); ci && ci->getCalledFunction() && ci->getCalledFunction()->getName().ends_with(".MTL_VISIBLE_FN_REF"))
        fail("resource", "a [[visible]] function called through its reference that the pipeline does not link: " + ci->getCalledFunction()->getName().drop_back(strlen(".MTL_VISIBLE_FN_REF")).str());
    for (Instruction &I : instructions(entry))
      if (auto *a = dyn_cast<AllocaInst>(&I); a && a->getName().starts_with("nvmtl.bufarr"))
        fail("resource", "a buffer array indexed by a variable (its private array of addresses is not resolved yet)");
  }
}

void Translation::lowerMemory() {
  linkCurveLib(X);
  linkMathLib(X, entry);
  normalizeAddressSpaces(X, entry);
  {
    // storage-buffer bases and threadgroup globals -> NVIDIA's typed word accesses (lowerWordAccess)
    std::map<Value *, WordBlock> roots;
    for (auto &kv : X.ssboG)
      for (User *u : kv.second->users())
        if (auto *g = dyn_cast<GetElementPtrInst>(u); g && g->getFunction() == entry) roots[g] = {kv.second, 1};
    std::vector<std::pair<GlobalVariable *, GlobalVariable *>> tg;  // original -> [N x i32] retyped
    std::vector<GlobalVariable *> shared;
    for (GlobalVariable &g : M.globals()) if (g.getAddressSpace() == 3 && !g.use_empty()) shared.push_back(&g);
    for (GlobalVariable *g : shared) {
      convertUsersOfConstantsToInstructions({g});
      uint64_t bytes = M.getDataLayout().getTypeAllocSize(g->getValueType());
      auto *at = ArrayType::get(B.getInt32Ty(), (bytes + 3) / 4);
      auto *w = new GlobalVariable(M, at, false, GlobalValue::InternalLinkage, UndefValue::get(at), g->getName() + ".words",
                                   nullptr, GlobalValue::NotThreadLocal, 3);
      w->setAlignment(std::max(Align(4), g->getAlign().valueOrOne()));
      roots[g] = {w, 3}; tg.push_back({g, w});
    }
    lowerWordAccess(X, entry, roots);
    X.sharedBytes = 0;
    for (auto &[g, w0] : tg) {
      if (!g->use_empty()) fail("resource", "threadgroup global " + g->getName() + " still used after lowering");
      const WordBlock &wb = roots.at(g); GlobalVariable *w = wb.g;   // retyped by lowerWordAccess for sub-word stores
      std::string n = g->getName().str();
      g->eraseFromParent(); w->setName(n);
      uint64_t bytes = M.getDataLayout().getTypeAllocSize(w->getValueType());
      bool isPayload = false; for (Res &r : X.res) if (r.kind == "payload" && r.glob == n) isPayload = true;
      if (isPayload) { X.payloadBytes = bytes; X.payload = nullptr; } else X.sharedBytes += bytes;   // the global is gone; its Res keeps the name
      for (Res &r : X.res) if ((r.kind == "shared" || r.kind == "payload") && r.glob == n) { r.bytes = bytes; r.comp = wb.unit == 1 ? "u8" : wb.unit == 2 ? "u16" : ""; }
    }
  }

  gepAggregateAllocas(entry);
  scalarizeReductions(entry);
  cvtHalf(X, entry);
}

}  // namespace a2n
