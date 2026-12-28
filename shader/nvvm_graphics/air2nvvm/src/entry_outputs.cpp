// The call of the AIR body and what it returns, as NVVM writes.
#include "translation.h"

namespace a2n {

void Translation::emitOutputs() {
  // an object function: its mesh grid is the task header NVIDIA's EmitMeshTasksEXT writes (write.mesh.task.i32 at 4:
  // x * y * z, 8, 12, 16: x, y, z; pb35 ctask, pb37 CPU lowerings), written where Metal sets it
  // (air.set_threadgroups_per_grid_mesh_properties, by any thread). It starts at zero threadgroups (thread 0, then a
  // threadgroup barrier) so that a threadgroup in which no thread sets it launches none. No threadgroup word holds
  // it: in a task stage NVIDIA places every addrspace(3) variable in the task memory, where an unplaced one overlaps the
  // payload (pb37: the compiler read the grid from the payload's first word).
  if (os) {
    Value *first = B.CreateICmpEQ(meshIndex(), B.getInt32(0));
    BasicBlock *init = BasicBlock::Create(C, "grid.init", entry), *body = BasicBlock::Create(C, "body", entry);
    B.CreateCondBr(first, init, body);
    B.SetInsertPoint(init);
    X.taskGrid(B.getInt32(0), B.getInt32(0), B.getInt32(0));
    B.CreateBr(body);
    B.SetInsertPoint(body);
    B.CreateCall(X.decl("llvm.nvvm.barrier0", B.getVoidTy(), {}));
    B.CreateCall(X.decl("llvm.nvvm.membar", B.getVoidTy(), {X.i32()}), {B.getInt32(17)});
    X.usesBarrier = X.usesShared = true;
  }
  call = B.CreateCall(air, args);
  // an object function's end: the threadgroup exits; the hardware launches the grid in its task header with its payload
  if (os) B.CreateCall(X.decl("llvm.nvvm.exit", B.getVoidTy(), {}));
  Value *ret = call;
  auto field = [&](unsigned i) -> Value * { return ret->getType()->isStructTy() ? B.CreateExtractValue(ret, i) : ret; };
  auto to32 = [&](Value *v) -> Value * {
    Type *et = v->getType()->getScalarType();
    if (et->isFloatTy() || et->isIntegerTy(32)) return v;
    unsigned k = v->getType()->isVectorTy() ? cast<FixedVectorType>(v->getType())->getNumElements() : 1;
    Type *t = et->isFloatingPointTy() ? X.f32() : X.i32(); if (k > 1) t = FixedVectorType::get(t, k);
    return et->isFloatingPointTy() ? B.CreateFPExt(v, t) : B.CreateZExt(v, t);
  };
  if (outs)
    for (unsigned i = 0; i < outs->getNumOperands(); ++i) {
      bool present;
      auto *n = fcGate(cast<MDNode>(outs->getOperand(i)), 0, present); std::string kind = mdstr(n->getOperand(0));
      if (!present) continue;
      if (kind == "air.position" && vs) { X.writeAttr(field(i), 0, 0); X.prop({0, 3, 2}); }
      else if (kind == "air.vertex_output") { unsigned s = X.slotFor(mdstr(n->getOperand(1))); X.writeAttr(to32(field(i)), 0, s); X.prop({(int)s, 3, 2}); }
      else if (kind == "air.render_target") {
        Value *v = to32(field(i)); unsigned rt = mdint(n->getOperand(1)), index = mdint(n->getOperand(2));
        // dual-source blending: [[color(0), index(1)]] is the second source, which NVIDIA's SPH takes as render
        // target 1 (the driver's own NVuc of MetalTest's dualFrag writes RT0 and RT1, output mask 0xff)
        if (index > 1 || (index == 1 && rt != 0)) fail("metadata", "render target " + std::to_string(rt) + " index " + std::to_string(index) + ": only color(0) index(1) exists");
        // setColorAttachmentMap: the output goes to the attachment its logical index maps to (8: to none)
        if (!X.colorMapArg.empty()) {
          SmallVector<StringRef, 8> to; StringRef(X.colorMapArg).split(to, ',');
          unsigned phys = 8;
          if (to.size() != 8 || rt >= 8 || to[rt].getAsInteger(10, phys) || phys > 8) fail("stage", "--color-map takes 8 attachment indices, 8 for none");
          if (phys == 8) continue;
          if (index == 1 && phys != 0) fail("stage", "a dual-source output mapped away from color attachment 0");
          rt = phys;
        }
        rt += index;
        if (index == 1) X.dualSource = true;   // color(0) index(1): dual-source blending
        // NVIDIA's per-component render-target write: comp.f32 for float targets, comp.i32 for integer ones
        bool fl = v->getType()->getScalarType()->isFloatTy();
        auto f = X.decl(fl ? "llvm.nvvm.write.render.target.comp.f32" : "llvm.nvvm.write.render.target.comp.i32", B.getVoidTy(),
                        {X.i32(), B.getInt8Ty(), fl ? X.f32() : X.i32()});
        unsigned k = v->getType()->isVectorTy() ? cast<FixedVectorType>(v->getType())->getNumElements() : 1;
        for (unsigned c = 0; c < k; ++c) B.CreateCall(f, {B.getInt32(rt), B.getInt8(c), k > 1 ? B.CreateExtractElement(v, c) : v});
      } else if (kind == "air.clip_distance" && vs) {
        // a vertex function's clip distances: NVIDIA's lowering of gl_ClipDistance[N] in a vertex shader (CPU oracle
        // 17-dic, cv.vert) writes distance i with write.attribute.f32 at slot 8 + i, properties (8 + i, 5, 1), as
        // the mesh path above (pb35 cclip). Metal's member is a float, or an array or vector of up to 8 floats
        Value *v = field(i); Type *t = v->getType();
        unsigned k = t->isArrayTy() ? (unsigned)t->getArrayNumElements() : t->isVectorTy() ? cast<FixedVectorType>(t)->getNumElements() : 1;
        if (!k || k > 8) fail("metadata", "clip distance array size beyond 8");
        for (unsigned c = 0; c < k; ++c) {
          Value *e = t->isArrayTy() ? B.CreateExtractValue(v, c) : t->isVectorTy() ? B.CreateExtractElement(v, c) : v;
          if (!e->getType()->isFloatingPointTy()) fail("metadata", "clip distance that is not a float");
          X.writeAttr(to32(e), 0, 8 + c); X.prop({(int)(8 + c), 5, 1});
        }
      } else if (kind == "air.point_size" && vs) {
        X.writeAttr(to32(field(i)), 0, 6);
      } else if (kind == "air.render_target_array_index" && vs) {
        X.writeAttr(B.CreateZExtOrTrunc(field(i), X.i32()), 0, 4);
      } else if (kind == "air.viewport_array_index" && vs) {
        X.viewportIndex = true;
        X.writeAttr(B.CreateZExtOrTrunc(field(i), X.i32()), 0, 5);
      } else if (kind == "air.depth" && fs) {
        B.CreateCall(X.decl("llvm.nvvm.write.frag.depth", B.getVoidTy(), {X.f32()}), {to32(field(i))});
      } else if (kind == "air.sample_mask" && fs) {
        B.CreateCall(X.decl("llvm.nvvm.write.coverage", B.getVoidTy(), {X.i32()}), {to32(field(i))});
      } else if (kind == "air.stencil" && fs) {
        // stencil export: NVIDIA has none (no VK_EXT_shader_stencil_export on 620.70.06). As the reference driver and
        // Blender do where it is missing: the encoder draws once with reference 0 and push word kStencilPushWord 0,
        // then once per write-mask bit b with only b writable, reference b, the word b, and the fragment kept only
        // where (value & b) != 0 (metal/core nvg_render.c, NVG_STENCIL_PUSH_WORD)
        Value *w = X.pushWord(kStencilPushWord);
        Value *val = B.CreateZExtOrTrunc(field(i), X.i32());
        Value *drop = B.CreateAnd(B.CreateICmpNE(w, B.getInt32(0)), B.CreateICmpEQ(B.CreateAnd(val, w), B.getInt32(0)));
        // as NVIDIA lowers "if (c) discard;" (CPU oracle 15-dic, dc.frag): a branch to discard(true) + exit
        Function *fn = B.GetInsertBlock()->getParent();
        BasicBlock *kill = BasicBlock::Create(X.C, "stencil.drop", fn), *keep = BasicBlock::Create(X.C, "stencil.keep", fn);
        B.CreateCondBr(drop, kill, keep);
        B.SetInsertPoint(kill);
        B.CreateCall(X.decl("llvm.nvvm.discard.fragment", B.getVoidTy(), {B.getInt1Ty()}), {B.getTrue()});
        B.CreateCall(X.decl("llvm.nvvm.exit", B.getVoidTy(), {}));
        B.CreateUnreachable();
        B.SetInsertPoint(keep);
        X.stencilExport = true; X.usesDiscard = true;
      } else fail("metadata", "output not translated yet: " + kind);
    }
  else if (!air->getReturnType()->isVoidTy()) fail("metadata", "kernel with a return value");
  if (X.rog) B.CreateCall(X.decl("llvm.nvvm.end.psi", B.getVoidTy(), {}));
  B.CreateRetVoid();
}

}  // namespace a2n
