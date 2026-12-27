// SPDX-License-Identifier: GPL-3.0-only
// Metal 4 tensors (Shader ML). A [[buffer(n)]] tensor argument is a buffer that holds a descriptor NVGMetal writes, and
// an inline tensor is the same descriptor in the shader's own memory (docs/METAL4.md):
//   { i64 data; i32 element bytes; i32 rank; i32 extent[4]; i32 stride[4] (in elements) }
// The operations AIR leaves to the driver (__tensorops_impl_*) get a body here, before inlining; the air.*_tensor
// intrinsics are lowered with the other AIR calls. matmul2d is plain loops for now (not on Tensor cores).
#include "translation.h"

namespace a2n {

namespace {
constexpr unsigned kRankMax = 4, kDescBytes = 48, kElem = 8, kRank = 12, kExtent = 16, kStride = 32;

Value *field(IRBuilder<> &B, Value *desc, unsigned off) { return B.CreateConstInBoundsGEP1_64(B.getInt8Ty(), desc, off); }
Value *word(IRBuilder<> &B, Value *desc, unsigned off) { return B.CreateAlignedLoad(B.getInt32Ty(), field(B, desc, off), Align(4)); }

// one operand of a matmul: its descriptor, element type and whether the matrix is stored transposed
struct Operand {
  Value *data, *s0, *s1, *e0, *e1;
  Type *et;
  bool transposed = false;
};

// element (row, col) of the logical matrix: a tensor's dimension 0 is the column, unless transposed
Value *at(IRBuilder<> &B, const Operand &t, Value *row, Value *col) {
  Value *x = t.transposed ? row : col, *y = t.transposed ? col : row;
  Value *i = B.CreateAdd(B.CreateMul(x, t.s0), B.CreateMul(y, t.s1));
  return B.CreateGEP(t.et, t.data, B.CreateSExt(i, B.getInt64Ty()));
}
}  // namespace

// The argument node of a tensor is read as a buffer's (the buffer is its descriptor); the type name stays "tensor<..>",
// which is how NVGMetal and the reflection tell them apart
void retagTensorArgs(Module &M) {
  SmallPtrSet<MDNode *, 32> seen;
  std::vector<MDNode *> work;
  for (NamedMDNode &nm : M.named_metadata())
    for (MDNode *n : nm.operands()) work.push_back(n);
  while (!work.empty()) {
    MDNode *n = work.back(); work.pop_back();
    if (!n || !seen.insert(n).second) continue;
    for (unsigned i = 0; i < n->getNumOperands(); ++i) {
      Metadata *op = n->getOperand(i).get();
      if (auto *s = dyn_cast_or_null<MDString>(op); s && i == 1 && s->getString() == "air.tensor")
        n->replaceOperandWith(i, MDString::get(M.getContext(), "air.buffer"));
      else if (auto *c = dyn_cast_or_null<MDNode>(op)) work.push_back(c);
    }
  }
}

// Before inlining: the descriptor's size becomes a constant, so the alloca that holds an inline tensor is a static one,
// and a matmul2d_descriptor constant (Apple leaves it in address space 0) is written field by field where it is copied
static void prepareTensorModule(Module &M, const std::vector<Function *> &sizes) {
  std::vector<Instruction *> fold;
  for (Function *f : sizes)
    for (User *u : make_early_inc_range(f->users()))
      if (auto *ci = dyn_cast<CallInst>(u)) {
        for (User *cu : ci->users()) if (auto *i = dyn_cast<Instruction>(cu)) fold.push_back(i);
        ci->replaceAllUsesWith(ConstantInt::get(ci->getType(), kDescBytes));
        ci->eraseFromParent();
      }
  std::set<Function *> constant;
  for (Instruction *i : fold) {
    Function *f = i->getFunction();
    if (Constant *c = ConstantFoldInstruction(i, M.getDataLayout())) {
      i->replaceAllUsesWith(c); i->eraseFromParent();
      if (auto *ret = dyn_cast<ReturnInst>(f->getEntryBlock().getTerminator()); ret && ret->getReturnValue() == c) constant.insert(f);
    }
  }
  for (Function *f : constant)
    for (User *u : make_early_inc_range(f->users()))
      if (auto *ci = dyn_cast<CallInst>(u)) {
        ci->replaceAllUsesWith(cast<ReturnInst>(f->getEntryBlock().getTerminator())->getReturnValue());
        ci->eraseFromParent();
      }

  std::vector<MemCpyInst *> copies;
  for (Function &f : M)
    for (Instruction &i : instructions(f))
      if (auto *mc = dyn_cast<MemCpyInst>(&i))
        if (auto *g = dyn_cast<GlobalVariable>(mc->getRawSource()->stripPointerCasts());
            g && g->getAddressSpace() == 0 && g->isConstant() && g->hasInitializer() && g->getName().contains("matmul2d_descriptor"))
          copies.push_back(mc);
  for (MemCpyInst *mc : copies) {
    auto *g = cast<GlobalVariable>(mc->getRawSource()->stripPointerCasts());
    auto *st = cast<StructType>(g->getValueType());
    const StructLayout *layout = M.getDataLayout().getStructLayout(st);
    IRBuilder<> b(mc);
    for (unsigned e = 0; e < st->getNumElements(); ++e)
      b.CreateStore(g->getInitializer()->getAggregateElement(e),
                    b.CreateConstInBoundsGEP1_64(b.getInt8Ty(), mc->getRawDest(), layout->getElementOffset(e)));
    mc->eraseFromParent();
    g->removeDeadConstantUsers();
    if (g->use_empty()) g->eraseFromParent();
  }
}

void Translation::lowerTensorOps() {
  std::vector<Function *> ops, sizes;
  for (Function &f : M) {
    if (!f.isDeclaration() || f.use_empty()) continue;
    StringRef n = f.getName();
    if (n.starts_with("__tensorops_impl_")) ops.push_back(&f);
    if (n.starts_with("air.get_descriptor_size_tensor")) sizes.push_back(&f);
    if (n.starts_with("__tensorops_impl_") || (n.starts_with("air.") && (n.ends_with("_tensor") || n.contains("_tensor."))))
      X.usesTensors = true;
  }
  if (!X.usesTensors) return;
  prepareTensorModule(M, sizes);
  for (Function *f : ops) {
    StringRef n = f->getName();
    if (!n.consume_front("__tensorops_impl_matmul2d_op_run_")) fail("intrinsic", f->getName().str() + " (tensor operation)");
    const bool single = n.consume_front("single_thread_");
    SmallVector<StringRef, 6> p;
    n.split(p, '_');
    if (p.size() != 6 || f->arg_size() != (single ? 7u : 8u)) fail("intrinsic", f->getName().str() + " (tensor operands)");

    f->setSection("");
    f->setLinkage(GlobalValue::InternalLinkage);
    f->removeFnAttr(Attribute::NoInline);
    f->removeFnAttr(Attribute::OptimizeNone);
    BasicBlock *start = BasicBlock::Create(C, "", f);
    B.SetInsertPoint(start);
    Value *md = f->getArg(0);   // matmul2d_descriptor { i32 m, n, k; i8 transposeLeft, transposeRight, reduced; i32 mode }
    auto flag = [&](unsigned off) { return B.CreateICmpNE(B.CreateLoad(B.getInt8Ty(), field(B, md, off)), B.getInt8(0)); };
    Value *m = word(B, md, 0), *cols = word(B, md, 4), *k = word(B, md, 8);
    Value *trA = flag(12), *trB = flag(13), *accumulate = B.CreateICmpNE(word(B, md, 16), B.getInt32(0));

    Operand t[3];
    for (unsigned i = 0; i < 3; ++i) {
      StringRef space = p[2 * i], type = p[2 * i + 1];
      if (space != "dv" && space != "th") fail("intrinsic", f->getName().str() + " (tensor address space " + space.str() + ")");
      if (type != "f32" && type != "f16") fail("intrinsic", f->getName().str() + " (tensor type " + type.str() + ")");
      Value *op = f->getArg(1 + 2 * i);
      // a device tensor object holds the pointer to the descriptor; a thread (inline) one is the descriptor
      Value *d = space == "dv" ? B.CreateLoad(PointerType::get(C, 1), op) : op;
      t[i].et = type == "f32" ? Type::getFloatTy(C) : Type::getHalfTy(C);
      t[i].data = space == "dv" ? (Value *)B.CreateIntToPtr(B.CreateLoad(B.getInt64Ty(), d), PointerType::get(C, 1))
                                  : (Value *)B.CreateLoad(PointerType::get(C, 0), d);
      t[i].e0 = word(B, d, kExtent); t[i].e1 = word(B, d, kExtent + 4);
      t[i].s0 = word(B, d, kStride); t[i].s1 = word(B, d, kStride + 4);
    }
    Operand &A = t[0], &Bm = t[1], &Cm = t[2];
    // m, n, k are the tile's sizes, clipped to the tensors' extents; k = -1 is dynamic, from the extents alone.
    // Dimension 0 is the columns: A = (K, M), B = (N, K), C = (N, M), and each transposed swaps its two
    auto umin = [&](Value *a, Value *b) { return B.CreateSelect(B.CreateICmpSLT(a, b), a, b); };
    Value *kExt = umin(B.CreateSelect(trA, A.e1, A.e0), B.CreateSelect(trB, Bm.e0, Bm.e1));
    k = B.CreateSelect(B.CreateICmpSLT(k, B.getInt32(0)), kExt, umin(k, kExt));
    m = umin(umin(m, Cm.e1), B.CreateSelect(trA, A.e0, A.e1));
    cols = umin(umin(cols, Cm.e0), B.CreateSelect(trB, Bm.e1, Bm.e0));
    // the transposes are run-time flags: swap strides so that at() needs no branch
    auto orient = [&](Operand &o, Value *tr) {
      Value *s0 = B.CreateSelect(tr, o.s1, o.s0), *s1 = B.CreateSelect(tr, o.s0, o.s1);
      o.s0 = s0; o.s1 = s1;
    };
    orient(A, trA); orient(Bm, trB);

    // which elements this thread computes: all of them, or one in every `threads` of the group that runs it
    Value *first = B.getInt32(0), *step = B.getInt32(1);
    if (!single) {
      Value *l = X.sreg3(38, "nv.glv.adjust_local_id"), *s = X.sreg3(41, "nv.glv.adjust_workgroup_size");
      auto e = [&](Value *x, unsigned i) { return B.CreateExtractElement(x, i); };
      Value *lin = B.CreateAdd(e(l, 0), B.CreateMul(e(s, 0), B.CreateAdd(e(l, 1), B.CreateMul(e(s, 1), e(l, 2)))));
      // the executing group is the block of `threads` thread indices that holds this one; the threadgroup's end may
      // cut it short, and then the threads that exist share the work
      Value *threads = f->getArg(7), *t = B.CreateAdd(B.CreateAnd(lin, B.getInt32(~31u)), X.sreg(12));
      Value *base = B.CreateMul(B.CreateUDiv(t, threads), threads);
      Value *left = B.CreateSub(B.CreateMul(B.CreateMul(e(s, 0), e(s, 1)), e(s, 2)), base);
      step = B.CreateSelect(B.CreateICmpULT(left, threads), left, threads);
      first = B.CreateSub(t, base);
    }
    Value *total = B.CreateMul(m, cols);

    Function *fn = f;
    auto block = [&] { return BasicBlock::Create(C, "", fn); };
    BasicBlock *pre = B.GetInsertBlock(), *outer = block(), *body = block(), *inner = block(), *store = block(), *done = block();
    B.CreateBr(outer);
    B.SetInsertPoint(outer);
    PHINode *el = B.CreatePHI(B.getInt32Ty(), 2);
    el->addIncoming(first, pre);
    B.CreateCondBr(B.CreateICmpSLT(el, total), body, done);

    B.SetInsertPoint(body);
    Value *row = B.CreateSDiv(el, cols), *col = B.CreateSRem(el, cols);
    Value *cp = at(B, Cm, row, col);
    Type *f32 = Type::getFloatTy(C);
    auto widen = [&](Value *v) { return v->getType()->isFloatTy() ? v : B.CreateFPExt(v, f32); };
    BasicBlock *load = block(), *zero = B.GetInsertBlock();
    BasicBlock *join = block();
    B.CreateCondBr(accumulate, load, join);
    B.SetInsertPoint(load);
    Value *prior = widen(B.CreateLoad(Cm.et, cp));
    B.CreateBr(join);
    B.SetInsertPoint(join);
    PHINode *init = B.CreatePHI(f32, 2);
    init->addIncoming(ConstantFP::get(f32, 0.0), zero);
    init->addIncoming(prior, load);
    B.CreateCondBr(B.CreateICmpSGT(k, B.getInt32(0)), inner, store);

    B.SetInsertPoint(inner);
    PHINode *j = B.CreatePHI(B.getInt32Ty(), 2), *acc = B.CreatePHI(f32, 2);
    Value *a = widen(B.CreateLoad(A.et, at(B, A, row, j))), *b = widen(B.CreateLoad(Bm.et, at(B, Bm, j, col)));
    Value *sum = B.CreateFAdd(acc, B.CreateFMul(a, b)), *nj = B.CreateAdd(j, B.getInt32(1));
    j->addIncoming(B.getInt32(0), join); j->addIncoming(nj, inner);
    acc->addIncoming(init, join); acc->addIncoming(sum, inner);
    B.CreateCondBr(B.CreateICmpSLT(nj, k), inner, store);

    B.SetInsertPoint(store);
    PHINode *res = B.CreatePHI(f32, 2);
    res->addIncoming(init, join); res->addIncoming(sum, inner);
    Value *out = res;
    if (!Cm.et->isFloatTy()) out = B.CreateFPTrunc(res, Cm.et);
    B.CreateStore(out, cp);
    el->addIncoming(B.CreateAdd(el, step), store);
    B.CreateBr(outer);

    B.SetInsertPoint(done);
    // a shared product: its writes are visible to the simdgroup when run() returns
    if (!single)
      B.CreateCall(X.decl("air.simdgroup.barrier", B.getVoidTy(), {X.i32(), X.i32()}), {B.getInt32(7), B.getInt32(4)});
    B.CreateRetVoid();
  }
}

// air.get_descriptor_size_tensor, air.init_strided_private_tensor, air.get_extent_*_tensor, air.get_data_pointer_*_tensor
Value *Lower::tensor(CallInst *ci, StringRef n) {
  auto load = [&](Type *t, Value *p, unsigned i) { return B.CreateLoad(t, B.CreateConstInBoundsGEP1_64(t, p, i)); };
  auto rankOf = [&](unsigned op) {
    auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(op));
    if (!c || c->getZExtValue() < 1 || c->getZExtValue() > kRankMax) fail("intrinsic", n.str() + " of an unsupported rank");
    return (unsigned)c->getZExtValue();
  };
  // threadgroup memory is addressed by words in this translator: a descriptor cannot keep a pointer into it yet
  if (n.ends_with(".local")) fail("intrinsic", n.str() + " (tensors over threadgroup memory)");
  if (n.starts_with("air.init_strided_private_tensor.")) {
    Value *d = ci->getArgOperand(0), *data = ci->getArgOperand(2), *ext = ci->getArgOperand(3), *str = ci->getArgOperand(4);
    const unsigned rank = rankOf(1);
    auto *ty = dyn_cast<ConstantInt>(ci->getArgOperand(5));
    // element type codes (fixtures/tensor_types): float half bfloat int8 uint8 int16 uint16 int32 uint32
    static constexpr unsigned bytes[] = {4, 2, 2, 1, 1, 2, 2, 4, 4};
    if (!ty || ty->getZExtValue() >= std::size(bytes)) fail("intrinsic", n.str() + " of an unsupported element type");
    B.CreateStore(data, d);
    B.CreateStore(B.getInt32(bytes[ty->getZExtValue()]), field(B, d, kElem));
    B.CreateStore(B.getInt32(rank), field(B, d, kRank));
    for (unsigned i = 0; i < kRankMax; ++i) {
      B.CreateStore(i < rank ? (Value *)load(B.getInt32Ty(), ext, i) : (Value *)B.getInt32(1), field(B, d, kExtent + 4 * i));
      B.CreateStore(i < rank ? (Value *)load(B.getInt32Ty(), str, i) : (Value *)B.getInt32(0), field(B, d, kStride + 4 * i));
    }
    return nullptr;
  }
  Value *d = ci->getArgOperand(0);
  const unsigned rank = rankOf(1);
  if (n.starts_with("air.get_extent_")) {
    Value *dim = B.CreateZExt(ci->getArgOperand(2), B.getInt32Ty());
    Value *p = B.CreateGEP(B.getInt32Ty(), field(B, d, kExtent), dim);
    return B.CreateZExtOrTrunc(B.CreateLoad(B.getInt32Ty(), p), ci->getType());
  }
  Value *idx = ci->getArgOperand(2), *linear = B.getInt32(0);
  for (unsigned i = 0; i < rank; ++i)
    linear = B.CreateAdd(linear, B.CreateMul(load(B.getInt32Ty(), idx, i), word(B, d, kStride + 4 * i)));
  Value *bytes = B.CreateMul(B.CreateSExt(linear, B.getInt64Ty()), B.CreateZExt(word(B, d, kElem), B.getInt64Ty()));
  // an inline (private) descriptor holds the pointer itself, a device one the address NVGMetal wrote
  Value *data = n.contains("_private_tensor.") ? (Value *)B.CreateLoad(PointerType::get(X.C, 0), d)
                                               : (Value *)B.CreateIntToPtr(B.CreateLoad(B.getInt64Ty(), d), PointerType::get(X.C, 1));
  Value *p = B.CreateGEP(B.getInt8Ty(), data, bytes);
  return p->getType() == ci->getType() ? p : B.CreateAddrSpaceCast(p, ci->getType());
}

// the descriptors' fields and the private pointers in them become values again
void Translation::promoteTensorDescriptors() {
  if (!X.usesTensors) return;
  PassBuilder pb;
  FunctionAnalysisManager fam; pb.registerFunctionAnalyses(fam);
  LoopAnalysisManager lam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
  pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerLoopAnalyses(lam);
  pb.crossRegisterProxies(lam, fam, cam, mam);
  FunctionPassManager fpm; fpm.addPass(SROAPass(SROAOptions::PreserveCFG)); fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
  fpm.run(*entry, fam);
}

}  // namespace a2n
