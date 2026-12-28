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
};

// element (row, col) of the logical matrix: s0 is the step between columns, s1 between rows (a transposed operand
// arrives with the two swapped)
Value *at(IRBuilder<> &B, const Operand &t, Value *row, Value *col) {
  Value *i = B.CreateAdd(B.CreateMul(col, t.s0), B.CreateMul(row, t.s1));
  return B.CreateGEP(t.et, t.data, B.CreateSExt(i, B.getInt64Ty()));
}

// NVIDIA's cooperative matrices as their own lowering of GL_KHR_cooperative_matrix emits them (CPU oracle: the
// compiler turns the muladd into the tensor cores' HMMA). A 16x16 matrix is 8 elements per lane of a full warp; the
// i64 names its use, element type and shape
constexpr unsigned kTile = 16, kLanes = 32;
constexpr uint64_t kMatA16 = 0x80801090, kMatB16 = 0x808010a0, kMatC16 = 0x808010b0, kMatC32 = 0xc08010b0;

// C's tiles with f16 A and B, one warp to a tile, accumulated in f32. All 32 lanes of a warp run this together.
// `lin` is the thread's linear index in the threadgroup, `warp` and `warps` its warp's place among those that share
// the product; m, n and k are multiples of 16 and every operand's columns are contiguous
void tensorCoreTiles(Ctx &X, Function *fn, const Operand &A, const Operand &Bm, const Operand &Cm, Value *m, Value *n,
                     Value *k, Value *accumulate, Value *lin, Value *warp, Value *warps, BasicBlock *done) {
  IRBuilder<> &B = X.B;
  Type *i1 = B.getInt1Ty(), *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *none = B.getVoidTy();
  Type *p1 = PointerType::get(B.getContext(), 1);
  Type *v16 = FixedVectorType::get(B.getHalfTy(), 8), *v32 = FixedVectorType::get(B.getFloatTy(), 8);
  auto block = [&] { return BasicBlock::Create(B.getContext(), "", fn); };
  auto load = [&](Type *v, const Operand &o, Value *row, Value *col, uint64_t kind) -> Value * {
    const char *name = v == v16 ? "nv.load.coopmat.v8f16.p1.i32" : "nv.load.coopmat.v8f32.p1.i32";
    Value *stride = B.CreateMul(o.s1, B.getInt32(o.et->isFloatTy() ? 4 : 2));
    return B.CreateCall(X.decl(name, v, {p1, i32, i64, i32, i1, i32}),
                        {at(B, o, row, col), stride, B.getInt64(kind), lin, B.getFalse(), B.getInt32(516)});
  };
  auto convert = [&](const char *name, Type *to, Value *v, uint64_t toKind, uint64_t fromKind) -> Value * {
    return B.CreateCall(X.decl(name, to, {v->getType(), i64, i64, i32, i1, i32, i1}),
                        {v, B.getInt64(toKind), B.getInt64(fromKind), lin, B.getFalse(), B.getInt32(9), B.getFalse()});
  };
  const bool wide = Cm.et->isFloatTy();
  Value *across = B.CreateUDiv(n, B.getInt32(kTile));
  Value *tiles = B.CreateMul(B.CreateUDiv(m, B.getInt32(kTile)), across);
  BasicBlock *pre = B.GetInsertBlock(), *outer = block(), *body = block(), *prior = block(), *head = block(),
             *inner = block(), *store = block();
  B.CreateBr(outer);
  B.SetInsertPoint(outer);
  PHINode *tile = B.CreatePHI(i32, 2);
  tile->addIncoming(warp, pre);
  B.CreateCondBr(B.CreateICmpULT(tile, tiles), body, done);

  B.SetInsertPoint(body);
  Value *row = B.CreateMul(B.CreateUDiv(tile, across), B.getInt32(kTile));
  Value *col = B.CreateMul(B.CreateURem(tile, across), B.getInt32(kTile));
  Value *zero = Constant::getNullValue(v32);
  B.CreateCondBr(accumulate, prior, head);
  B.SetInsertPoint(prior);
  Value *old = wide ? load(v32, Cm, row, col, kMatC32)
                    : convert("nv.coopmat.convert.v8f32.v8f16", v32, load(v16, Cm, row, col, kMatC16), kMatC32, kMatC16);
  B.CreateBr(head);
  B.SetInsertPoint(head);
  PHINode *init = B.CreatePHI(v32, 2);
  init->addIncoming(zero, body);
  init->addIncoming(old, prior);
  B.CreateBr(inner);

  B.SetInsertPoint(inner);
  PHINode *j = B.CreatePHI(i32, 2), *acc = B.CreatePHI(v32, 2);
  Value *a = load(v16, A, row, j, kMatA16), *b = load(v16, Bm, j, col, kMatB16);
  Value *sum = B.CreateCall(X.decl("nv.coopmat.muladd.v8f32.v8f16.v8f16.v8f32", v32, {v16, v16, v32, i64, i64, i64, i32}),
                            {a, b, acc, B.getInt64(kMatA16), B.getInt64(kMatB16), B.getInt64(kMatC32), B.getInt32(0)});
  Value *nj = B.CreateAdd(j, B.getInt32(kTile));
  j->addIncoming(B.getInt32(0), head);
  j->addIncoming(nj, inner);
  acc->addIncoming(init, head);
  acc->addIncoming(sum, inner);
  B.CreateCondBr(B.CreateICmpULT(nj, k), inner, store);

  B.SetInsertPoint(store);
  Value *out = wide ? sum : convert("nv.coopmat.convert.v8f16.v8f32", v16, sum, kMatC16, kMatC32);
  const char *name = wide ? "nv.store.coopmat.p1.v8f32" : "nv.store.coopmat.p1.v8f16";
  B.CreateCall(X.decl(name, none, {p1, out->getType(), i32, i64, i32, i1, i32}),
               {at(B, Cm, row, col), out, B.CreateMul(Cm.s1, B.getInt32(wide ? 4 : 2)),
                B.getInt64(wide ? kMatC32 : kMatC16), lin, B.getFalse(), B.getInt32(524)});
  tile->addIncoming(B.CreateAdd(tile, warps), store);
  B.CreateBr(outer);
}

// for i in [0, count): acc = body(i, acc); the value after the last pass
Value *counted(IRBuilder<> &B, Function *fn, Value *count, Value *init, function_ref<Value *(Value *, Value *)> body) {
  auto block = [&] { return BasicBlock::Create(B.getContext(), "", fn); };
  BasicBlock *pre = B.GetInsertBlock(), *head = block(), *in = block(), *exit = block();
  B.CreateBr(head);
  B.SetInsertPoint(head);
  PHINode *i = B.CreatePHI(B.getInt32Ty(), 2), *acc = B.CreatePHI(init->getType(), 2);
  i->addIncoming(B.getInt32(0), pre);
  acc->addIncoming(init, pre);
  B.CreateCondBr(B.CreateICmpSLT(i, count), in, exit);
  B.SetInsertPoint(in);
  Value *next = body(i, acc);
  i->addIncoming(B.CreateAdd(i, B.getInt32(1)), B.GetInsertBlock());
  acc->addIncoming(next, B.GetInsertBlock());
  B.CreateBr(head);
  B.SetInsertPoint(exit);
  return acc;
}

// convolution2d over NHWC activations and HWIO weights, one output element at a time. Extents and descriptor vectors
// run fastest first: activations (C, W, H, N), weights (O, I, Kw, Kh), destination (O, W, H, N). The source position of
// a kernel tap is out * stride + origin + tap * dilation (a negative origin pads); outside the source it reads 0
void convolution(Ctx &X, Function *fn, Value *const desc[3], Value *const data[3], Type *const et[3], Value *first,
                 Value *step, BasicBlock *done) {
  IRBuilder<> &B = X.B;
  Type *f32 = B.getFloatTy();
  struct Tensor4 { Value *data, *s[4], *e[4]; Type *et; } t[3];
  for (unsigned i = 0; i < 3; ++i) {
    t[i].data = data[i]; t[i].et = et[i];
    for (unsigned d = 0; d < 4; ++d) { t[i].e[d] = word(B, desc[i], kExtent + 4 * d); t[i].s[d] = word(B, desc[i], kStride + 4 * d); }
  }
  Tensor4 &A = t[0], &W = t[1], &D = t[2];
  auto elem = [&](const Tensor4 &o, std::initializer_list<Value *> idx) {
    Value *linear = B.getInt32(0);
    unsigned d = 0;
    for (Value *i : idx) linear = B.CreateAdd(linear, B.CreateMul(i, o.s[d++]));
    return B.CreateGEP(o.et, o.data, B.CreateSExt(linear, B.getInt64Ty()));
  };
  auto widen = [&](Value *v) { return v->getType()->isFloatTy() ? v : B.CreateFPExt(v, f32); };
  auto umin = [&](Value *a, Value *b) { return B.CreateSelect(B.CreateICmpSLT(a, b), a, b); };
  // convolution2d_descriptor { int4 destination, int4 source, int2 kernel, activation layout, weights layout,
  // int2 strides, int2 dilations, int groups, bool relaxed, mode } (the headers allow NHWC, HWIO and one group)
  Value *md = fn->getArg(0), *origin = fn->getArg(8);
  auto arg = [&](unsigned off) { return word(B, md, off); };
  Value *ox = word(B, origin, 0), *oy = word(B, origin, 4);
  Value *O = umin(umin(arg(0), D.e[0]), W.e[0]), *CI = umin(umin(arg(16), A.e[0]), W.e[1]);
  Value *Kw = umin(arg(32), W.e[2]), *Kh = umin(arg(36), W.e[3]);
  Value *SW = umin(arg(20), A.e[1]), *SH = umin(arg(24), A.e[2]);
  Value *DW = umin(arg(4), D.e[1]), *DH = umin(arg(8), D.e[2]);
  Value *N = umin(umin(arg(12), D.e[3]), umin(arg(28), A.e[3]));
  Value *strideX = arg(48), *strideY = arg(52), *dilX = arg(56), *dilY = arg(60);
  Value *accumulate = B.CreateICmpNE(arg(72), B.getInt32(0));
  Value *total = B.CreateMul(B.CreateMul(O, DW), B.CreateMul(DH, N));
  Value *count = B.CreateSDiv(B.CreateAdd(B.CreateSub(total, first), B.CreateSub(step, B.getInt32(1))), step);
  Value *zero = ConstantFP::get(f32, 0.0);
  counted(B, fn, count, zero, [&](Value *n, Value *unused) -> Value * {
    Value *el = B.CreateAdd(first, B.CreateMul(n, step));
    Value *o = B.CreateURem(el, O), *rest = B.CreateUDiv(el, O);
    Value *x = B.CreateURem(rest, DW);
    rest = B.CreateUDiv(rest, DW);
    Value *y = B.CreateURem(rest, DH), *batch = B.CreateUDiv(rest, DH);
    Value *out = elem(D, {o, x, y, batch});
    auto block = [&] { return BasicBlock::Create(B.getContext(), "", fn); };
    BasicBlock *load = block(), *join = block(), *from = B.GetInsertBlock();
    B.CreateCondBr(accumulate, load, join);
    B.SetInsertPoint(load);
    Value *prior = widen(B.CreateLoad(D.et, out));
    B.CreateBr(join);
    B.SetInsertPoint(join);
    PHINode *init = B.CreatePHI(f32, 2);
    init->addIncoming(zero, from);
    init->addIncoming(prior, load);
    Value *sum = counted(B, fn, Kh, init, [&](Value *ky, Value *a) {
      Value *sy = B.CreateAdd(B.CreateAdd(B.CreateMul(y, strideY), oy), B.CreateMul(ky, dilY));
      return counted(B, fn, Kw, a, [&](Value *kx, Value *b) {
        Value *sx = B.CreateAdd(B.CreateAdd(B.CreateMul(x, strideX), ox), B.CreateMul(kx, dilX));
        Value *inside = B.CreateAnd(B.CreateICmpULT(sx, SW), B.CreateICmpULT(sy, SH));   // negative is above any size
        return counted(B, fn, B.CreateSelect(inside, CI, B.getInt32(0)), b, [&](Value *c, Value *acc) {
          Value *w = widen(B.CreateLoad(W.et, elem(W, {o, c, kx, ky})));
          Value *v = widen(B.CreateLoad(A.et, elem(A, {c, sx, sy, batch})));
          return B.CreateFAdd(acc, B.CreateFMul(w, v));
        });
      });
    });
    B.CreateStore(D.et->isFloatTy() ? sum : B.CreateFPTrunc(sum, D.et), out);
    return unused;
  });
  B.CreateBr(done);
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
            g && g->getAddressSpace() == 0 && g->isConstant() && g->hasInitializer() &&
            (g->getName().contains("matmul2d_descriptor") || g->getName().contains("convolution2d_descriptor")))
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
  // only what the entry reaches: a library's other kernels may ask for operations this one never runs
  std::set<const Function *> reached{entry};
  std::vector<const Function *> work{entry};
  while (!work.empty()) {
    const Function *f = work.back(); work.pop_back();
    for (const Instruction &i : instructions(f))
      for (const Value *v : i.operands())
        if (auto *g = dyn_cast<Function>(v->stripPointerCasts()); g && reached.insert(g).second) work.push_back(g);
  }
  auto used = [&](const Function &f) {
    for (const User *u : f.users())
      if (auto *i = dyn_cast<Instruction>(u); i && reached.count(i->getFunction())) return true;
    return false;
  };
  std::vector<Function *> ops, sizes;
  for (Function &f : M) {
    if (!f.isDeclaration() || !used(f)) continue;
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
    const bool conv = n.consume_front("__tensorops_impl_convolution2d_op_run_");
    if (!conv && !n.consume_front("__tensorops_impl_matmul2d_op_run_")) fail("intrinsic", f->getName().str() + " (tensor operation)");
    const bool single = !conv && n.consume_front("single_thread_");
    SmallVector<StringRef, 6> p;
    n.split(p, '_');
    // (descriptor, then three of (operand, its descriptor type), [threads], [the convolution's int2 origin])
    if (p.size() != 6 || f->arg_size() != (conv ? 9u : single ? 7u : 8u)) fail("intrinsic", f->getName().str() + " (tensor operands)");

    f->setSection("");
    f->setLinkage(GlobalValue::InternalLinkage);
    f->removeFnAttr(Attribute::NoInline);
    f->removeFnAttr(Attribute::OptimizeNone);
    BasicBlock *start = BasicBlock::Create(C, "", f);
    B.SetInsertPoint(start);
    Value *desc[3], *data[3];
    Type *et[3];
    for (unsigned i = 0; i < 3; ++i) {
      StringRef space = p[2 * i], type = p[2 * i + 1];
      if (space != "dv" && space != "th" && space != "tg") fail("intrinsic", f->getName().str() + " (tensor address space " + space.str() + ")");
      if (type != "f32" && type != "f16") fail("intrinsic", f->getName().str() + " (tensor type " + type.str() + ")");
      Value *op = f->getArg(1 + 2 * i);
      // a device tensor object holds the pointer to the descriptor; an inline one (over thread or threadgroup memory)
      // is the descriptor, which holds the pointer itself
      desc[i] = space == "dv" ? B.CreateLoad(PointerType::get(C, 1), op) : op;
      et[i] = type == "f32" ? Type::getFloatTy(C) : Type::getHalfTy(C);
      data[i] = space == "dv" ? (Value *)B.CreateIntToPtr(B.CreateLoad(B.getInt64Ty(), desc[i]), PointerType::get(C, 1))
                              : (Value *)B.CreateLoad(PointerType::get(C, space == "tg" ? 3 : 0), desc[i]);
    }
    auto umin = [&](Value *a, Value *b) { return B.CreateSelect(B.CreateICmpSLT(a, b), a, b); };

    // which elements this thread computes: all of them, or one in every `threads` of the group that runs it
    Value *first = B.getInt32(0), *step = B.getInt32(1), *lin = nullptr, *threads = nullptr;
    if (!single) {
      Value *l = X.sreg3(38, "nv.glv.adjust_local_id"), *s = X.sreg3(41, "nv.glv.adjust_workgroup_size");
      auto e = [&](Value *x, unsigned i) { return B.CreateExtractElement(x, i); };
      lin = B.CreateAdd(e(l, 0), B.CreateMul(e(s, 0), B.CreateAdd(e(l, 1), B.CreateMul(e(s, 1), e(l, 2)))));
      // the executing group is the block of `threads` thread indices that holds this one; the threadgroup's end may
      // cut it short, and then the threads that exist share the work
      threads = f->getArg(7);
      Value *t = B.CreateAdd(B.CreateAnd(lin, B.getInt32(~31u)), X.sreg(12));
      Value *base = B.CreateMul(B.CreateUDiv(t, threads), threads);
      Value *left = B.CreateSub(B.CreateMul(B.CreateMul(e(s, 0), e(s, 1)), e(s, 2)), base);
      step = B.CreateSelect(B.CreateICmpULT(left, threads), left, threads);
      first = B.CreateSub(t, base);
    }
    Function *fn = f;
    auto block = [&] { return BasicBlock::Create(C, "", fn); };
    BasicBlock *done = block();
    if (conv) {
      convolution(X, fn, desc, data, et, first, step, done);
      B.SetInsertPoint(done);
      // a shared convolution's writes are visible to the simdgroup when run() returns; one thread alone (it may be in
      // divergent flow) takes no barrier
      BasicBlock *shared = block(), *end = block();
      B.CreateCondBr(B.CreateICmpUGT(threads, B.getInt32(1)), shared, end);
      B.SetInsertPoint(shared);
      B.CreateCall(X.decl("air.simdgroup.barrier", B.getVoidTy(), {X.i32(), X.i32()}), {B.getInt32(7), B.getInt32(4)});
      B.CreateBr(end);
      B.SetInsertPoint(end);
      B.CreateRetVoid();
      continue;
    }
    Value *md = f->getArg(0);   // matmul2d_descriptor { i32 m, n, k; i8 transposeLeft, transposeRight, reduced; i32 mode }
    auto flag = [&](unsigned off) { return B.CreateICmpNE(B.CreateLoad(B.getInt8Ty(), field(B, md, off)), B.getInt8(0)); };
    Value *m = word(B, md, 0), *cols = word(B, md, 4), *k = word(B, md, 8);
    Value *trA = flag(12), *trB = flag(13), *accumulate = B.CreateICmpNE(word(B, md, 16), B.getInt32(0));
    Operand t[3];
    for (unsigned i = 0; i < 3; ++i) {
      t[i].data = data[i]; t[i].et = et[i];
      t[i].e0 = word(B, desc[i], kExtent); t[i].e1 = word(B, desc[i], kExtent + 4);
      t[i].s0 = word(B, desc[i], kStride); t[i].s1 = word(B, desc[i], kStride + 4);
    }
    Operand &A = t[0], &Bm = t[1], &Cm = t[2];
    // m, n, k are the tile's sizes, clipped to the tensors' extents; k = -1 is dynamic, from the extents alone.
    // Dimension 0 is the columns: A = (K, M), B = (N, K), C = (N, M), and each transposed swaps its two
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

    Value *total = B.CreateMul(m, cols);
    // a product shared by whole warps, over device tensors in half precision, runs on the tensor cores when its sizes
    // are whole tiles; the loops below keep everything else. Every test here has one answer for the whole warp
    const bool device = p[0] == "dv" && p[2] == "dv" && p[4] == "dv";
    if (!single && device && X.stage == "kernel" && A.et->isHalfTy() && Bm.et->isHalfTy()) {
      Value *whole = B.CreateOr(B.CreateOr(m, cols), k);
      Value *fits = B.CreateICmpEQ(B.CreateAnd(whole, B.getInt32(kTile - 1)), B.getInt32(0));
      for (Value *positive : {m, cols, k}) fits = B.CreateAnd(fits, B.CreateICmpSGT(positive, B.getInt32(0)));
      for (const Operand &o : t) fits = B.CreateAnd(fits, B.CreateICmpEQ(o.s0, B.getInt32(1)));
      Value *warps = B.CreateOr(threads, step);
      fits = B.CreateAnd(fits, B.CreateICmpEQ(B.CreateAnd(warps, B.getInt32(kLanes - 1)), B.getInt32(0)));
      BasicBlock *cores = block(), *loops = block();
      B.CreateCondBr(fits, cores, loops);
      B.SetInsertPoint(cores);
      BasicBlock *end = block();
      tensorCoreTiles(X, fn, A, Bm, Cm, m, cols, k, accumulate, lin, B.CreateUDiv(first, B.getInt32(kLanes)),
                      B.CreateUDiv(step, B.getInt32(kLanes)), end);
      B.SetInsertPoint(end);
      B.CreateBr(done);
      B.SetInsertPoint(loops);
    }
    BasicBlock *pre = B.GetInsertBlock(), *outer = block(), *body = block(), *inner = block(), *store = block();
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
  // an inline tensor over threadgroup memory keeps a threadgroup pointer, which must reach lowerMemory as that: SROA
  // forwards it from the descriptor (promoteTensorDescriptors)
  const unsigned space = n.ends_with(".local") ? 3 : 0;
  Value *data = n.contains("_private_tensor.") ? (Value *)B.CreateLoad(PointerType::get(X.C, space), d)
                                               : (Value *)B.CreateIntToPtr(B.CreateLoad(B.getInt64Ty(), d), PointerType::get(X.C, 1));
  Value *p = B.CreateGEP(B.getInt8Ty(), data, bytes);
  return p->getType() == ci->getType() ? p : B.CreateAddrSpaceCast(p, ci->getType());
}

// the descriptors' fields and the private pointers in them become values again
void Translation::promoteTensorDescriptors() {
  if (!X.usesTensors) return;
  // Apple allocates a descriptor as `alloca i8, i64 48`, which SROA skips as an array allocation: make it one array
  std::vector<AllocaInst *> arrays;
  for (Instruction &i : instructions(entry))
    if (auto *a = dyn_cast<AllocaInst>(&i); a && a->isArrayAllocation() && isa<ConstantInt>(a->getArraySize())) arrays.push_back(a);
  for (AllocaInst *a : arrays) {
    IRBuilder<> b(a);
    AllocaInst *one = b.CreateAlloca(ArrayType::get(a->getAllocatedType(), cast<ConstantInt>(a->getArraySize())->getZExtValue()));
    one->setAlignment(a->getAlign());
    a->replaceAllUsesWith(one); a->eraseFromParent();
  }
  PassBuilder pb;
  FunctionAnalysisManager fam; pb.registerFunctionAnalyses(fam);
  LoopAnalysisManager lam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
  pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerLoopAnalyses(lam);
  pb.crossRegisterProxies(lam, fam, cam, mam);
  FunctionPassManager fpm; fpm.addPass(SROAPass(SROAOptions::PreserveCFG)); fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
  fpm.run(*entry, fam);
}

}  // namespace a2n
