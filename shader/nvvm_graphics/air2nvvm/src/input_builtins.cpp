// Compute, mesh/object, vertex, fragment and tessellation inputs.
#include "translation.h"

namespace a2n {

// thread and grid positions of a kernel (and the SIMD-group builtins of any stage)
Value * Translation::computeArg(MDNode *n, const std::string &kind, Type *ty) {
auto asTy = [&](Value *x) -> Value * {  // a 32-bit <3 x i32> system value to the argument's type (uint, uint2, uint3, ushort...)
  if (x->getType() == ty) return x;
  auto *vt = dyn_cast<FixedVectorType>(ty);
  unsigned want = vt ? vt->getNumElements() : 1;
  Type *et = ty->getScalarType();
  if (!x->getType()->isVectorTy()) return B.CreateZExtOrTrunc(x, ty);
  if (want == 1) return B.CreateZExtOrTrunc(B.CreateExtractElement(x, uint64_t(0)), et);
  SmallVector<int, 4> m; for (unsigned i = 0; i < want; ++i) m.push_back(i);
  Value *s = B.CreateShuffleVector(x, m);
  return et->isIntegerTy(32) ? s : B.CreateZExtOrTrunc(s, ty);
};
  Value *v = nullptr;
  if (kernel && kind == "air.thread_position_in_grid") {
    Value *gid = X.sreg3(44, "nv.glv.adjust_workgroup_id"), *sz = X.sreg3(41, "nv.glv.adjust_workgroup_size"),
          *lid = X.sreg3(38, "nv.glv.adjust_local_id");
    Value *base = UndefValue::get(gid->getType());
    for (unsigned i = 0; i < 3; ++i) base = B.CreateInsertElement(base, X.pushWord(3 + i), i);
    v = asTy(B.CreateAdd(B.CreateAdd(B.CreateMul(gid, sz), lid), base));
  } else if (kernel && kind == "air.threadgroup_position_in_grid") {
    Value *gid = X.sreg3(44, "nv.glv.adjust_workgroup_id"), *base = UndefValue::get(gid->getType());
    for (unsigned i = 0; i < 3; ++i) base = B.CreateInsertElement(base, X.pushWord(6 + i), i);
    v = asTy(B.CreateAdd(gid, base));
  } else if (kernel && kind == "air.thread_position_in_threadgroup") v = asTy(X.sreg3(38, "nv.glv.adjust_local_id"));
  else if (kernel && kind == "air.threads_per_threadgroup") v = asTy(X.sreg3(41, "nv.glv.adjust_workgroup_size"));
  else if (kernel && kind == "air.thread_index_in_threadgroup") {
    Value *l = X.sreg3(38, "nv.glv.adjust_local_id"), *s = X.sreg3(41, "nv.glv.adjust_workgroup_size");
    auto e = [&](Value *x, unsigned i) { return B.CreateExtractElement(x, i); };
    v = asTy(B.CreateAdd(e(l, 0), B.CreateMul(e(s, 0), B.CreateAdd(e(l, 1), B.CreateMul(e(s, 1), e(l, 2))))));
  } else if (kernel && (kind == "air.threads_per_grid" || kind == "air.threadgroups_per_grid")) {
    unsigned first = kind == "air.threads_per_grid" ? 0 : 9;
    Value *groups = X.sreg3(47, nullptr); X.usesNumGroups = true;
    Value *r = UndefValue::get(groups->getType());
    for (unsigned i = 0; i < 3; ++i) {
      Value *w = X.pushWord(first + i);
      Value *ind = B.CreateICmpNE(B.CreateAnd(w, B.getInt32(0x80000000u)), B.getInt32(0));
      Value *g = B.CreateExtractElement(groups, i);
      Value *gpu = first == 0 ? B.CreateMul(g, B.CreateAnd(w, B.getInt32(0x7fffffff))) : g;
      r = B.CreateInsertElement(r, B.CreateSelect(ind, gpu, w), i);
    }
    v = asTy(r);
  } else if (kind == "air.thread_index_in_simdgroup") v = asTy(X.sreg(12));
  else if (kind == "air.threads_per_simdgroup" || kind == "air.thread_execution_width") v = asTy(B.getInt32(32));
  else if (kernel && (kind == "air.simdgroup_index_in_threadgroup" || kind == "air.simdgroups_per_threadgroup" ||
                      kind == "air.quadgroup_index_in_threadgroup" || kind == "air.thread_index_in_quadgroup" ||
                      kind == "air.quadgroups_per_threadgroup")) {
    Value *l = X.sreg3(38, "nv.glv.adjust_local_id"), *s = X.sreg3(41, "nv.glv.adjust_workgroup_size");
    auto e = [&](Value *x, unsigned i) { return B.CreateExtractElement(x, i); };
    Value *lin = B.CreateAdd(e(l, 0), B.CreateMul(e(s, 0), B.CreateAdd(e(l, 1), B.CreateMul(e(s, 1), e(l, 2)))));
    Value *tot = B.CreateMul(B.CreateMul(e(s, 0), e(s, 1)), e(s, 2));
    if (kind == "air.simdgroup_index_in_threadgroup") v = asTy(B.CreateLShr(lin, 5));
    else if (kind == "air.simdgroups_per_threadgroup") v = asTy(B.CreateLShr(B.CreateAdd(tot, B.getInt32(31)), 5));
    else if (kind == "air.quadgroups_per_threadgroup") v = asTy(B.CreateLShr(B.CreateAdd(tot, B.getInt32(3)), 2));
    else if (kind == "air.quadgroup_index_in_threadgroup") v = asTy(B.CreateLShr(lin, 2));
    else v = asTy(B.CreateAnd(X.sreg(12), B.getInt32(3)));
  }
  return v;
}

// mesh and object (task) stages
Value * Translation::meshArg(MDNode *n, const std::string &kind, Type *ty) {
auto asTy = [&](Value *x) -> Value * {  // a 32-bit <3 x i32> system value to the argument's type (uint, uint2, uint3, ushort...)
  if (x->getType() == ty) return x;
  auto *vt = dyn_cast<FixedVectorType>(ty);
  unsigned want = vt ? vt->getNumElements() : 1;
  Type *et = ty->getScalarType();
  if (!x->getType()->isVectorTy()) return B.CreateZExtOrTrunc(x, ty);
  if (want == 1) return B.CreateZExtOrTrunc(B.CreateExtractElement(x, uint64_t(0)), et);
  SmallVector<int, 4> m; for (unsigned i = 0; i < want; ++i) m.push_back(i);
  Value *s = B.CreateShuffleVector(x, m);
  return et->isIntegerTy(32) ? s : B.CreateZExtOrTrunc(s, ty);
};
  Value *v = nullptr;
  if (ms && kind == "air.mesh") {
    // !{"air.mesh_type_info", !{vertex members}, !{primitive members}, i32 NV, i32 NP, !"air.triangle"}
    auto *ti = cast<MDNode>(n->getOperand(2));
    if (mdstr(ti->getOperand(0)) != "air.mesh_type_info") fail("metadata", "air.mesh without air.mesh_type_info");
    X.meshNV = (unsigned)mdint(ti->getOperand(3)); X.meshNP = (unsigned)mdint(ti->getOperand(4));
    X.meshTopo = mdstr(ti->getOperand(5)); X.meshTopo = X.meshTopo.substr(X.meshTopo.find('.') + 1);
    if (X.meshTopo != "point" && X.meshTopo != "line" && X.meshTopo != "triangle") fail("metadata", "mesh topology " + X.meshTopo);
    if (X.meshNV > 256 || X.meshNP > 512) fail("metadata", "mesh output counts beyond Metal's limits");
    for (const MDOperand &mo : cast<MDNode>(ti->getOperand(1))->operands()) {
      auto *e = cast<MDNode>(mo); std::string k = mdstr(e->getOperand(0));
      if (k == "air.position") X.prop({0, 3, 2});
      else if (k == "air.mesh_vertex_data") {
        unsigned s = X.slotFor(mdstr(e->getOperand(2))); X.meshVtxSlot[(unsigned)mdint(e->getOperand(1))] = s; X.prop({(int)s, 3, 2});
      } else if (k == "air.clip_distance") {
        // pb35 cclip: clip distance i at slot 8 + i, properties (5, 1); Metal allows 8, as Vulkan's maxClipDistances
        int ai = -1; for (unsigned q = 1; q + 1 < e->getNumOperands(); q++) if (mdstr(e->getOperand(q)) == "air.clip_distance_array_size") ai = (int)q + 1;
        X.meshClip = ai < 0 ? 1 : (unsigned)mdint(e->getOperand(ai));
        if (!X.meshClip || X.meshClip > 8) fail("metadata", "clip distance array size beyond 8");
        for (unsigned q = 0; q < X.meshClip; q++) X.prop({(int)(8 + q), 5, 1});
      } else fail("metadata", "mesh vertex member not translated yet: " + k);
    }
    // a per-primitive output: NVIDIA's props add 7, 15 (a.mesh/b.mesh: perprimitiveEXT locations, PrimitiveID, Layer)
    for (const MDOperand &mo : cast<MDNode>(ti->getOperand(2))->operands()) {
      auto *e = cast<MDNode>(mo); std::string k = mdstr(e->getOperand(0));
      if (k == "air.mesh_primitive_data") {
        unsigned s = X.slotFor(mdstr(e->getOperand(2))); X.meshPrimSlot[(unsigned)mdint(e->getOperand(1))] = s; X.prop({(int)s, 7, 15, 3, 2});
      } else if (k == "air.render_target_array_index") X.prop({4, 7, 15});
      else if (k == "air.primitive_id") X.prop({2, 7, 15});   // pb35 cprim
      else fail("metadata", "mesh primitive member not translated yet: " + k);
    }
    v = Constant::getNullValue(ty);  // only the air.set_*_mesh calls use it
  } else if (mo && kind == "air.payload") {
    // [[payload]] (object_data, addrspace 6): NVIDIA's task payload (taskPayloadSharedEXT), a threadgroup block the
    // object writes and its mesh threadgroups read. NVIDIA's lowering of a uint[N] payload (pb37, CPU, task and
    // mesh): an addrspace(3) [N x i32] global reached as threadgroup memory is, with its own GLVC record (Records::
    // payload). The argument is a cast of it, retyped to addrspace(3) after inlining (retypePayload).
    int64_t bytes = after(n, "air.arg_type_size", 0);
    if (bytes <= 0 || bytes > 16384) fail("metadata", "payload of " + std::to_string(bytes) + " bytes (Metal allows up to 16 KB)");
    if (X.payload) fail("metadata", "two payload arguments");
    auto *at = ArrayType::get(B.getInt8Ty(), (uint64_t)bytes);
    X.payload = new GlobalVariable(M, at, false, GlobalValue::InternalLinkage, UndefValue::get(at), "nvmtl.payload", nullptr,
                                   GlobalValue::NotThreadLocal, 3);
    X.payload->setAlignment(Align(16));
    v = ConstantExpr::getAddrSpaceCast(X.payload, ty);
  } else if (os && kind == "air.mesh_grid_properties") {
    // the mesh grid an object threadgroup launches: its task header (see the prologue below)
    X.grid = true;
    v = Constant::getNullValue(ty);  // only the set call uses it
  } else if (mo && kind == "air.thread_position_in_threadgroup") v = asTy(meshLocal());
  else if (mo && kind == "air.threads_per_threadgroup") v = asTy(X.sreg3(41, "nv.glv.adjust_workgroup_size"));
  else if (mo && kind == "air.thread_index_in_threadgroup") v = asTy(meshIndex());
  else if (mo && kind == "air.threadgroup_position_in_grid") v = asTy(meshGroup());
  else if (mo && kind == "air.threadgroups_per_grid") v = asTy(meshGroups());
  else if (mo && kind == "air.thread_position_in_grid")
    v = asTy(B.CreateAdd(B.CreateMul(meshGroup(), X.sreg3(41, "nv.glv.adjust_workgroup_size")), meshLocal()));
  return v;
}

// vertex attributes and ids
Value * Translation::vertexArg(MDNode *n, const std::string &kind, Type *ty) {
auto asTy = [&](Value *x) -> Value * {  // a 32-bit <3 x i32> system value to the argument's type (uint, uint2, uint3, ushort...)
  if (x->getType() == ty) return x;
  auto *vt = dyn_cast<FixedVectorType>(ty);
  unsigned want = vt ? vt->getNumElements() : 1;
  Type *et = ty->getScalarType();
  if (!x->getType()->isVectorTy()) return B.CreateZExtOrTrunc(x, ty);
  if (want == 1) return B.CreateZExtOrTrunc(B.CreateExtractElement(x, uint64_t(0)), et);
  SmallVector<int, 4> m; for (unsigned i = 0; i < want; ++i) m.push_back(i);
  Value *s = B.CreateShuffleVector(x, m);
  return et->isIntegerTy(32) ? s : B.CreateZExtOrTrunc(s, ty);
};
  Value *v = nullptr;
  if (vs && kind == "air.vertex_input") {
    int loc = after(n, "air.location_index");
    Type *et = ty->getScalarType();
    unsigned k = ty->isVectorTy() ? cast<FixedVectorType>(ty)->getNumElements() : 1;
    Type *rt = et->isFloatingPointTy() ? X.f32() : X.i32();
    if (k > 1) rt = FixedVectorType::get(rt, k);
    v = X.readAttr(rt, 0, kUserSlotBase + loc);
    if (rt != ty) v = et->isFloatingPointTy() ? B.CreateFPTrunc(v, ty) : B.CreateTrunc(v, ty);
  } else if (vs && kind == "air.vertex_id") v = asTy(X.readAttr(X.i32(), 2, 1));
  else if (vs && kind == "air.instance_id") {
    // Metal's instance_id includes the base instance, as Vulkan's InstanceIndex: NVIDIA's own Lower (n8 capture,
    // 082/022 .lower.glvc) adds driver constant bank 0 offset 4 to the hardware instance attribute
    Value *base = B.CreateCall(X.decl("llvm.nvvm.load.constant.i32.i32", X.i32(), {X.i32(), X.i32(), X.i32()}, true),
                               {B.getInt32(0), B.getInt32(0), B.getInt32(4)});
    v = asTy(B.CreateAdd(X.readAttr(X.i32(), 0, 3), base)); X.usesInstance = true;
  }
  else if (vs && kind == "air.base_instance") {
    // the base instance alone: the same driver constant (bank 0, offset 4) instance_id adds. ANGLE reads it on
    // every instanced WebGL vertex to give gl_InstanceID without the base (VSBM in Brave, K1 0650)
    v = asTy(B.CreateCall(X.decl("llvm.nvvm.load.constant.i32.i32", X.i32(), {X.i32(), X.i32(), X.i32()}, true),
                          {B.getInt32(0), B.getInt32(0), B.getInt32(4)}));
    X.usesInstance = true;
  }
  return v;
}

// fragment builtins, varyings and [[color(n)]] reads
Value * Translation::fragmentArg(MDNode *n, const std::string &kind, Type *ty) {
auto asTy = [&](Value *x) -> Value * {  // a 32-bit <3 x i32> system value to the argument's type (uint, uint2, uint3, ushort...)
  if (x->getType() == ty) return x;
  auto *vt = dyn_cast<FixedVectorType>(ty);
  unsigned want = vt ? vt->getNumElements() : 1;
  Type *et = ty->getScalarType();
  if (!x->getType()->isVectorTy()) return B.CreateZExtOrTrunc(x, ty);
  if (want == 1) return B.CreateZExtOrTrunc(B.CreateExtractElement(x, uint64_t(0)), et);
  SmallVector<int, 4> m; for (unsigned i = 0; i < want; ++i) m.push_back(i);
  Value *s = B.CreateShuffleVector(x, m);
  return et->isIntegerTy(32) ? s : B.CreateZExtOrTrunc(s, ty);
};
  Value *v = nullptr;
  if (fs && kind == "air.position") v = X.readAttr(FixedVectorType::get(X.f32(), 4), 0, 0);
  else if (fs && kind == "air.front_facing") v = B.CreateTrunc(X.readAttr(X.i32(), 2, 17), ty);
  else if (fs && kind == "air.sample_id") v = asTy(X.sreg(2));
  else if (fs && kind == "air.render_target_array_index") v = asTy(X.readAttr(X.i32(), 2, 4));
  else if (fs && kind == "air.primitive_id") v = asTy(X.readAttr(X.i32(), 2, 2));   // pb35 cprim: gp.frag's gl_PrimitiveID
  else if (fs && kind == "air.viewport_array_index") v = asTy(X.readAttr(X.i32(), 2, 5));
  else if ((vs || fs) && kind == "air.amplification_count") v = asTy(B.getInt32(X.amplification));
  else if ((vs || fs) && kind == "air.amplification_id")
    // the view index of the multiview pass an amplified pipeline runs as: sreg 11, as NVIDIA's own lowering of
    // gl_ViewIndex (oracle omv, k1-results/vissum-20261215/omv); with the GLVC keys multiviewInShaderViewInstancing and
    // multiviewMask (nvg_glvc_with_state) its compiler instances the views in the shader (one position per view)
    // A fragment reads it as the driver's own fragment of an in-shader-instanced multiview pipeline does (oracle omvf,
    // k1-results/vissum-20261215/omvf hook 014: GLVC key multiviewViewIndexFromLayer, IPA.CONSTANT a[0x64]): the layer
    // input, which the compiler fills with the view index under that key. c[0][4] (the CPU oracle's lowering without
    // the pipeline's state) stays 0 when the views are instanced in the shader (ronda 19-20: slice 1 had view 0's
    // colour); sreg 11 in a fragment stops NVIDIA's compiler (SIGILL, ronda 17)
    v = asTy(X.amplification <= 1 ? (Value *)B.getInt32(0) : vs ? X.sreg(11) : X.readAttr(X.i32(), 2, 4));
  else if (fs && kind == "air.point_coord") v = X.readAttr(FixedVectorType::get(X.f32(), 2), 4, 7);
  else if (fs && kind == "air.barycentric_coord") {
    // VK_KHR_fragment_shader_barycentric as NVIDIA lowers it (CPU oracle 15-dic, bary.frag): one f32 centre read per
    // component, BaryCoordKHR at slots 55-57 and BaryCoordNoPerspKHR at 52-54. Centroid and sample variants are read at
    // the centre, as the reference does (SPIR-V has no centroid or per-sample barycentric built-in): the same value
    // without multisampling, and in a multisampled pass the pixel's centre instead of the covered samples' (PB7)
    unsigned base = has(n, "air.no_perspective") ? 52 : 55;
    unsigned k = ty->isVectorTy() ? cast<FixedVectorType>(ty)->getNumElements() : 1;
    if (k > 3 || !ty->getScalarType()->isFloatTy()) fail("legalization", "[[barycentric_coord]] of an unexpected type");
    Value *b = k > 1 ? (Value *)PoisonValue::get(FixedVectorType::get(X.f32(), k)) : nullptr;
    for (unsigned c = 0; c < k; c++) {
      Value *e = X.readAttr(X.f32(), 0, base + c);
      b = k > 1 ? B.CreateInsertElement(b, e, (uint64_t)c) : e;
    }
    v = b;
  }
  else if (fs && kind == "air.fragment_input") {
    std::string key = mdstr(n->getOperand(2));
    unsigned slot = X.slotFor(key);
    Type *et = ty->getScalarType();
    unsigned k = ty->isVectorTy() ? cast<FixedVectorType>(ty)->getNumElements() : 1;
    Type *rt = et->isFloatingPointTy() ? X.f32() : X.i32();
    if (k > 1) rt = FixedVectorType::get(rt, k);
    bool noper0 = has(n, "air.no_perspective");
    if (has(n, "air.interpolation_function")) {
      // interpolant<T, perspective|no_perspective>: declared as a centre input (GLSL's interpolateAt* inputs, CPU
      // oracle 15-dic), read where each air.interpolate_* call says; the argument is a placeholder pointer
      std::string tn = afterStr(n, "air.arg_type_name");
      bool half = tn.rfind("half", 0) == 0;
      unsigned kk = tn.size() && isdigit((unsigned char)tn.back()) ? (unsigned)(tn.back() - '0') : 1;
      if (!(half || tn.rfind("float", 0) == 0) || kk < 1 || kk > 4) fail("metadata", "an interpolant of type " + tn);
      X.prop(noper0 ? std::vector<int>{(int)slot, 1, 3, 4, 1} : std::vector<int>{(int)slot, 4, 1});
      X.fragIn[slot] = {kk, 0, noper0 ? 2u : 0u, false};
      auto *gt = B.getInt8Ty();
      auto *g = new GlobalVariable(M, gt, true, GlobalValue::InternalLinkage, UndefValue::get(gt), "nvmtl.interp." + Twine(slot), nullptr,
                                   GlobalValue::NotThreadLocal, 1);
      X.interpG[g] = {slot, kk, half};
      v = ConstantExpr::getPointerCast(g, ty);
    } else {
    bool flat = has(n, "air.flat") || !et->isFloatingPointTy(), noper = noper0;
    unsigned readKind = 0;
    bool persample = false;
    if (flat) X.prop({(int)slot, 1, 1, 4, 1});
    else if (has(n, "air.sample")) {
      // [[sample_perspective]] / [[sample_no_perspective]]: interpolated at the running sample (NVIDIA's lowering of
      // interpolateAtSample(x, gl_SampleID), CPU oracle 15-dic: read.attribute kind 10 at that sample's offset)
      persample = true; readKind = 10;
      X.prop(noper ? std::vector<int>{(int)slot, 1, 3, 4, 1} : std::vector<int>{(int)slot, 4, 1});
    }
    else if (has(n, "air.centroid")) { readKind = 4; X.prop(noper ? std::vector<int>{(int)slot, 1, 3, 2, 2, 4, 1} : std::vector<int>{(int)slot, 2, 2, 4, 1}); }
    else X.prop(noper ? std::vector<int>{(int)slot, 1, 3, 4, 1} : std::vector<int>{(int)slot, 4, 1});
    v = persample ? X.readAttrAt(rt, readKind, slot, X.sampleIpaOffset(X.sreg(2))) : X.readAttr(rt, readKind, slot);
    {
      std::string tn = afterStr(n, "air.arg_type_name");
      unsigned t = et->isFloatingPointTy() ? 0 : (tn.rfind("int", 0) == 0 || tn.rfind("short", 0) == 0 || tn.rfind("char", 0) == 0) ? 1 : 2;
      X.fragIn[slot] = {k, t, flat ? 1u : noper ? 2u : 0u, has(n, "air.centroid")};
    }
    if (rt != ty) v = et->isFloatingPointTy() ? B.CreateFPTrunc(v, ty) : B.CreateTrunc(v, ty);
    }
  } else if (fs && kind == "air.render_target") {
    // [[color(n)]]: a read of input attachment n at the fragment's pixel, as NVIDIA lowers subpassLoad
    // (tex.load 2D array at fptosi(FragCoord.xy), layer = the fragment's layer)
    unsigned rt = (unsigned)mdint(n->getOperand(2));
    if (rt >= 8) fail("metadata", "a [[color(" + Twine(rt) + ")]] input");
    Type *et = ty->getScalarType();
    unsigned k = ty->isVectorTy() ? cast<FixedVectorType>(ty)->getNumElements() : 1;
    if (k > 4 || !(et->isFloatTy() || et->isHalfTy() || et->isIntegerTy(32)))
      fail("metadata", "a [[color(n)]] input of this type (32-bit float/integer or half, up to 4 components)");
    // framebuffer fetch as a texture read (the reference driver's design, written here: the runtime copies the attachment to a
    // scratch image before a draw that reads it and binds that image's view at fragment texture slot fetchBase + n,
    // above every slot the function's own textures take, so the layout is the measured fixed one and no set 3 exists
    if (X.fetchBase + rt >= 128) fail("resource", "[[color(" + Twine(rt) + ")]] needs a texture slot beyond Metal's 128");
    TexInfo ti; ti.dim = "2darray"; ti.comp = et->isFloatingPointTy() ? "f" : "u"; ti.slot = X.fetchBase + rt;
    auto *g = X.handleGlobal(X.texG, "texture", ti.slot, &ti);
    X.fetchMask |= 1u << rt; X.fetchSlot[rt] = ti.slot;
    Value *h = B.CreateZExt(X.ldc(X.i32(), g), B.getInt64Ty());
    Value *pos = B.CreateFPToSI(X.readAttr(FixedVectorType::get(X.f32(), 4), 0, 0), FixedVectorType::get(X.i32(), 4));
    Value *layer = X.readAttr(X.i32(), 2, 4);
    Type *rt4 = FixedVectorType::get(et->isFloatingPointTy() ? X.f32() : X.i32(), 4);
    auto f = X.decl(et->isFloatingPointTy() ? "llvm.nvvm.tex.load.v4f32" : "llvm.nvvm.tex.load.v4i32", rt4,
                    {X.i32(), B.getInt64Ty(), B.getInt64Ty(), X.i32(), X.i32(), X.i32(), X.i32(), X.i32(), X.i32()});
    Value *t = B.CreateCall(f, {B.getInt32(4), h, B.getInt64(0), B.CreateExtractElement(pos, uint64_t(0)), B.CreateExtractElement(pos, 1),
                                UndefValue::get(X.i32()), layer, B.getInt32(0), B.getInt32(0)});
    if (k < 4) {
      SmallVector<int, 4> m; for (unsigned i = 0; i < k; ++i) m.push_back(i);
      t = k == 1 ? B.CreateExtractElement(t, uint64_t(0)) : B.CreateShuffleVector(t, m);
    }
    if (et->isHalfTy()) t = B.CreateFPTrunc(t, ty);
    v = t;
  }
  return v;
}

// post-tessellation vertex functions
Value * Translation::patchArg(MDNode *n, const std::string &kind, Type *ty) {
auto asTy = [&](Value *x) -> Value * {  // a 32-bit <3 x i32> system value to the argument's type (uint, uint2, uint3, ushort...)
  if (x->getType() == ty) return x;
  auto *vt = dyn_cast<FixedVectorType>(ty);
  unsigned want = vt ? vt->getNumElements() : 1;
  Type *et = ty->getScalarType();
  if (!x->getType()->isVectorTy()) return B.CreateZExtOrTrunc(x, ty);
  if (want == 1) return B.CreateZExtOrTrunc(B.CreateExtractElement(x, uint64_t(0)), et);
  SmallVector<int, 4> m; for (unsigned i = 0; i < want; ++i) m.push_back(i);
  Value *s = B.CreateShuffleVector(x, m);
  return et->isIntegerTy(32) ? s : B.CreateZExtOrTrunc(s, ty);
};
  Value *v = nullptr;
  if (vs && !X.patch.empty() && kind == "air.position_in_patch") {
    // [[position_in_patch]]: the tessellation coordinate u, v (NVIDIA's lowering: attribute 16, two components);
    // a triangle patch's third barycentric is 1 - u - v, computed as NVIDIA's lowering of gl_TessCoord.z does
    unsigned k = X.patch == "quad" ? 2 : 3;
    if (!ty->isVectorTy() || cast<FixedVectorType>(ty)->getNumElements() != k)
      fail("metadata", "position_in_patch of a " + X.patch + " patch that is not a " + std::to_string(k) + "-vector");
    Value *uv = X.readAttrAt(FixedVectorType::get(X.f32(), 2), 0, 16, B.getInt32(0));
    if (k == 3) {
      Value *u = B.CreateExtractElement(uv, uint64_t(0)), *w = B.CreateExtractElement(uv, 1);
      Value *z = B.CreateFSub(B.CreateFSub(ConstantFP::get(X.f32(), 1.0), u), w);
      uv = B.CreateInsertElement(B.CreateInsertElement(B.CreateInsertElement(UndefValue::get(FixedVectorType::get(X.f32(), 3)), u, uint64_t(0)), w, 1), z, 2);
    }
    v = uv->getType() == ty ? uv : B.CreateFPTrunc(uv, ty);
  } else if (vs && !X.patch.empty() && kind == "air.patch_id") {
    v = asTy(X.readAttrAt(X.i32(), 2, 2, B.getInt32(0)));  // gl_PrimitiveID of the stage: attribute (2, 2)
  } else if (vs && !X.patch.empty() && kind == "air.patch_control_point_input") {
    // patch_control_point<T>: the AIR function reads control point i through an externally defined function
    // (i32 i, ptr) -> { fields }; give it a body that reads each field's attribute of vertex i
    auto *fn_md = dyn_cast<MDNode>(n->getOperand(2));
    if (!fn_md || mdstr(fn_md->getOperand(0)) != "air.patch_control_point_function") fail("metadata", "patch_control_point_input without its function");
    auto *cpf = dyn_cast_or_null<Function>(cast<ValueAsMetadata>(fn_md->getOperand(1))->getValue()->stripPointerCasts());
    if (!cpf || !cpf->isDeclaration()) fail("metadata", "patch control point function not an external declaration");
    auto *st = dyn_cast<StructType>(cpf->getReturnType());
    if (!st || st->getNumElements() != n->getNumOperands() - 3) fail("metadata", "patch control point fields do not match their metadata");
    IRBuilder<>::InsertPointGuard guard(B);
    B.SetInsertPoint(BasicBlock::Create(C, "entry", cpf));
    Value *r = UndefValue::get(st);
    for (unsigned j = 0; j < st->getNumElements(); ++j) {
      auto *fm = cast<MDNode>(n->getOperand(3 + j));
      int loc = after(fm, "air.location_index");
      if (loc < 0) fail("metadata", "patch control point field without location_index");
      Type *ft = st->getElementType(j), *et = ft->getScalarType();
      unsigned k = ft->isVectorTy() ? cast<FixedVectorType>(ft)->getNumElements() : 1;
      Type *rt = et->isFloatingPointTy() ? X.f32() : X.i32();
      if (k > 1) rt = FixedVectorType::get(rt, k);
      Value *f = X.readAttrAt(rt, 0, kUserSlotBase + loc, cpf->getArg(0));
      if (rt != ft) f = et->isFloatingPointTy() ? B.CreateFPTrunc(f, ft) : B.CreateTrunc(f, ft);
      r = B.CreateInsertValue(r, f, j);
      X.patchInSlots.push_back(kUserSlotBase + loc);
      X.patchInSize[kUserSlotBase + loc] = k;
    }
    B.CreateRet(r);
    cpf->setLinkage(GlobalValue::InternalLinkage); cpf->setSection("");
    v = Constant::getNullValue(ty);
  }
  return v;
}

}  // namespace a2n
