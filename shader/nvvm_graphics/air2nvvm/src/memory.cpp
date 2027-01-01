// Handles that escaped, buffer arrays, math libraries, address spaces and word access.
#include "translation.h"
#include <llvm/IR/GetElementPtrTypeIterator.h>

namespace a2n {

void Translation::dropHandles() {
  // the placeholders were consumed by the texture lowering; anything left means a texture escaped into memory
  // a handle stored into a field of a private struct that nothing reads back (MPSNDArray's _MPSNDArrays keeps a null
  // texture2d beside its buffers, PB7 MPSGraph ndArrayConvolution2D; the other fields are read, so SROA keeps the
  // alloca): no load of the alloca can reach the handle's bytes, so the store is dead. Each pointer carries the range of
  // offsets it may have: an array indexed by a variable spans its elements (past its end is undefined), so RenderBox's
  // RB::Layer {texture2d, float2 offsets[5]}, its offsets filled in a loop, reads nothing of the texture (icon shaders)
  auto deadSlot = [&](StoreInst *st) {
    const DataLayout &DL = X.M.getDataLayout();
    APInt off(64, 0);
    Value *base = st->getPointerOperand()->stripAndAccumulateConstantOffsets(DL, off, true);
    auto *a = dyn_cast<AllocaInst>(base);
    if (!a) return false;
    int64_t lo = off.getSExtValue(), hi = lo + (int64_t)DL.getTypeStoreSize(st->getValueOperand()->getType());
    const int64_t far = INT64_MAX / 4;   // "anywhere": a variable index nothing bounds
    struct At { Value *v; int64_t min, max; };
    SmallVector<At, 16> ws{{a, 0, 0}};
    for (size_t w = 0; w < ws.size(); ++w) {
      const At cur = ws[w];
      for (User *u : cur.v->users()) {
        if (auto *g = dyn_cast<GetElementPtrInst>(u)) {
          int64_t min = cur.min, max = cur.max;
          Type *in = nullptr;   // the type this index steps into (null: the first index, over the pointer itself)
          for (auto ti = gep_type_begin(g), te = gep_type_end(g); ti != te; ++ti) {
            auto *c = dyn_cast<ConstantInt>(ti.getOperand());
            if (StructType *st = ti.getStructTypeOrNull()) {
              const int64_t o = (int64_t)DL.getStructLayout(st)->getElementOffset((unsigned)c->getZExtValue()).getFixedValue();
              min += o; max += o;
            } else {
              const int64_t step = (int64_t)ti.getSequentialElementStride(DL).getFixedValue();
              if (c) { min += c->getSExtValue() * step; max += c->getSExtValue() * step; }
              else if (auto *at = dyn_cast_or_null<ArrayType>(in); at && at->getNumElements())
                max += (int64_t)(at->getNumElements() - 1) * step;
              else { min = -far; max = far; }
            }
            in = ti.getIndexedType();
          }
          ws.push_back({g, std::max(min, -far), std::min(max, far)}); continue;
        }
        if (isa<BitCastInst>(u) || isa<AddrSpaceCastInst>(u)) { ws.push_back({u, cur.min, cur.max}); continue; }
        if (auto *ii = dyn_cast<IntrinsicInst>(u); ii && ii->isLifetimeStartOrEnd()) continue;
        if (auto *l = dyn_cast<LoadInst>(u)) {
          if (cur.min < hi && lo < cur.max + (int64_t)DL.getTypeStoreSize(l->getType())) return false;
        } else if (auto *s2 = dyn_cast<StoreInst>(u); !s2 || s2->getPointerOperand() != cur.v || s2->getValueOperand() == cur.v) {
          return false;   // a call, a memcpy, the address escaping: it may be read
        }
      }
    }
    return true;
  };
  // a linked function may keep the struct's address in a local of its own and read it back (MPSGraph's stitched
  // prefixPrimary_f, ndArrayIdentity): the address looks escaped until SROA forwards it. Run only when a slot is not
  // provably dead, a shader that was refused, so no other shader's IR changes
  bool unsure = false;
  for (Function *p : X.placeholder) if (p)
    for (User *u : p->users())
      for (User *uu : u->users()) if (auto *st = dyn_cast<StoreInst>(uu); st && st->getValueOperand() == u && !deadSlot(st)) unsure = true;
  if (unsure && X.smpArrays.empty()) {   // (the sampler arrays are allocas the sampler lowering reads later)
    LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
    PassBuilder pb;
    pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
    FunctionPassManager fpm;
    fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
    fpm.run(*entry, fam);
  }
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
  indexFromOwnType(entry);
  oneStepAddresses(entry);
  scalarizeReductions(entry);
  cvtHalf(X, entry);
}

}  // namespace a2n
