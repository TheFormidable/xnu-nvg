#include "lower.h"

namespace a2n {
// texture: the AIR function's name for a handle loaded from memory (air.sample_texture_2d.v4f32 ...): it gives the
// image type an argument-buffer member has (the load itself is an opaque ptr); sampler: no name
// a handle loaded from the same constant-memory address in each predecessor and merged by a phi (an if/else that
// samples in one arm and after the join: No Man's Sky's materials, fixtures/metal-src/argbuf_phi.metal): the
// address is an argument, a global or an entry-block value with constant indices, so one load of it at the join gives the same handle
// and the heap path resolves it like any other load. nullptr: not that shape.
bool Lower::sameAddress(Value *a, Value *b) {
  a = a->stripPointerCasts(); b = b->stripPointerCasts();
  // the same base: one that dominates every block (an argument, a global, or what the entry block computes, as the
  // buffer addresses read from the table at the top of the function)
  if (a == b) {
    if (isa<Argument>(a) || isa<Constant>(a)) return true;
    auto *i = dyn_cast<Instruction>(a);
    return i && i->getParent() == &i->getFunction()->getEntryBlock();
  }
  auto *ga = dyn_cast<GEPOperator>(a), *gb = dyn_cast<GEPOperator>(b);
  if (!ga || !gb || ga->getSourceElementType() != gb->getSourceElementType() || ga->getNumIndices() != gb->getNumIndices() ||
      !sameAddress(ga->getPointerOperand(), gb->getPointerOperand()))
    return false;
  for (unsigned i = 1; i < ga->getNumOperands(); ++i) {
    auto *ca = dyn_cast<ConstantInt>(ga->getOperand(i)), *cb = dyn_cast<ConstantInt>(gb->getOperand(i));
    if (!ca || !cb || ca->getValue() != cb->getValue()) return false;
  }
  return true;
}
Value *Lower::cloneAddress(Value *a, IRBuilder<> &b) {
  a = a->stripPointerCasts();
  auto *g = dyn_cast<GEPOperator>(a);
  if (!g) return a;
  Value *base = cloneAddress(g->getPointerOperand(), b);
  SmallVector<Value *, 4> idx(g->idx_begin(), g->idx_end());
  return b.CreateGEP(g->getSourceElementType(), base, idx, "", g->isInBounds());
}
LoadInst *Lower::mergedLoad(PHINode *phi) {
  if (phi->getNumIncomingValues() == 0) return nullptr;
  auto *first = dyn_cast<LoadInst>(phi->getIncomingValue(0)->stripPointerCasts());
  if (!first || first->getPointerAddressSpace() != 2 || first->isVolatile() || first->getType() != phi->getType()) return nullptr;
  for (unsigned i = 1; i < phi->getNumIncomingValues(); ++i) {
    auto *l = dyn_cast<LoadInst>(phi->getIncomingValue(i)->stripPointerCasts());
    if (!l || l->isVolatile() || l->getType() != first->getType() || !sameAddress(l->getPointerOperand(), first->getPointerOperand()))
      return nullptr;
  }
  IRBuilder<> b(&*phi->getParent()->getFirstInsertionPt());
  LoadInst *ld = b.CreateAlignedLoad(first->getType(), cloneAddress(first->getPointerOperand(), b), first->getAlign());
  phi->replaceAllUsesWith(ld);
  phi->eraseFromParent();
  return ld;
}
TexInfo &Lower::texOf(Value *v, const char *what, StringRef fn, bool sampler) {
  v = v->stripPointerCasts();
  if (auto *phi = dyn_cast<PHINode>(v))
    if (LoadInst *ld = mergedLoad(phi)) v = ld;
  if (auto *ci = dyn_cast<CallInst>(v))
    if (ci->getCalledFunction() && ci->getCalledFunction()->getName().starts_with("air2nvvm.res."))
      return X.resById.at((int)cast<ConstantInt>(ci->getArgOperand(0))->getZExtValue());
  // a sampler chosen by a condition between samplers this function resolves (constexpr ones, a table entry, its
  // arguments): each arm's handle, selected (S10: the reference driver accepts it)
  if (auto *si = dyn_cast<SelectInst>(v); si && sampler) {
    auto it = selInfo.find(si);
    if (it != selInfo.end()) return it->second;
    TexInfo t; t.dim = "sampler"; t.sel = si;
    t.selT = &texOf(si->getTrueValue(), what, fn, true); t.selF = &texOf(si->getFalseValue(), what, fn, true);
    return selInfo[si] = t;
  }
  // a texture picked by a condition or by an index into an array<texture, n> argument (C-112): each arm's handle,
  // selected; the arms must be the same kind of texture
  if (auto *si = dyn_cast<SelectInst>(v); si && !sampler) {
    auto it = selInfo.find(si);
    if (it != selInfo.end()) return it->second;
    TexInfo &a = texOf(si->getTrueValue(), what, fn), &b = texOf(si->getFalseValue(), what, fn);
    // one arm may be Metal's null texture (useTex ? tex : texture2d<float>()): the type is the other arm's (handle())
    const bool oneNull = a.null != b.null && X.heapRaw && !(a.null ? b : a).storage;
    if (!oneNull && (a.dim != b.dim || a.comp != b.comp || a.depth != b.depth || a.storage != b.storage || a.null || b.null))
      fail("resource", "a texture selected between textures of different types");
    TexInfo t = a.null && oneNull ? b : a; t.sel = si; t.selT = &a; t.selF = &b; t.dyn = nullptr; t.handleGlobal = nullptr; t.heap = false; t.null = false;
    return selInfo[si] = t;
  }
  // the heap path: MetalTest's ABI (--tex-heap) and NVGMetal's (--heap-index raw, nvg_args.h: set 2, binding 0 the
  // sampled images, binding 1 the samplers, index 0 no resource), whose direct textures keep their own bindings
  // (14th K1: probe_argbuf_tex). Only sample passes the AIR name, so a texture an argument buffer holds is sampled
  // here; a write or storage read of one goes to the heap's storage images (binding 2), never binding 0.
  // A write, a storage read or a size query passes no name: the handle's other uses give its type, and any write or
  // read with a storage access (2 or 3) makes it a storage texture, read from the heap's storage images (binding 2,
  // the same index: nvg_args_heap_texture puts both views of a texture there).
  // a load already resolved (its sample lowered first: a size query after it has no sample left to name its type)
  if (auto *ld = dyn_cast<LoadInst>(v); ld && (X.texHeap || X.heapRaw || X.reflectOnly))
    if (auto it = dyn.find(ld); it != dyn.end()) return it->second;
  bool storage = false;
  if (auto *ld = dyn_cast<LoadInst>(v); ld && !sampler && (X.heapRaw || X.reflectOnly)) {
    SmallVector<Value *, 8> work{ld};
    for (size_t i = 0; i < work.size(); ++i)
      for (User *u : work[i]->users()) {
        if (isa<CastInst>(u)) { work.push_back(u); continue; }
        auto *c = dyn_cast<CallInst>(u);
        if (!c || !c->getCalledFunction() || c->getArgOperand(0)->stripPointerCasts() != ld) continue;
        StringRef nm = c->getCalledFunction()->getName();
        bool wr = nm.starts_with("air.write_texture_"), rd = nm.starts_with("air.read_texture_");
        bool at = nm.starts_with("air.atomic_") && nm.contains("_texture_");   // read_write textures only: the storage heap
        auto *acc = (wr || rd) ? dyn_cast<ConstantInt>(c->getArgOperand(c->arg_size() - 1)) : nullptr;
        if (wr || at || (rd && acc && acc->getZExtValue() >= 2)) storage = true;
        if (fn.empty() && (wr || rd || at || nm.starts_with("air.sample_") || nm.starts_with("air.gather_"))) fn = nm;
        // a handle only sized (get_width/height/... of a texture_2d...): the query's name carries the texture type
        if (fn.empty() && nm.starts_with("air.get_") && (nm.contains("_texture") || nm.contains("_depth"))) fn = nm;
      }
  }
  if (auto *ld = dyn_cast<LoadInst>(v); ld && (sampler || !fn.empty()) && (X.texHeap || X.heapRaw || X.reflectOnly)) {
    auto it = dyn.find(ld);
    if (it != dyn.end()) return it->second;
    TexInfo t; t.dyn = ld; t.heap = !sampler; t.storage = storage;
    if (sampler) t.dim = "sampler";
    else {
      // air.<op>_<texture_2d|depth_2d|texture_cube_array...>.<v4f32|v4i32|v4u32|f32>
      // the op itself may hold underscores (sample_compare, gather_compare, get_num_mip_levels): the type starts at
      // the first _texture or _depth (No Man's Sky's PCF shadows, a heap depth2d read by sample_compare, K1 18-dic)
      StringRef n = fn.drop_front(4);
      size_t tp = std::min(n.find("_texture"), n.find("_depth"));
      n = tp == StringRef::npos ? n.substr(n.find('_') + 1) : n.substr(tp + 1);
      StringRef ty = n.take_until([](char c) { return c == '.'; }), sfx = ty.size() < n.size() ? n.substr(ty.size() + 1) : StringRef();
      std::string base = ty.str();
      base.erase(std::remove(base.begin(), base.begin() + std::min<size_t>(base.size(), ty.starts_with("depth") ? 6 : 8), '_'),
                 base.begin() + std::min<size_t>(base.size(), ty.starts_with("depth") ? 6 : 8));
      // the component type: .v4f32, .v4u32 / .v4i32 (sample), or read's .u.v4i32 / .s.v4i32 (unsigned / signed)
      bool u = sfx.starts_with("u.") || (!sfx.starts_with("s.") && sfx.contains("u32"));
      TexInfo p = parseTexType(base + (u ? "<uint>" : sfx.contains("i32") ? "<int>" : "<float>"));
      t.dim = p.dim; t.comp = p.comp; t.depth = p.depth;
    }
    dynLoads.push_back(ld);
    return dyn[ld] = t;
  }
  fail("resource", Twine(what) + " not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argument "
                   "buffers and dynamic selection of textures need the heap path)");
}
Value *Lower::handle(TexInfo &t) {
  // Metal's null texture (texture2d<T>()): what a null descriptor's handle is on NVIDIA has not been measured
  if (t.null) fail("resource", "a null texture (air.get_null_texture_*) used for more than is_null_texture: the null-descriptor handle is not measured yet");
  if (t.sel) {
    // one branch nil (useTex ? tex : texture2d<float>()): NVGMetal's heap entry 0 stands for it, as for a nil binding
    // (the reference binds a default texture there); sampled textures of the heap only
    auto side = [&](TexInfo &a, TexInfo &other) {
      if (a.null && X.heapRaw && !other.null && !other.storage && !other.sel && !other.dyn) return X.heapAt(X.heapGlobal(other), B.getInt32(0));
      return handle(a);
    };
    return B.CreateSelect(t.sel->getCondition(), side(*t.selT, *t.selF), side(*t.selF, *t.selT));
  }
  if (t.dyn) return X.dynHandle(t);
  if (t.heap) return X.heapHandle(t);
  auto *g = cast<GlobalVariable>(t.handleGlobal);
  return X.ldc(X.i32(), g);
}
Value *Lower::texHandle(TexInfo &t, TexInfo *s) {
  Value *h = handle(t);
  if (s) h = B.CreateOr(h, handle(*s));  // a separate texture and sampler: their handles OR'ed (measured)
  return B.CreateZExt(h, B.getInt64Ty());
}
// element type the NVVM intrinsic returns for this texture: v4f32 / v4i32
Type *Lower::texelTy(TexInfo &t) { return FixedVectorType::get(t.comp == "f" ? X.f32() : X.i32(), 4); }
// AIR returns { <4 x T>, i8 } (sparse residency status) or <4 x T> / T: adapt the 32-bit result
Value *Lower::texResult(CallInst *ci, Value *v4) {
  Type *rt = ci->getType();
  auto adapt = [&](Type *want) -> Value * {
    Value *v = v4;
    if (want->isFloatingPointTy() || want->isIntegerTy()) v = B.CreateExtractElement(v4, uint64_t(0));
    Type *we = want->getScalarType(), *ve = v->getType()->getScalarType();
    if (we == ve) return v;
    if (we->isHalfTy()) return B.CreateFPTrunc(v, want);
    if (we->isIntegerTy() && ve->isIntegerTy()) return B.CreateTrunc(v, want);
    fail("legalization", "texel type");
  };
  if (auto *st = dyn_cast<StructType>(rt)) {
    Value *r = UndefValue::get(st);
    r = B.CreateInsertValue(r, adapt(st->getElementType(0)), 0);
    return B.CreateInsertValue(r, ConstantInt::get(st->getElementType(1), 1), 1);  // resident
  }
  return adapt(rt);
}
Value *Lower::toF32(Value *v) {
  if (v->getType()->getScalarType()->isFloatTy()) return v;
  auto *vt = dyn_cast<FixedVectorType>(v->getType());
  if (!vt || !vt->getScalarType()->isHalfTy()) fail("legalization", "texel of a texture write: not a float or half vector");
  return B.CreateFPExt(v, FixedVectorType::get(X.f32(), vt->getNumElements()));
}
Value *Lower::toI32(Value *v) {
  if (v->getType()->getScalarType()->isIntegerTy(32)) return v;
  Type *t = v->getType()->isVectorTy() ? (Type *)FixedVectorType::get(X.i32(), cast<FixedVectorType>(v->getType())->getNumElements()) : X.i32();
  return B.CreateZExtOrTrunc(v, t);
}
Value *Lower::comp(Value *v, unsigned i) { return v->getType()->isVectorTy() ? B.CreateExtractElement(v, i) : (i ? nullptr : v); }
Value *Lower::fcomp(Value *v, unsigned i) {
  Value *c = comp(v, i);
  if (!c) return UndefValue::get(X.f32());
  return c->getType()->isFloatTy() ? c : B.CreateFPExt(c, X.f32());
}
Value *Lower::icomp(Value *v, unsigned i) { Value *c = comp(v, i); return c ? B.CreateZExtOrTrunc(c, X.i32()) : UndefValue::get(X.i32()); }
Value *Lower::texture(CallInst *ci, StringRef name) {
  auto arg = [&](unsigned i) { return ci->getArgOperand(i); };
  unsigned n = ci->arg_size();
  Type *I32 = X.i32(), *F32 = X.f32(), *I64 = B.getInt64Ty();
  if (name.starts_with("air.get_null_texture_")) {
    TexInfo t; t.null = true; t.dim = name.drop_front(strlen("air.get_null_texture_")).str();
    int id = -1; while (X.resById.count(id)) --id;   // below the argument ids, which count up from 0
    X.resById[id] = t;
    return X.placeholderFor(id, ci->getType());
  }
  if (name.starts_with("air.is_null_texture_")) {
    TexInfo &t = texOf(arg(0), "is_null_texture");
    if (t.null) return B.getTrue();
    // NVGMetal's runtime writes the heap's index-0 descriptor (NVG_HEAP_NULL_INDEX, "no resource": a valid 1x1
    // placeholder view) into every sampled-texture binding with nothing bound (nvg_device.c args_null_writes), so a
    // nil [[texture(n)]] carries the same view, and its handle, as heap entry 0
    if (!X.heapRaw) fail("resource", "is_null_texture of a bound texture: only NVGMetal's heap (--heap-index raw) has index 0 as the null descriptor");
    if (t.storage || t.heap || t.dyn) fail("resource", "is_null_texture of a storage texture or of an argument buffer's texture: no null descriptor to compare with yet");
    return B.CreateICmpEQ(handle(t), X.heapAt(X.heapGlobal(t), B.getInt32(0)));
  }
  // An access through a texture known here to be Metal's null texture (texture2d<T>(), what QuartzCore's
  // [[function_constant(fc_has_*)]] textures fold to when the constant is false): no descriptor exists for it, so none
  // is read. Every result is zero and a write is dropped, as Vulkan's nullDescriptor (robustness2) defines for a null
  // descriptor; the code that does it is the one the constant turned off, which CoreAnimation does not reach.
  if (auto *c0 = dyn_cast<CallInst>(arg(0)->stripPointerCasts());
      c0 && c0->getCalledFunction() && c0->getCalledFunction()->getName().starts_with("air2nvvm.res.") &&
      X.resById.at((int)cast<ConstantInt>(c0->getArgOperand(0))->getSExtValue()).null) {
    if (ci->getType()->isVoidTy()) return nullptr;
    return Constant::getNullValue(ci->getType());
  }
  if (name.starts_with("air.get_width_") || name.starts_with("air.get_height_") || name.starts_with("air.get_depth_") ||
      name.starts_with("air.get_array_size_") || name.starts_with("air.get_num_mip_levels_") || name.starts_with("air.get_num_samples_")) {
    TexInfo &t = texOf(arg(0), "texture query");
    Value *h = B.CreateZExt(handle(t), I64);
    if (name.starts_with("air.get_num_mip_levels_"))
      return B.CreateCall(X.decl("llvm.nvvm.tex.query", I32, {I32, I64, I32}), {B.getInt32(48 | dimCode(t.dim)), h, B.getInt32(0)});
    if (name.starts_with("air.get_num_samples_"))
      return B.CreateCall(X.decl("llvm.nvvm.tex.query", I32, {I32, I64, I32}), {B.getInt32(64 | dimCode(t.dim)), h, B.getInt32(0)});
    unsigned c = name.starts_with("air.get_width_") ? 0 : name.starts_with("air.get_height_") ? 1 :
                 name.starts_with("air.get_depth_") ? 2 : spatial(t.dim) == 1 ? 1 : 2;  // array size after the spatial size
    // 14th K1 (out22, the right slot after PR #101): the image.size form below gave 1 for every write / read_write
    // texture (header words 0 at c[0x0][0x2d0] + handle * 32), so a storage texture's size takes TXQ on its own slot
    // again, as sampled textures do (right in every run); the old 0 was the slot of binding 482 (PR #101).
    if (false && t.storage && t.dim != "buffer") {
      // a write / read_write texture's size is the image's, as NVIDIA lowers GLSL imageSize: nv.glv.image.size on the
      // storage handle with 0x90000000 | array 0x40000 | multisample 0x100 | dimension (the driver's lowering of
      // unformatted images, CPU 05-dic). TXQ on a storage descriptor gave 0: nvgm-s3c/d (13th K1), every thread of
      // tex_store / tex_rw / sample left at the get_width guard and nothing was written. Levels other than 0 cannot be
      // written (write_texture refuses them), so the lod is not asked.
      unsigned k = (t.dim == "cube" || t.dim == "cubearray" ? 2 : spatial(t.dim)) + (isArray(t.dim) ? 1 : 0);
      Type *rt = k == 1 ? (Type *)I32 : FixedVectorType::get(I32, k);
      uint32_t code = 0x90000000u | (isArray(t.dim) ? 0x40000u : 0) | (StringRef(t.dim).starts_with("2dms") ? 0x100u : 0) | dimCode(t.dim);
      Value *q = B.CreateCall(X.decl(std::string("nv.glv.image.size_") + (k == 1 ? "i" : k == 2 ? "v2i" : "v3i"), rt, {I64, I32, I32, I32}),
                              {h, B.getInt32((int32_t)code), B.getInt32(0), B.getInt32(0)});
      if (c >= k) fail("resource", "texture query of a component the storage texture does not have");
      return B.CreateZExtOrTrunc(k == 1 ? q : B.CreateExtractElement(q, c), ci->getType());
    }
    Value *lod = n > 1 ? toI32(arg(1)) : B.getInt32(0);
    Value *q = B.CreateCall(X.decl("llvm.nvvm.tex.query.composite", FixedVectorType::get(I32, 4), {I32, I64, I32}), {B.getInt32(0), h, lod});
    return B.CreateZExtOrTrunc(B.CreateExtractElement(q, c), ci->getType());
  }
  // texture atomics (Metal 3.1, 32-bit int/uint textures) and texture fences. NVIDIA's lowering of imageAtomic* (CPU
  // oracle 15-dic): llvm.nvvm.surface.atomic.rmw.i32(i64 mode, i64 h, i32 c0..c3, i32 v) / .cas.i32(..., i32 cmp,
  // i32 v) with mode 0x1008000100 | op << 12 | dim, op exch 0, add 1, and 3, or 5, xor 6, max.s 7, min.s 8, max.u 9,
  // min.u 10, cas 14; the coordinates packed (an array's layer after the spatial ones); memoryBarrierImage: membar 0
  if (name.starts_with("air.fence_texture_")) {
    B.CreateCall(X.decl("llvm.nvvm.membar", B.getVoidTy(), {I32}), {B.getInt32(0)});
    return nullptr;
  }
  if (name.starts_with("air.atomic_") && name.contains("_texture_")) {
    TexInfo &t = texOf(arg(0), "texture atomic");
    if (!t.storage) fail("resource", "atomic on a texture not declared access::read_write");
    if (t.comp == "f") fail("resource", "atomics on a float texture");
    bool sgn = name.contains(".s.v4i32");
    StringRef op = name.drop_front(11);   // after "air.atomic_"
    bool store = op.starts_with("store_"), load = op.starts_with("load_"), cas = op.starts_with("compare_exchange_");
    unsigned at = 1;
    Value *val = nullptr;
    if (store) val = arg(at++);   // atomic_store(texture, value, coord, ...)
    Value *coord = arg(at++), *layer = isArray(t.dim) ? arg(at++) : nullptr;
    // macOS 26 (AIR 2.8): 2D and 3D atomics carry a texel offset after the coordinate (and layer). MSL has none to give
    if (auto *cv = dyn_cast<FixedVectorType>(coord->getType()))
      if (auto *ov = dyn_cast<FixedVectorType>(arg(at)->getType()); ov && ov->getNumElements() == cv->getNumElements()) {
        auto *z = dyn_cast<Constant>(arg(at++));
        if (!z || !z->isNullValue()) fail("intrinsic", "texture atomic with a texel offset: " + name.str());
      }
    Value *expected = cas ? arg(at++) : nullptr;
    if (!store && !load) val = arg(at++);
    unsigned code;
    if (store || op.starts_with("exchange_")) code = 0;
    else if (load) code = 5;   // or 0: the value, atomically
    else if (cas) code = 14;
    else if (op.starts_with("fetch_add_")) code = 1;
    else if (op.starts_with("fetch_and_")) code = 3;
    else if (op.starts_with("fetch_or_")) code = 5;
    else if (op.starts_with("fetch_xor_")) code = 6;
    else if (op.starts_with("fetch_max_")) code = sgn ? 7 : 9;
    else if (op.starts_with("fetch_min_")) code = sgn ? 8 : 10;
    else fail("intrinsic", "texture atomic " + name);
    Value *c[4] = {UndefValue::get(I32), UndefValue::get(I32), UndefValue::get(I32), UndefValue::get(I32)};
    unsigned k = 0;
    for (unsigned i = 0; i < spatial(t.dim); ++i) c[k++] = icomp(coord, i);
    if (layer) c[k++] = B.CreateZExtOrTrunc(layer, I32);
    Value *h = B.CreateZExt(handle(t), I64), *mode = B.getInt64(0x1008000100ull | (uint64_t)code << 12 | dimCode(t.dim));
    auto lane0 = [&](Value *v) { return v->getType()->isVectorTy() ? B.CreateExtractElement(v, B.getInt32(0)) : v; };
    Value *r;
    if (cas) {
      Value *cmp = B.CreateLoad(FixedVectorType::get(I32, 4), expected);
      Value *old = B.CreateCall(X.decl("llvm.nvvm.surface.atomic.cas.i32", I32, {I64, I64, I32, I32, I32, I32, I32, I32}),
                                {mode, h, c[0], c[1], c[2], c[3], lane0(cmp), lane0(val)});
      B.CreateStore(B.CreateVectorSplat(4, old), expected);
      return B.CreateICmpEQ(old, lane0(cmp));
    }
    r = B.CreateCall(X.decl("llvm.nvvm.surface.atomic.rmw.i32", I32, {I64, I64, I32, I32, I32, I32, I32}),
                     {mode, h, c[0], c[1], c[2], c[3], load ? (Value *)B.getInt32(0) : lane0(val)});
    if (store) return nullptr;
    return ci->getType()->isVectorTy() ? B.CreateVectorSplat(cast<FixedVectorType>(ci->getType())->getNumElements(), r) : r;
  }
  // a sample of a multisampled storage image is a texel of the 2D surface that holds all of them: NVIDIA's samples of a
  // pixel lie in a 1x1, 2x1, 2x2 or 4x2 block, sample i at (i & 1, i >> 1) up to four. NVIDIA's own lowering of
  // imageLoad(image2DMS) (nv.glv.multisample.image.coord_v2i, CPU oracle 22-dic) reads the block's shape from the
  // driver's per-binding table, which a heap handle has no entry in (MMU fault on K1 22-dic): the pipeline's count is
  // used instead (--samples, the tile kernel's)
  auto msCoord = [&](Value *sample, Value *&x0, Value *&x1) {
    if (X.samples < 2) fail("unsupported", "storage access to a multisampled texture without a known sample count");
    Value *s = B.CreateZExtOrTrunc(sample, I32);
    Value *dx = B.CreateOr(B.CreateAnd(s, 1), B.CreateAnd(B.CreateLShr(s, 1), 2)), *dy = B.CreateAnd(B.CreateLShr(s, 1), 1);
    if (X.samples == 2)     // 2x1 with sample 0 on the right: read sample by sample with texture2d_ms on K1 25-dic
      dx = B.CreateXor(B.CreateAnd(s, 1), B.getInt32(1));
    if (X.samples >= 8) {   // 4x2, not in that order: read sample by sample with texture2d_ms on K1 22-dic
      dx = B.CreateAnd(B.CreateLShr(B.getInt32(0xE076), B.CreateShl(s, 1)), 3);
      dy = B.CreateAnd(B.CreateLShr(B.getInt32(0x56), s), 1);
    }
    x0 = B.CreateAdd(B.CreateShl(x0, X.samples >= 8 ? 2 : 1), dx);
    x1 = B.CreateAdd(B.CreateShl(x1, X.samples >= 4 ? 1 : 0), dy);
  };
  if (name.starts_with("air.write_texture_")) {
    TexInfo &t = texOf(arg(0), "texture write");
    if (!t.storage) fail("resource", "write to a texture not declared access::write/read_write");
    // (texture, coord, [layer,] texel, [lod,] access); a cube's: (texture, uint2 coord, face, texel, lod, access)
    // (Brave's ANGLE generateCubeMipmaps, ronda 57)
    // a texturecube_array's: (texture, uint2 coord, face, slice, texel, lod, access); its faces are layers
    // slice * 6 + face of a 2D array to the surface instructions, as a cube's
    const bool cubeArr = t.dim == "cubearray", cube = t.dim == "cube" || cubeArr;
    unsigned at = 1; Value *coord = arg(at++), *layer = isArray(t.dim) || cube ? arg(at++) : nullptr;
    Value *slice = cubeArr ? arg(at++) : nullptr;
    Value *sample = t.dim == "2dms" ? arg(at++) : nullptr;   // (texture, coord, sample, texel, lod, access)
    Value *texel = arg(at++);
    Value *lod = at + 1 < n ? arg(at) : nullptr;
    bool levelled = lod && !(isa<ConstantInt>(lod) && cast<ConstantInt>(lod)->isZero()) && !StringRef(t.dim).starts_with("2dms");
    Value *x0 = icomp(coord, 0), *x1 = spatial(t.dim) > 1 ? icomp(coord, 1) : UndefValue::get(I32);
    Value *x2 = spatial(t.dim) > 2 && !cube ? icomp(coord, 2) : UndefValue::get(I32);
    Value *l = layer ? B.CreateZExtOrTrunc(layer, I32) : UndefValue::get(I32);
    if (slice) l = B.CreateAdd(B.CreateMul(B.CreateZExtOrTrunc(slice, I32), B.getInt32(6)), l);
    if (sample) msCoord(sample, x0, x1);
    bool f = t.comp == "f";
    Value *v = f ? toF32(texel) : toI32(texel);
    Type *vt = v->getType();
    // a fragment with raster order groups: coherent storage-image access (mode 0x140, SUST/SULD .STRONG.SYS), as
    // NVIDIA's lowering of a GLSL `coherent` image inside the interlock (CPU oracle 19-dic, img_fsic: without it the
    // store stays in a non-coherent L1 and the next fragment of the pixel, on another SM, reads the old value; K1 fsic)
    B.CreateCall(X.decl(std::string("llvm.nvvm.surface.store.") + (f ? "v4f32" : "v4i32"), B.getVoidTy(), {I64, I64, I32, I32, I32, I32, vt}),
                 // a cube storage image is a 2D array of its faces to the surface instructions (NVIDIA's lowering of
                 // imageStore(imageCube, ivec3(xy, face)), CPU oracle 16-dic: mode 0xd44, x, y, undef, face)
                 {B.getInt64((X.rog ? 0x140 : 0xd40) | dimCode(cube ? "2darray" : t.dim)), B.CreateZExt(levelled ? X.storageLevelHandle(t, lod) : handle(t), I64), x0, x1, x2, l, v});
    return nullptr;
  }
  // depth2d[_array|_ms|_ms_array]::read is a texel read like a texture's (one component, {float, i8})
  if (name.starts_with("air.read_texture_") || name.starts_with("air.read_depth_")) {
    // a handle an argument buffer holds is read through the heap of sampled images when the call's access (its last
    // operand: 0 sample, 1 read, 2 write, 3 read_write) says the texture is not a storage one (probe_bindless)
    auto *acc = dyn_cast<ConstantInt>(arg(n - 1));
    bool sampledAccess = acc && acc->getZExtValue() <= 1;
    TexInfo &t = texOf(arg(0), "texture read", sampledAccess ? name : StringRef());
    // (texture, [read sampler,] coord, [layer,] [offset,] lod, access)
    unsigned at = arg(1)->getType()->isPointerTy() ? 2 : 1;
    // macOS 26's compiler puts one more i32 before a depth read's coordinate: (texture, sampler, i32, <2 x i32>, ...)
    if (name.starts_with("air.read_depth_") && !arg(at)->getType()->isVectorTy()) ++at;
    // a cube's: uint2 coord, face; a cube array's: uint2 coord, face, slice. Both read a 2D array of their faces
    // (layer slice * 6 + face), storage or sampled alike
    const bool cubeArr = t.dim == "cubearray", cube = t.dim == "cube" || cubeArr;
    Value *coord = arg(at++), *layer = isArray(t.dim) || cube ? arg(at++) : nullptr;
    Value *slice = cubeArr ? arg(at++) : nullptr;
    Value *lod = nullptr;
    if (t.dim != "buffer") lod = (at + 2 < n) ? arg(at + 1) : (at + 1 < n ? arg(at) : nullptr);
    Value *x0 = icomp(coord, 0), *x1 = spatial(t.dim) > 1 ? icomp(coord, 1) : UndefValue::get(I32);
    Value *x2 = spatial(t.dim) > 2 && !cube ? icomp(coord, 2) : UndefValue::get(I32);
    Value *l = layer ? B.CreateZExtOrTrunc(layer, I32) : UndefValue::get(I32);
    if (slice) l = B.CreateAdd(B.CreateMul(B.CreateZExtOrTrunc(slice, I32), B.getInt32(6)), l);
    Value *lv = lod ? B.CreateZExtOrTrunc(lod, I32) : B.getInt32(0);
    Type *rt = texelTy(t);
    std::string sfx = t.comp == "f" ? "v4f32" : "v4i32";
    Value *r;
    if (!t.storage && cube) {
      // a sampled cube has no texel fetch on NVIDIA (tex.load on its faces as a 2D array reads 0, K1 21-dic
      // cubeval): the read samples the texel's centre, its direction on that face, at that level with a nearest
      // sampler, as the reference does
      GlobalVariable *sg = X.cubeReadSampler();
      if (!sg) fail("resource", "read of a sampled cube texture: no constexpr sampler slot left for its nearest sampler");
      Value *sz = B.CreateCall(X.decl("llvm.nvvm.tex.query.composite", FixedVectorType::get(I32, 4), {I32, I64, I32}),
                               {B.getInt32(0), B.CreateZExt(handle(t), I64), lv});
      auto centre = [&](Value *p, Value *ext) {   // (2p + 1) / extent - 1
        Value *pf = B.CreateUIToFP(p, F32), *ef = B.CreateUIToFP(ext, F32);
        return B.CreateFSub(B.CreateFDiv(B.CreateFAdd(B.CreateFMul(pf, cf(B, F32, 2.0)), cf(B, F32, 1.0)), ef), cf(B, F32, 1.0));
      };
      Value *sc = centre(x0, B.CreateExtractElement(sz, (uint64_t)0)), *tc = centre(x1, B.CreateExtractElement(sz, (uint64_t)1));
      Value *one = cf(B, F32, 1.0), *mone = cf(B, F32, -1.0), *ns = B.CreateFNeg(sc), *nt = B.CreateFNeg(tc);
      Value *dirs[6][3] = {{one, nt, ns}, {mone, nt, sc}, {sc, one, tc}, {sc, mone, nt}, {sc, nt, one}, {ns, nt, mone}};
      Value *face = layer ? B.CreateZExtOrTrunc(layer, I32) : B.getInt32(0), *d3[3];
      for (unsigned c = 0; c < 3; ++c) {
        d3[c] = dirs[5][c];
        for (int f = 4; f >= 0; --f) d3[c] = B.CreateSelect(B.CreateICmpEQ(face, B.getInt32(f)), dirs[f][c], d3[c]);
      }
      Value *h = B.CreateZExt(B.CreateOr(handle(t), X.ldc(X.i32(), sg)), I64);
      Value *li = slice ? B.CreateZExtOrTrunc(slice, I32) : (Value *)UndefValue::get(I32);
      r = B.CreateCall(X.decl("llvm.nvvm.tex.fetch." + sfx, rt, {I32, I64, I64, F32, F32, F32, I32, F32}),
                       {B.getInt32(64 | 32 | dimCode(t.dim)), h, B.getInt64(0), d3[0], d3[1], d3[2], li, B.CreateUIToFP(lv, F32)});
    } else if (t.storage) {
      const bool ms = t.dim == "2dms";   // its "lod" operand is the sample
      if (ms) msCoord(lv, x0, x1);
      bool levelled = !ms && lod && !(isa<ConstantInt>(lod) && cast<ConstantInt>(lod)->isZero());
      r = B.CreateCall(X.decl("llvm.nvvm.surface.load." + sfx, rt, {I64, I64, I32, I32, I32, I32}),
                       {B.getInt64((X.rog ? 0x140 : 0x540) | dimCode(cube ? "2darray" : t.dim)), B.CreateZExt(levelled ? X.storageLevelHandle(t, lod) : handle(t), I64), x0, x1, x2, l});
    } else {
      bool ms = StringRef(t.dim).starts_with("2dms");
      unsigned mode = ms ? 256 | dimCode(t.dim) : t.dim == "buffer" ? dimCode(t.dim) : 32 | dimCode(cube ? "2darray" : t.dim);
      r = B.CreateCall(X.decl("llvm.nvvm.tex.load." + sfx, rt, {I32, I64, I64, I32, I32, I32, I32, I32, I32}),
                       {B.getInt32(mode), B.CreateZExt(handle(t), I64), B.getInt64(0), x0, x1, x2, l,
                        ms ? B.getInt32(0) : lv, ms ? lv : (Value *)UndefValue::get(I32)});
    }
    return texResult(ci, r);
  }
  // calculate_{clamped,unclamped}_lod_<dim>(texture, sampler, coord, i32): NVIDIA's lowering of textureQueryLod (CPU
  // oracle 15-dic): llvm.nvvm.tex.get.lod(64 | dim, h, 0, u, v, w, i1 clamped) -> float; implicit derivatives, so
  // fragment functions only (Metal's rule too)
  if (name.starts_with("air.calculate_clamped_lod_") || name.starts_with("air.calculate_unclamped_lod_")) {
    if (X.stage != "fragment") fail("intrinsic", name.str() + " outside a fragment function");
    TexInfo &t = texOf(arg(0), "sample", name); TexInfo &s = texOf(arg(1), "sampler", "", true);
    Value *coord = arg(2), *h = texHandle(t, &s);
    Value *u = fcomp(coord, 0), *v = spatial(t.dim) > 1 ? fcomp(coord, 1) : UndefValue::get(F32);
    Value *w = spatial(t.dim) > 2 ? fcomp(coord, 2) : UndefValue::get(F32);
    Value *r = B.CreateCall(X.decl("llvm.nvvm.tex.get.lod", F32, {I32, I64, I64, F32, F32, F32, B.getInt1Ty()}),
                            {B.getInt32(64 | dimCode(t.dim)), h, B.getInt64(0), u, v, w, B.getInt1(name.starts_with("air.calculate_clamped_lod_"))});
    return ci->getType()->isFloatTy() ? r : B.CreateFPCast(r, ci->getType());
  }
  // gather_compare_depth_*(texture, sampler, [i32,] coord, [layer,] reference, [offset,] ...): the four comparisons
  // of the footprint, NVIDIA's tex.gather.compare (as textureGather of a shadow sampler)
  bool compare = name.starts_with("air.sample_compare_") || name.starts_with("air.gather_compare_"), gather = name.starts_with("air.gather_");
  if (name.starts_with("air.sample_texture_") || name.starts_with("air.sample_depth_") || compare ||
      name.starts_with("air.gather_texture_") || name.starts_with("air.gather_depth_")) {
    TexInfo &t = texOf(arg(0), "sample", name); TexInfo &s = texOf(arg(1), "sampler", "", true);
    unsigned at = 2;
    if ((compare || name.starts_with("air.sample_depth_") || name.starts_with("air.gather_depth_")) &&
        arg(at)->getType()->isIntegerTy(32)) at++;  // the depth functions' leading i32
    Value *coord = arg(at++);
    Value *layer = isArray(t.dim) ? arg(at++) : nullptr;
    Value *ref = compare ? arg(at++) : nullptr;
    bool grad = name.contains("_grad");
    Value *ddx = nullptr, *ddy = nullptr;
    if (grad) { ddx = arg(at); ddy = arg(at + 1); at += 3; }
    Value *offset = nullptr, *lod = nullptr; bool isLod = false;
    int gatherComp = -1;
    for (unsigned i = at; i < n; ++i) {
      Value *v = arg(i);
      if (!offset && v->getType()->isVectorTy() && v->getType()->getScalarType()->isIntegerTy(32) && t.dim != "cube") { offset = v; continue; }
      if (!grad && !lod && v->getType()->isFloatingPointTy() && i > at && arg(i - 1)->getType()->isIntegerTy(1)) {
        auto *flag = dyn_cast<ConstantInt>(arg(i - 1));
        if (!flag) {
          // a run-time level/bias choice (a function constant Apple's compiler left as a value): both samples, unconditional
          // (an implicit-derivative one stays in uniform control flow), and the one the flag names (PB7)
          Value *c = arg(i - 1);
          auto *a = cast<CallInst>(ci->clone()), *b = cast<CallInst>(ci->clone());
          a->setArgOperand(i - 1, B.getTrue()); b->setArgOperand(i - 1, B.getFalse());
          a->insertBefore(ci); b->insertBefore(ci);
          Value *ra = texture(a, name), *rb = texture(b, name);
          a->eraseFromParent(); b->eraseFromParent();
          return B.CreateSelect(c, ra, rb);
        }
        isLod = flag->isOne(); lod = v; ++i;  // skip the min-LOD clamp that follows
        continue;
      }
      if (gather && v->getType()->isIntegerTy(32) && i + 1 == n - 0) gatherComp = 0;
    }
    if (gather) {
      // gather(texture, sampler, coord, [layer,] offset, component, access)
      auto *c = dyn_cast<ConstantInt>(arg(n - 2));
      gatherComp = c ? (int)c->getZExtValue() : 0;
    }
    if (offset && isa<Constant>(offset) && cast<Constant>(offset)->isZeroValue()) offset = nullptr;
    // a run-time offset (QuartzCore's simple_rim: from a uniform) takes the same intrinsic as a constant one: NVIDIA's
    // frontend lowers OpImageSampleImplicitLod with a non-constant Offset to tex.fetch.offset with the offset in
    // registers (CPU oracle, 2026-12-04; Vulkan's validation allows Offset only on gathers, the driver's lowering
    // does not care), and gathers likewise (textureGatherOffset with a uniform offset)
    unsigned mode = 64 | dimCode(t.dim);
    if (lod && !isLod && X.stage != "fragment") { isLod = true; lod = cf(B, X.f32(), 0.0); }  // no derivatives outside fragments
    if (lod && isLod) mode |= 32;
    else if (lod && !(isa<ConstantFP>(lod) && cast<ConstantFP>(lod)->isZero())) mode |= 16;
    else lod = nullptr;
    Value *h = texHandle(t, &s);
    Value *u = fcomp(coord, 0), *v = spatial(t.dim) > 1 ? fcomp(coord, 1) : UndefValue::get(F32);
    Value *w = spatial(t.dim) > 2 ? fcomp(coord, 2) : UndefValue::get(F32);
    Value *li = UndefValue::get(I32);
    if (layer) li = layer->getType()->isIntegerTy() ? B.CreateZExtOrTrunc(layer, I32)
                   : (Value *)B.CreateCall(X.decl("llvm.nvvm.cvt.i32.f32", I32, {I32, F32}, true), {B.getInt32(68), B.CreateFPExt(layer, F32)});
    Value *lf = lod ? (lod->getType()->isFloatTy() ? lod : B.CreateFPExt(lod, F32)) : UndefValue::get(F32);
    Type *rt = texelTy(t); std::string sfx = t.comp == "f" ? "v4f32" : "v4i32";
    Value *r;
    if (gather) {
      std::vector<Value *> a = {B.getInt32(64 | dimCode(t.dim)), h, B.getInt64(0), u, v, w, li, B.getInt32(gatherComp)};
      std::vector<Type *> ty = {I32, I64, I64, F32, F32, F32, I32, I32};
      std::string fn = "llvm.nvvm.tex.gather." + sfx;
      if (ref) { a.push_back(B.CreateFPExt(ref, F32)); ty.push_back(F32); fn = "llvm.nvvm.tex.gather.compare." + sfx; a[7] = B.getInt32(0); }
      if (offset) {
        // NVIDIA's own lowering of textureGatherOffset (CPU oracle, 2026-12-04: a constant and a run-time offset
        // alike): llvm.nvvm.tex.gather.offset.<ty>(mode, h, 0, u, v, w, layer, ox, oy, oz, component)
        // with a reference (textureGatherOffset of a shadow sampler, CPU oracle 14-dic): gather.compare.offset
        // (mode, h, 0, u, v, w, layer, ox, oy, oz, component 0, ref)
        Value *rf = ref ? a.back() : nullptr;
        if (ref) { a.pop_back(); ty.pop_back(); }
        a.pop_back(); ty.pop_back();
        for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? icomp(offset, c) : UndefValue::get(I32)); ty.push_back(I32); }
        a.push_back(B.getInt32(ref ? 0 : gatherComp)); ty.push_back(I32);
        fn = "llvm.nvvm.tex.gather.offset." + sfx;
        if (ref) { a.push_back(rf); ty.push_back(F32); fn = "llvm.nvvm.tex.gather.compare.offset." + sfx; }
      }
      r = B.CreateCall(X.decl(fn, rt, ty), a);
    } else if (grad) {
      std::vector<Value *> a = {B.getInt32(64 | dimCode(t.dim)), h, B.getInt64(0), u, v, w, li};
      std::vector<Type *> ty = {I32, I64, I64, F32, F32, F32, I32};
      for (Value *d : {ddx, ddy}) for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? fcomp(d, c) : UndefValue::get(F32)); ty.push_back(F32); }
      // NVIDIA's lowering of textureGrad{,Offset} on plain and shadow samplers (CPU oracle 14-dic): offsets after the
      // gradients, the reference last: tex.fetch[.compare].grad[.offset]
      if (offset) for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? icomp(offset, c) : UndefValue::get(I32)); ty.push_back(I32); }
      if (ref) { a.push_back(B.CreateFPExt(ref, F32)); ty.push_back(F32); }
      r = B.CreateCall(X.decl(std::string("llvm.nvvm.tex.fetch.") + (ref ? "compare." : "") + "grad" + (offset ? ".offset." : ".") + sfx, rt, ty), a);
    } else {
      std::vector<Value *> a = {B.getInt32(mode), h, B.getInt64(0), u, v, w, li, lf};
      std::vector<Type *> ty = {I32, I64, I64, F32, F32, F32, I32, F32};
      std::string fn = "llvm.nvvm.tex.fetch." + sfx;
      if (offset) {
        for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? icomp(offset, c) : UndefValue::get(I32)); ty.push_back(I32); }
        fn = "llvm.nvvm.tex.fetch.offset." + sfx;
      }
      // the reference goes last, after the offsets when there are some (CPU oracle 14-dic: tex.fetch.compare.offset)
      if (ref) { a.push_back(B.CreateFPExt(ref, F32)); ty.push_back(F32); fn = std::string("llvm.nvvm.tex.fetch.compare.") + (offset ? "offset." : "") + sfx; }
      r = B.CreateCall(X.decl(fn, rt, ty), a);
    }
    return texResult(ci, r);
  }
  fail("intrinsic", "texture operation " + name);
}

}  // namespace a2n
