#include "lower.h"

namespace a2n {

// nullptr: lowered and erased (void); otherwise the replacement
void Lower::call(CallInst *ci) {
  Function *f = ci->getCalledFunction();
  if (!f) {
    // an empty inline asm (ANGLE's optimization barrier, asm volatile("" ::: "memory") or asm("" : "+r"(x))): no
    // instruction to run; a value it returns is its tied operand, unchanged
    if (auto *ia = dyn_cast<InlineAsm>(ci->getCalledOperand()); ia && StringRef(ia->getAsmString()).trim().empty()) {
      Value *r = nullptr;
      if (!ci->getType()->isVoidTy()) {
        for (Value *op : ci->args()) if (op->getType() == ci->getType()) { r = op; break; }
        if (!r) fail("legalization", "an empty inline asm whose result is none of its operands");
        ci->replaceAllUsesWith(r);
      }
      ci->eraseFromParent();
      return;
    }
    fail("legalization", ci->isInlineAsm() ? "inline asm that is not empty" : "indirect call (visible functions need linking)");
  }
  StringRef n = f->getName();
  if (n.starts_with("llvm.agx")) {   // Apple GPU intrinsics: NVIDIA's compiler returns no code for one, without a word
    B.SetInsertPoint(ci);
    Value *m = agxMatmad(ci, n);
    ci->replaceAllUsesWith(m); ci->eraseFromParent();
    return;
  }
  if (!n.starts_with("air.")) return;
  B.SetInsertPoint(ci);
  Value *r = nullptr; bool handled = true;
  if (n.starts_with("air.convert.")) r = convert(ci, n);
  else if (n.starts_with("air.atomic.") && n != "air.atomic.fence") r = atomic(ci, n);   // the fence is a barrier (below)
  else if (n == "air.intersect" || n.starts_with("air.intersect.")) r = intersect(ci, n);
  else if (n.ends_with("_tensor") || n.contains("_tensor.")) r = tensor(ci, n);
  else if (n.starts_with("air.get_simdgroup_size.")) r = ConstantInt::get(ci->getType(), 32);   // threads_per_simdgroup
  else if (n.contains("_intersection_query")) { bool gone = false; r = query(ci, n, gone); }
  else if (n == "air.get_null_intersection_function_table") r = Constant::getNullValue(ci->getType());
  else if (n.starts_with("air.get_num_samples.") && ci->arg_size() <= 1 && ci->getType()->isIntegerTy())
    // the render target's sample count: fixed per pipeline (rasterSampleCount, given by --samples). ANGLE's
    // alpha-to-coverage emulation reads it on WebGL fragments (VSBM in Brave, K1 0652)
    r = ConstantInt::get(ci->getType(), X.samples);
  else if (n == "air.wg.barrier" || n == "air.simdgroup.barrier" || n.starts_with("air.mem.barrier") || n == "air.atomic.fence") {
    unsigned flags = 0;
    if (auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(0))) flags = c->getZExtValue();
    if (n == "air.wg.barrier") { B.CreateCall(X.decl("llvm.nvvm.barrier0", B.getVoidTy(), {})); X.usesBarrier = true; }
    auto membar = [&](unsigned m) { B.CreateCall(X.decl("llvm.nvvm.membar", B.getVoidTy(), {X.i32()}), {B.getInt32(m)}); };
    if (flags & 2) membar(n == "air.wg.barrier" ? 17 : 17);
    if (flags & (1 | 4)) membar(0);
    if (n == "air.simdgroup.barrier" && !flags) membar(17);
  } else if (n.starts_with("air.simd_") || n.starts_with("air.quad_")) r = simd(ci, n);
  else if (n == "air.set_threadgroups_per_grid_mesh_properties") {
    if (X.stage != "object" || !X.grid) fail("intrinsic", n.str() + " outside an object function");
    Value *v = ci->getArgOperand(1);
    if (v->getType() != FixedVectorType::get(X.i32(), 3)) fail("intrinsic", n.str() + " of a grid that is not a uint3");
    X.taskGrid(B.CreateExtractElement(v, uint64_t(0)), B.CreateExtractElement(v, 1), B.CreateExtractElement(v, 2));
  } else if (n == "air.discard_fragment") {
    B.CreateCall(X.decl("llvm.nvvm.discard.fragment", B.getVoidTy(), {B.getInt1Ty()}), {B.getTrue()});
    B.CreateCall(X.decl("llvm.nvvm.exit", B.getVoidTy(), {}));
    X.usesDiscard = true;
  } else if (n.starts_with("air.dfdx") || n.starts_with("air.dfdy") || n.starts_with("air.fwidth")) {
    bool coarse = n.contains("coarse");
    auto d = [&](const char *axis, Value *v) {
      return mapScalar(B, v, [&](Value *s) {
        Value *x = s->getType()->isFloatTy() ? s : B.CreateFPExt(s, X.f32());
        Value *r = B.CreateCall(X.decl(std::string("llvm.nvvm.") + axis + (coarse ? ".coarse.f32" : ".fine.f32"), X.f32(), {X.f32()}, true), {x});
        return s->getType()->isFloatTy() ? r : B.CreateFPTrunc(r, s->getType());
      });
    };
    Value *v = ci->getArgOperand(0);
    if (n.starts_with("air.dfdx")) r = d("dfdx", v);
    else if (n.starts_with("air.dfdy")) r = d("dfdy", v);
    else r = B.CreateFAdd(B.CreateUnaryIntrinsic(Intrinsic::fabs, d("dfdx", v)), B.CreateUnaryIntrinsic(Intrinsic::fabs, d("dfdy", v)));
  } else if (n.starts_with("air.simdgroup_async_copy_1d") || n.starts_with("air.simdgroup_async_copy_2d")) {
    // simdgroup_event::async_copy, done synchronously: the simdgroup's active lanes share the elements (lane rank r
    // of k takes r, r + k, ...), then the event is a non-null handle whose wait is the simdgroup barrier. Operands
    // (the MSL header's __metal_simdgroup_async_copy_*):
    //   1d: elem size, elem align, dst, src, n elements
    //   2d: elem size, elem align, dst, dst elements per row, dst elem stride, dst tile (w, h),
    //       src, src elements per row, src elem stride, src tile (w, h), src offset (x, y), clamp mode
    //   the dst tile is written whole; an element outside the src tile is 0 (clamp_to_zero, 0) or the nearest edge
    //   element (clamp_to_edge, 1)
    X.usesSubgroup = true;
    bool two = n.starts_with("air.simdgroup_async_copy_2d");
    auto a = [&](unsigned i) { return ci->getArgOperand(i); };
    auto *esz = dyn_cast<ConstantInt>(a(0)), *eal = dyn_cast<ConstantInt>(a(1));
    if (!esz || !eal || ci->arg_size() < (two ? 12u : 5u)) fail("intrinsic", n.str() + " with an element size that is not a constant");
    uint64_t size = esz->getZExtValue(), align = eal->getZExtValue();
    unsigned wb = size % 4 == 0 && align % 4 == 0 ? 4 : size % 2 == 0 && align % 2 == 0 ? 2 : 1;   // the word copied
    Type *W = IntegerType::get(X.C, wb * 8), *I64 = B.getInt64Ty();
    uint64_t words = size / wb;
    Value *mask = ballot(B.getTrue()), *lane = X.sreg(12);
    Value *rank = B.CreateZExt(B.CreateUnaryIntrinsic(Intrinsic::ctpop, B.CreateAnd(mask, B.CreateSub(B.CreateShl(B.getInt32(1), lane), B.getInt32(1)))), I64);
    Value *cnt = B.CreateZExt(B.CreateUnaryIntrinsic(Intrinsic::ctpop, mask), I64);
    auto i64 = [&](Value *v) { return B.CreateZExtOrTrunc(v, I64); };
    auto el = [&](Value *v, unsigned k) { return i64(B.CreateExtractElement(v, uint64_t(k))); };
    Value *dst = a(2), *src, *total, *dW = nullptr, *dEpr = nullptr, *dSt = nullptr, *sEpr = nullptr, *sSt = nullptr, *sW = nullptr,
          *sH = nullptr, *oX = nullptr, *oY = nullptr, *edge = nullptr;
    if (two) {
      dEpr = i64(a(3)); dSt = i64(a(4)); dW = el(a(5), 0); Value *dH = el(a(5), 1);
      src = a(6); sEpr = i64(a(7)); sSt = i64(a(8)); sW = el(a(9), 0); sH = el(a(9), 1);
      oX = el(a(10), 0); oY = el(a(10), 1);
      edge = B.CreateICmpNE(B.CreateZExtOrTrunc(a(11), X.i32()), B.getInt32(0));
      total = B.CreateMul(dW, dH);
    } else { src = a(3); total = i64(a(4)); }
    // for (e = rank; e < total; e += cnt)
    Function *fn = B.GetInsertBlock()->getParent();
    BasicBlock *pre = B.GetInsertBlock(), *body = BasicBlock::Create(X.C, "acopy.body", fn), *done = BasicBlock::Create(X.C, "acopy.done", fn);
    BasicBlock *rest = pre->splitBasicBlock(ci, "acopy.after");
    pre->getTerminator()->eraseFromParent();
    B.SetInsertPoint(pre);
    B.CreateCondBr(B.CreateICmpULT(rank, total), body, done);
    B.SetInsertPoint(body);
    PHINode *e = B.CreatePHI(I64, 2); e->addIncoming(rank, pre);
    Value *dOff, *sOff, *zero = B.getFalse();
    if (two) {
      Value *x = B.CreateURem(e, dW), *y = B.CreateUDiv(e, dW);
      Value *sx = B.CreateAdd(x, oX), *sy = B.CreateAdd(y, oY);   // signed offsets: wrap, then the unsigned test
      Value *in = B.CreateAnd(B.CreateICmpULT(sx, sW), B.CreateICmpULT(sy, sH));
      auto clampTo = [&](Value *v, Value *n) {   // [0, n - 1] of a signed coordinate
        Value *c = B.CreateSelect(B.CreateICmpSLT(v, B.getInt64(0)), B.getInt64(0), v);
        Value *top = B.CreateSub(n, B.getInt64(1));
        return B.CreateSelect(B.CreateICmpSGT(c, top), top, c);
      };
      sx = B.CreateSelect(in, sx, clampTo(sx, sW)); sy = B.CreateSelect(in, sy, clampTo(sy, sH));
      zero = B.CreateAnd(B.CreateNot(in), B.CreateOr(B.CreateNot(edge), B.CreateOr(B.CreateICmpEQ(sW, B.getInt64(0)), B.CreateICmpEQ(sH, B.getInt64(0)))));
      dOff = B.CreateAdd(B.CreateMul(y, dEpr), B.CreateMul(x, dSt));
      sOff = B.CreateAdd(B.CreateMul(sy, sEpr), B.CreateMul(sx, sSt));
    } else dOff = sOff = e;
    for (uint64_t k = 0; k < words; ++k) {
      Value *di = B.CreateAdd(B.CreateMul(dOff, B.getInt64(words)), B.getInt64(k)), *si = B.CreateAdd(B.CreateMul(sOff, B.getInt64(words)), B.getInt64(k));
      Value *sp = B.CreateGEP(W, src, si);
      Value *v = two ? B.CreateSelect(zero, ConstantInt::get(W, 0), B.CreateLoad(W, B.CreateSelect(zero, B.CreateGEP(W, src, B.getInt64(0)), sp)))
                     : (Value *)B.CreateLoad(W, sp);
      B.CreateStore(v, B.CreateGEP(W, dst, di));
    }
    Value *nx = B.CreateAdd(e, cnt); e->addIncoming(nx, B.GetInsertBlock());
    B.CreateCondBr(B.CreateICmpULT(nx, total), body, done);
    B.SetInsertPoint(done);
    B.CreateBr(rest);
    B.SetInsertPoint(ci);
    // the event: any non-null handle (the copy is complete)
    Type *rt = ci->getType();
    if (rt->isPointerTy()) r = B.CreateIntToPtr(B.getInt64(1), rt);
    else if (rt->isIntegerTy()) r = ConstantInt::get(rt, 1);
    else if (!rt->isVoidTy()) fail("intrinsic", n.str() + " returning an event that is neither a pointer nor an integer");
  } else if (n == "air.wait_simdgroup_events") {
    // every copy is complete when it returns; the wait orders the lanes' writes for the simdgroup (simdgroup barrier)
    B.CreateCall(X.decl("llvm.nvvm.membar", B.getVoidTy(), {X.i32()}), {B.getInt32(17)});
  } else if (n.starts_with("air.get_null_simdgroup_event")) {
    r = Constant::getNullValue(ci->getType());
  } else if (n.starts_with("air.is_null_simdgroup_event")) {
    Value *ev = ci->getArgOperand(0);
    r = B.CreateZExtOrTrunc(ev->getType()->isPointerTy() ? B.CreateIsNull(ev) : B.CreateICmpEQ(ev, Constant::getNullValue(ev->getType())), ci->getType());
  } else if (n.starts_with("air.simdgroup_matrix_8x8_")) {
    // simdgroup_matrix<T, 8, 8> (AIR: a <64 x T> value, row-major r * 8 + c). Correct first: every thread holds the
    // whole matrix (loads read all 64 elements, the product is the full 8x8x8 in the result's type), and a store writes
    // the two elements of the thread's lane (2l, 2l + 1), so the simdgroup writes each element once. The shapes of
    // NVIDIA's cooperative matrices (VK_KHR_cooperative_matrix) were not read on 620.70.06: this is the lowering until
    // a distributed one (or a cooperative matrix shape) is measured
    // element (r, c) of a load or store whose arguments after the pointer start at `a`. Up to AIR 2.7: (elements per row,
    // origin, transpose). macOS 26 (AIR 2.8): (extent, strides, origin), the transpose already in the strides and the
    // origin, so element (r, c) is at (origin.x + c) * strides.x + (origin.y + r) * strides.y
    auto at = [&](unsigned a, Value *r, Value *c) -> Value * {
      auto x = [&](Value *v) { return B.CreateExtractElement(v, uint64_t(0)); };
      auto y = [&](Value *v) { return B.CreateExtractElement(v, uint64_t(1)); };
      if (ci->getArgOperand(a)->getType()->isVectorTy()) {
        Value *st = ci->getArgOperand(a + 1), *o = ci->getArgOperand(a + 2);
        return B.CreateAdd(B.CreateMul(B.CreateAdd(x(o), c), x(st)), B.CreateMul(B.CreateAdd(y(o), r), y(st)));
      }
      Value *st = ci->getArgOperand(a), *o = ci->getArgOperand(a + 1), *tr = ci->getArgOperand(a + 2);
      Value *rr = B.CreateSelect(tr, c, r), *cc = B.CreateSelect(tr, r, c);
      return B.CreateAdd(B.CreateMul(B.CreateAdd(y(o), rr), st), B.CreateAdd(x(o), cc));
    };
    auto *vt = n.contains("_store.") ? cast<FixedVectorType>(ci->getArgOperand(0)->getType()) : dyn_cast<FixedVectorType>(ci->getType());
    if (!vt || vt->getNumElements() != 64) fail("intrinsic", n.str() + ": not a 64-element matrix");
    Type *et = vt->getElementType();
    if (n.starts_with("air.simdgroup_matrix_8x8_init_filled.")) {
      r = B.CreateVectorSplat(64, ci->getArgOperand(0));
    } else if (n.starts_with("air.simdgroup_matrix_8x8_init_diag.")) {
      Value *d = ci->getArgOperand(0), *z = Constant::getNullValue(et), *m = UndefValue::get(vt);
      for (unsigned i = 0; i < 64; i++) m = B.CreateInsertElement(m, i / 8 == i % 8 ? d : z, uint64_t(i));
      r = m;
    } else if (n.starts_with("air.simdgroup_matrix_8x8_load.")) {
      Value *p = ci->getArgOperand(0), *m = UndefValue::get(vt);
      for (unsigned i = 0; i < 64; i++)
        m = B.CreateInsertElement(m, B.CreateLoad(et, B.CreateGEP(et, p, at(1, B.getInt64(i / 8), B.getInt64(i % 8)))), uint64_t(i));
      r = m;
    } else if (n.starts_with("air.simdgroup_matrix_8x8_store.")) {
      Value *m = ci->getArgOperand(0), *p = ci->getArgOperand(1);
      Value *lane = B.CreateZExt(X.sreg(12), B.getInt64Ty());
      for (unsigned h = 0; h < 2; h++) {
        Value *i = B.CreateAdd(B.CreateMul(lane, B.getInt64(2)), B.getInt64(h));   // this lane's element 2l + h
        Value *rr = B.CreateUDiv(i, B.getInt64(8)), *cc = B.CreateURem(i, B.getInt64(8));
        B.CreateStore(B.CreateExtractElement(m, B.CreateTrunc(i, X.i32())), B.CreateGEP(et, p, at(2, rr, cc)));
      }
    } else if (n.starts_with("air.simdgroup_matrix_8x8_multiply_accumulate.")) {
      Value *a = ci->getArgOperand(0), *b = ci->getArgOperand(1), *c = ci->getArgOperand(2);
      auto el = [&](Value *v, unsigned i) {
        Value *e = B.CreateExtractElement(v, uint64_t(i));
        return e->getType() == et ? e : (Value *)(et->getPrimitiveSizeInBits() > e->getType()->getPrimitiveSizeInBits() ? B.CreateFPExt(e, et) : B.CreateFPTrunc(e, et));
      };
      Value *m = UndefValue::get(vt);
      for (unsigned i = 0; i < 64; i++) {
        Value *acc = el(c, i);
        for (unsigned k = 0; k < 8; k++) acc = B.CreateFAdd(B.CreateFMul(el(a, (i / 8) * 8 + k), el(b, k * 8 + i % 8)), acc);
        m = B.CreateInsertElement(m, acc, uint64_t(i));
      }
      r = m;
    } else fail("intrinsic", "AIR intrinsic not supported yet: " + n.str());
  } else if (n.starts_with("air.get_sample_position.")) {
    // get_sample_position(sample, i32): NVIDIA's lowering of gl_SamplePosition (CPU oracle 15-dic): the driver's
    // sample-position byte (constant bank 0, offset = the sample) xor 0x88, its nibbles x (low) and y (high) / 16
    if (X.stage != "fragment") fail("intrinsic", n.str() + " outside a fragment function");
    Value *b = B.CreateZExt(B.CreateCall(X.decl("llvm.nvvm.load.constant.i8.i32", B.getInt8Ty(), {X.i32(), X.i32(), X.i32()}, true),
                                         {B.getInt32(0), B.getInt32(0), B.CreateZExtOrTrunc(ci->getArgOperand(0), X.i32())}), X.i32());
    b = B.CreateXor(b, B.getInt32(0x88));
    Value *x = B.CreateFMul(B.CreateUIToFP(B.CreateAnd(b, B.getInt32(15)), X.f32()), ConstantFP::get(X.f32(), 0.0625));
    Value *y = B.CreateFMul(B.CreateUIToFP(B.CreateLShr(b, B.getInt32(4)), X.f32()), ConstantFP::get(X.f32(), 0.0625));
    Value *v = B.CreateInsertElement(B.CreateInsertElement(UndefValue::get(FixedVectorType::get(X.f32(), 2)), x, B.getInt32(0)), y, B.getInt32(1));
    r = v->getType() == ci->getType() ? v : B.CreateFPTrunc(v, ci->getType());
  } else if (n.starts_with("air.interpolate_")) {
    // air.interpolate_{center,centroid,sample,offset}_{perspective,no_perspective}.<ty>(interpolant[, sample | offset]):
    // NVIDIA's lowering of interpolateAt* (CPU oracle 15-dic): read.attribute kind 0 (centre), 4 (centroid), 10 at a
    // packed 1/16-pixel offset (sample: the driver's sample-position byte; offset: the offset times 16, truncated)
    auto *g = dyn_cast<GlobalVariable>(ci->getArgOperand(0)->stripPointerCasts());
    auto it = g ? X.interpG.find(g) : X.interpG.end();
    if (it == X.interpG.end()) fail("intrinsic", n.str() + " of something that is not an interpolant input");
    const auto &in = it->second;
    Type *rt = in.k > 1 ? (Type *)FixedVectorType::get(X.f32(), in.k) : X.f32();
    Value *v;
    if (n.starts_with("air.interpolate_center_")) v = X.readAttr(rt, 0, in.slot);
    else if (n.starts_with("air.interpolate_centroid_")) v = X.readAttr(rt, 4, in.slot);
    else if (n.starts_with("air.interpolate_sample_")) v = X.readAttrAt(rt, 10, in.slot, X.sampleIpaOffset(B.CreateZExtOrTrunc(ci->getArgOperand(1), X.i32())));
    else if (n.starts_with("air.interpolate_offset_")) {
      Value *o = ci->getArgOperand(1);
      auto comp = [&](unsigned c) {
        Value *x = B.CreateExtractElement(o, B.getInt32(c));
        if (!x->getType()->isFloatTy()) x = B.CreateFPExt(x, X.f32());
        return B.CreateFPToSI(B.CreateFMul(x, ConstantFP::get(X.f32(), 16.0)), X.i32());
      };
      v = X.readAttrAt(rt, 10, in.slot, X.ipaOffset(comp(0), comp(1)));
    } else fail("intrinsic", "AIR intrinsic not supported yet: " + n.str());
    r = v->getType() == ci->getType() ? v : B.CreateFPTrunc(v, ci->getType());
  } else if (n.starts_with("air.sample_") || n.starts_with("air.read_") || n.starts_with("air.write_") || n.starts_with("air.gather_") ||
             n.starts_with("air.get_width_") || n.starts_with("air.get_height_") || n.starts_with("air.get_depth_") ||
             n.starts_with("air.get_array_size_") || n.starts_with("air.get_num_mip_levels_") || n.starts_with("air.get_num_samples_") ||
             n.starts_with("air.get_null_texture_") || n.starts_with("air.is_null_texture_") ||
             n.starts_with("air.calculate_clamped_lod_") || n.starts_with("air.calculate_unclamped_lod_") ||
             n.starts_with("air.fence_texture_") || (n.starts_with("air.atomic_") && n.contains("_texture_")))
    r = texture(ci, n);
  else if (n == "air.get_read_sampler") r = Constant::getNullValue(ci->getType());
  else if (n.starts_with("air.map_screen_to_physical_coordinates") || n.starts_with("air.map_physical_to_screen_coordinates")) {
    // rasterization rate maps: the device has none (newRasterizationRateMapWithDescriptor: returns nil), so a decoder
    // only ever sees the identity mapping: the coordinate operand (the one of the result's type), unchanged
    for (Value *op : ci->args()) if (op->getType() == ci->getType()) { r = op; break; }
    if (!r) fail("intrinsic", n.str() + " without a coordinate operand of its result's type");
  }
  else if (n.ends_with("_render_command") || n.contains("_render_command.") || n.ends_with("_compute_command") ||
           n.contains("_compute_command.") || n == "air.get_size_command_buffer") r = icbEncode(ci, n);
  else if (n.ends_with("_mesh") || n.contains("_mesh.")) mesh(ci, n);
  else if (n.starts_with("air.pack.") || n.starts_with("air.unpack.")) r = pack(ci, n);
  else if (n.starts_with("air.load.device_coherent.") || n.starts_with("air.load.system_coherent.")) {
    // a coherent load: relaxed atomic at device scope, so it is not served from a stale L1 line
    Type *rt = ci->getType();
    auto *li = B.CreateLoad(rt, ci->getArgOperand(0)); li->setAtomic(AtomicOrdering::Monotonic);
    li->setAlignment(Align(rt->getPrimitiveSizeInBits() / 8)); r = li;
  } else if (n.starts_with("air.store.device_coherent.") || n.starts_with("air.store.system_coherent.")) {
    Value *v = ci->getArgOperand(0);
    auto *si = B.CreateStore(v, ci->getArgOperand(1)); si->setAtomic(AtomicOrdering::Monotonic);
    si->setAlignment(Align(v->getType()->getPrimitiveSizeInBits() / 8));
  } else if (n.starts_with("air.is_uniform.")) {
    // the same value in every active lane: compare with the first active lane's value
    X.usesSubgroup = true;
    Value *v = ci->getArgOperand(0);
    if (v->getType()->isIntegerTy(1)) v = B.CreateZExt(v, X.i32());
    Value *first = B.CreateBinaryIntrinsic(Intrinsic::cttz, ballot(B.getTrue()), B.getTrue());
    Value *v0 = shfl("idx", v, first, 31);
    Value *eq = v->getType()->isVectorTy() ? B.CreateAndReduce(B.CreateICmpEQ(v, v0)) : B.CreateICmpEQ(v, v0);
    r = vote(0, eq);
  }
  else if (n.starts_with("air.any") || n.starts_with("air.all")) {
    Value *v = ci->getArgOperand(0);
    r = v->getType()->isVectorTy() ? (n.starts_with("air.any") ? B.CreateOrReduce(v) : B.CreateAndReduce(v)) : v;
    if (r->getType() != ci->getType()) r = B.CreateZExtOrTrunc(r, ci->getType());
  } else {
    StringRef rest = n.drop_front(4);
    StringRef base = rest.split('.').first;
    bool fast = base.consume_front("fast_");
    bool sgn = rest.contains(".s.");
    bool fpTy = ci->getType()->getScalarType()->isFloatingPointTy() ||
                (ci->arg_size() && ci->getArgOperand(0)->getType()->getScalarType()->isFloatingPointTy());
    if (fpTy) r = math(ci, base, fast); else r = integer(ci, base, sgn);
    if (!r && !fpTy) r = math(ci, base, fast);
    if (!r) handled = false;
    else if (fast) if (auto *I = dyn_cast<Instruction>(r)) if (isa<FPMathOperator>(I)) I->setFast(true);
  }
  if (!handled) fail("intrinsic", "AIR intrinsic not supported yet: " + n);
  if (r) {
    if (r->getType() != ci->getType()) fail("legalization", "result type of " + n);
    ci->replaceAllUsesWith(r);
  }
  ci->eraseFromParent();
}

}  // namespace a2n
