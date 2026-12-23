// Function constants and the static initializers that compute values from them.
#include "translation.h"

namespace a2n {

void Translation::specializeConstants() {
  // ---- function constants: the value replaces every load of its initializer global ----
  // a name given to --fc is the constant's name in air.function_constants (operand 2; operand 3 is its index)
  for (auto &[name, v] : fcByName) {
    bool found = false;
    if (NamedMDNode *fcs = M.getNamedMetadata("air.function_constants"))
      for (MDNode *n : fcs->operands())
        if (n->getNumOperands() > 3 && mdstr(n->getOperand(2)) == name) {
          unsigned idx = mdint(n->getOperand(3));
          if (X.fcVal.count(idx) && X.fcVal[idx] != v) fail("metadata", "function constant " + name + " given twice, by name and as " + Twine(idx));
          X.fcVal[idx] = v; found = true;
        }
    // Metal ignores values for constants a function does not declare (ANGLE gives one set to both stages, e.g.
    // ANGLEEmulateAlphaToCoverage on the vertex function; K1 0648 Brave vsbm failed here)
    if (!found) X.notes.push_back("fc: --fc " + name + " ignored: the module has no function constant of that name");
  }
  if (NamedMDNode *fcs = M.getNamedMetadata("air.function_constants")) {
    for (MDNode *n : fcs->operands()) {
      auto *g = dyn_cast_or_null<GlobalVariable>(cast<ValueAsMetadata>(n->getOperand(0))->getValue());
      unsigned idx = mdint(n->getOperand(3));
      if (!g) continue;
      bool used = false;
      for (User *u : g->users()) if (isa<LoadInst>(u)) used = true;
      if (!used) continue;
      auto it = X.fcVal.find(idx);
      if (it == X.fcVal.end()) {
        // a constant the pipeline gives no value is not defined, as in Metal: is_function_constant_defined is false and
        // the value reads as zero (QuartzCore's fixed_vert_lpf_gen leaves fc_perspective unset, 29th K1). --fc-default
        // (classification) did the same; it stays accepted
        it = X.fcVal.emplace(idx, "0").first;
        fcDefaulted.insert(idx);
        X.notes.push_back("function constant " + std::to_string(idx) + " (" + mdstr(n->getOperand(2)) + ") unset: not defined, read as 0");
      }
      Type *t = g->getValueType(); Constant *c;
      auto scalar = [&](Type *e, const std::string &v) -> Constant * {
        if (e->isFloatingPointTy()) return ConstantFP::get(e, std::stod(v));
        if (e->isIntegerTy()) return ConstantInt::get(e, std::stoll(v, nullptr, 0));
        fail("metadata", "function constant " + Twine(idx) + " of a struct or array type");
      };
      if (auto *vt = dyn_cast<FixedVectorType>(t)) {
        // a vector constant (QuartzCore's uchar4 fc_color_opcodes0): --fc idx=x:y:z:w, or one value for every component
        SmallVector<Constant *, 4> parts;
        for (StringRef rest = it->second; !rest.empty();) { auto [a, b] = rest.split(':'); parts.push_back(scalar(vt->getElementType(), a.str())); rest = b; }
        if (parts.size() == 1) c = ConstantVector::getSplat(vt->getElementCount(), parts[0]);
        else if (parts.size() == vt->getNumElements()) c = ConstantVector::get(parts);
        else fail("metadata", "function constant " + Twine(idx) + " has " + Twine(vt->getNumElements()) + " components, --fc gives " + Twine(parts.size()));
      } else c = scalar(t, it->second);
      for (User *u : make_early_inc_range(g->users())) if (auto *li = dyn_cast<LoadInst>(u)) { li->replaceAllUsesWith(c); li->eraseFromParent(); }
    }
  }
}

void Translation::runStaticInitializers() {
  // static initializers (the function-constant copies and the expressions over them AIR emits): fold each
  // instruction to a constant once the function constants have values, and forward the constant stores
    if (NamedMDNode *fcs = M.getNamedMetadata("air.function_constants"))
    for (MDNode *n : fcs->operands())
      if (auto *g = dyn_cast_or_null<GlobalVariable>(cast<ValueAsMetadata>(n->getOperand(0))->getValue())) fcIndex[g] = mdint(n->getOperand(3));
  // is_function_constant_defined outside the static initializers (MetalPerformanceShaders' cnnConvArray_*: `select
  // (defined(dilationRate), dilationRate, default)` in the kernel itself, mediaanalysisd 17-dic): the same answer as
  // there, a constant, so the function constant's global keeps no use
  if (Function *icd = M.getFunction("air.is_function_constant_defined"))
    for (User *u : make_early_inc_range(icd->users()))
      if (auto *ci = dyn_cast<CallInst>(u); ci && ci->getCalledFunction() == icd) {
        auto *g = dyn_cast<GlobalVariable>(ci->getArgOperand(0)->stripPointerCasts());
        if (!g || !fcIndex.count(g)) fail("legalization", "is_function_constant_defined of a value that is not a function constant");
        const unsigned idx = fcIndex[g];
        ci->replaceAllUsesWith(ConstantInt::getBool(C, X.fcVal.count(idx) && !fcDefaulted.count(idx)));
        ci->eraseFromParent();
      }
  std::vector<Function *> ctorFns;
  GlobalVariable *ctors = M.getGlobalVariable("llvm.global_ctors");
  if (ctors)
    if (auto *arr = dyn_cast<ConstantArray>(ctors->getInitializer()))
      for (Use &u : arr->operands())
        if (auto *f = dyn_cast<Function>(cast<ConstantStruct>(u.get())->getOperand(1)->stripPointerCasts())) ctorFns.push_back(f);
  // Metal also lists them in !air.static_init: Unity's [[color(rp_output_remap_mask & 15)]] gives the render target
  // index as a global (@__metal_implicit_attr_int_expr_0) that _GLOBAL__sub_I_program_source fills from the constant
  NamedMDNode *staticInit = M.getNamedMetadata("air.static_init");
  if (staticInit)
    for (MDNode *n : staticInit->operands())
      for (const MDOperand &op : n->operands())
        if (auto *vm = dyn_cast_or_null<ValueAsMetadata>(op.get()))
          if (auto *f = dyn_cast<Function>(vm->getValue()->stripPointerCasts()); f && !is_contained(ctorFns, f)) ctorFns.push_back(f);
  if (!ctorFns.empty()) {
    // an initializer may read a global another one writes (VideoToolbox's VTMetalTransferSessionShaders reads
    // _FC_src0CVFourCC, which another initializer fills): one that cannot finish yet waits for the others, and
    // only a round in which none finishes is an error (the first one's)
    for (std::vector<Function *> todo = ctorFns; !todo.empty();) {
      std::vector<Function *> later; std::optional<Fail> first;
      for (Function *f : todo) try {
        // run the initializer: the function constants are constants by now, so every branch and every stored value
        // is one (QuartzCore's ogl_metal_uber derives its feature flags over several blocks); each global it stores
        // then holds that value from the start
        const DataLayout &DL = M.getDataLayout();
        std::map<Value *, Constant *> val; std::map<GlobalVariable *, Constant *> mem;
        auto get = [&](Value *v) -> Constant * {
          if (auto *c = dyn_cast<Constant>(v)) return c;
          auto it = val.find(v);
          return it == val.end() ? nullptr : it->second;
        };
        BasicBlock *bb = &f->getEntryBlock(), *prev = nullptr;
        for (unsigned steps = 0; bb; ++steps) {
          if (steps > 100000) fail("legalization", "a static initializer that does not finish");
          BasicBlock *next = nullptr;
          for (Instruction &I : *bb) {
            Constant *c = nullptr;
            if (auto *phi = dyn_cast<PHINode>(&I)) {
              if (!prev || phi->getBasicBlockIndex(prev) < 0) fail("legalization", "a static initializer phi without its predecessor");
              c = get(phi->getIncomingValueForBlock(prev));
            } else if (auto *li = dyn_cast<LoadInst>(&I)) {
              if (auto *pc = dyn_cast_or_null<Constant>(get(li->getPointerOperand()))) {
                APInt off(DL.getIndexTypeSizeInBits(pc->getType()), 0);
                auto *g = dyn_cast<GlobalVariable>(pc->stripAndAccumulateConstantOffsets(DL, off, true));
                if (g && mem.count(g)) c = ConstantFoldLoadFromConst(mem[g], li->getType(), off, DL);
                else if (g && g->hasDefinitiveInitializer()) c = ConstantFoldLoadFromConstPtr(pc, li->getType(), DL);
              }
              if (c && c->getType() != li->getType()) c = nullptr;
              if (!c) continue;   // a load nothing here can know: an error only if a use needs it
            } else if (auto *si = dyn_cast<StoreInst>(&I)) {
              auto *pc = dyn_cast_or_null<Constant>(get(si->getPointerOperand()));
              Constant *v = get(si->getValueOperand());
              APInt off(64, 0); GlobalVariable *g = nullptr;
              if (pc) { off = APInt(DL.getIndexTypeSizeInBits(pc->getType()), 0); g = dyn_cast<GlobalVariable>(pc->stripAndAccumulateConstantOffsets(DL, off, true)); }
              Constant *now = nullptr;
              if (g && v && !off.isNegative()) {
                Constant *was = mem.count(g) ? mem[g] : g->hasInitializer() && !isa<UndefValue>(g->getInitializer()) ? g->getInitializer()
                                                                                     : Constant::getNullValue(g->getValueType());
                now = insertAt(was, off.getZExtValue(), v, DL);
              }
              if (!now) {
                std::string t; raw_string_ostream os(t); si->print(os);
                fail("legalization", "a static initializer store that is not a constant to a global: " + StringRef(t).trim().substr(0, 160));
              }
              mem[g] = now; continue;
            } else if (auto *ci = dyn_cast<CallInst>(&I)) {
              Function *cf = ci->getCalledFunction();
              StringRef cn = cf ? cf->getName() : "";
              if (cn == "air.is_function_constant_defined") {
                auto *g = dyn_cast<GlobalVariable>(ci->getArgOperand(0)->stripPointerCasts());
                if (!g || !fcIndex.count(g)) fail("legalization", "is_function_constant_defined of a value that is not a function constant");
                unsigned idx = fcIndex[g];
                c = ConstantInt::getBool(C, X.fcVal.count(idx) && !fcDefaulted.count(idx));
              } else if (cn.starts_with("air.normalize_function_constant_predicate")) {
                if (auto *v = dyn_cast_or_null<ConstantInt>(get(ci->getArgOperand(0)))) c = ConstantInt::get(ci->getType(), v->isZero() ? 0 : 1);
              } else if (cn.starts_with("air.convert.") && !cn.contains(".sat.")) {
                // a conversion of a constant (VideoToolbox's VTMTSComputeFunction: air.convert.f.f32.u.i1 of a bool
                // constant): the same casts convert() emits, folded; float to integer (saturating there) stays an error
                SmallVector<StringRef, 8> p; cn.split(p, '.');
                Constant *v = p.size() == 6 ? get(ci->getArgOperand(0)) : nullptr;
                Type *T = ci->getType();
                if (v && p[2] == "f") {
                  Instruction::CastOps op = p[4] == "f" ? (T->getScalarSizeInBits() > v->getType()->getScalarSizeInBits() ? Instruction::FPExt : Instruction::FPTrunc)
                                          : p[4] == "s" ? Instruction::SIToFP : Instruction::UIToFP;
                  c = ConstantFoldCastOperand(op, v, T, DL);
                } else if (v && T->getScalarSizeInBits() == 1)
                  c = ConstantFoldCompareInstOperands(p[4] == "f" ? CmpInst::FCMP_UNE : CmpInst::ICMP_NE, v, Constant::getNullValue(v->getType()), DL);
                else if (v && p[4] != "f") {
                  unsigned tb = T->getScalarSizeInBits(), fb = v->getType()->getScalarSizeInBits();
                  c = ConstantFoldCastOperand(tb < fb ? Instruction::Trunc : tb == fb ? Instruction::BitCast : p[4] == "s" ? Instruction::SExt : Instruction::ZExt, v, T, DL);
                } else fail("legalization", "a static initializer calling " + cn);
              } else fail("legalization", "a static initializer calling " + cn);
            } else if (auto *br = dyn_cast<BranchInst>(&I)) {
              if (br->isUnconditional()) next = br->getSuccessor(0);
              else {
                auto *cond = dyn_cast_or_null<ConstantInt>(get(br->getCondition()));
                if (!cond) fail("legalization", "a static initializer branching on a value that is not constant");
                next = br->getSuccessor(cond->isZero() ? 1 : 0);
              }
              break;
            } else if (auto *sw = dyn_cast<SwitchInst>(&I)) {
              // a switch on a value the constants decide (VideoToolbox's VTMTSComputeFunction): its case, else default
              auto *cond = dyn_cast_or_null<ConstantInt>(get(sw->getCondition()));
              if (!cond) fail("legalization", "a static initializer switching on a value that is not constant");
              next = sw->findCaseValue(cond)->getCaseSuccessor();
              break;
            } else if (isa<ReturnInst>(&I)) {
              break;
            } else if (auto *sel = dyn_cast<SelectInst>(&I)) {
              auto *cond = dyn_cast_or_null<ConstantInt>(get(sel->getCondition()));
              if (cond) c = get(cond->isZero() ? sel->getFalseValue() : sel->getTrueValue());
            } else {
              SmallVector<Constant *, 4> ops;
              for (Value *o : I.operands()) { Constant *oc = get(o); if (!oc) { ops.clear(); break; } ops.push_back(oc); }
              if (ops.size() == I.getNumOperands()) {
                if (auto *cmp = dyn_cast<CmpInst>(&I)) c = ConstantFoldCompareInstOperands(cmp->getPredicate(), ops[0], ops[1], DL);
                else c = ConstantFoldInstOperands(&I, ops, DL);
              }
            }
            if (!c) {
              std::string t; raw_string_ostream os(t); I.print(os);
              fail("legalization", "a static initializer value that is not constant: " + StringRef(t).trim().substr(0, 160));
            }
            val[&I] = c;
          }
          prev = bb; bb = next;
        }
        for (auto &[g, c] : mem) { g->setInitializer(c); g->setConstant(true); }
        // and every load of them, also through a constant GEP (a flag array indexed by a constant), is that value
        for (Function &fn : M)
          for (Instruction &I : make_early_inc_range(instructions(fn)))
            if (auto *li = dyn_cast<LoadInst>(&I))
              if (auto *pc = dyn_cast<Constant>(li->getPointerOperand()))
                if (auto *g = dyn_cast<GlobalVariable>(getUnderlyingObject(pc)); g && mem.count(g))
                  if (Constant *c = ConstantFoldLoadFromConstPtr(pc, li->getType(), DL)) { li->replaceAllUsesWith(c); li->eraseFromParent(); }
        for (auto &[g, c] : mem) g->removeDeadConstantUsers();
      } catch (Fail &e) { later.push_back(f); if (!first) first = e; }
      if (later.size() == todo.size()) throw *first;
      todo = later;
    }
    if (ctors) ctors->eraseFromParent();
    if (staticInit) staticInit->eraseFromParent();
    for (Function *f : ctorFns) { f->removeDeadConstantUsers(); if (f->use_empty()) f->eraseFromParent(); }
  }
}

}  // namespace a2n
