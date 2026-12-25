// main_4 and the AIR arguments as NVVM reads.
#include "translation.h"

namespace a2n {

void Translation::emitEntry() {
  // ---- main_4 ----
  entry = Function::Create(FunctionType::get(Type::getVoidTy(C), false), GlobalValue::ExternalLinkage, "main_4", M);
  entry->addFnAttr(Attribute::NoInline);
  X.entry = entry;
  X.B.SetInsertPoint(BasicBlock::Create(C, "entry", entry));
      args.assign(air->arg_size(), nullptr);
  kernel = X.stage == "kernel", vs = X.stage == "vertex", fs = X.stage == "fragment", ms = X.stage == "mesh",
    os = X.stage == "object", mo = ms || os;
    // raster order groups: NVIDIA's fragment shader interlock (CPU oracle 15-dic, il.frag: begin.psi at the start,
  // end.psi after the last access and before the return, fsiMode NVFSIPixelInterlockOrdered); one group for the
  // whole fragment, which orders every access of a ROG resource as Metal requires (more than that, never less)
  if (X.stage == "fragment")
    for (const MDOperand &op : ins->operands())
      if (has(cast<MDNode>(op), "air.raster_order_group")) X.rog = true;
  if (X.rog) B.CreateCall(X.decl("llvm.nvvm.begin.psi", B.getVoidTy(), {}));
  // the first texture slot no direct texture argument of the function takes: where [[color(n)]] fetch copies are bound
  for (const MDOperand &op : ins->operands()) {
    auto *n = cast<MDNode>(op);
    if (mdstr(n->getOperand(1)) != "air.texture") continue;
    int64_t loc = after(n, "air.location_index", -1), count = 1;
    for (unsigned i = 0; i + 2 < n->getNumOperands(); ++i)
      if (mdstr(n->getOperand(i)) == "air.location_index") intValue(n->getOperand(i + 2), count);
    if (loc >= 0) X.fetchBase = std::max<unsigned>(X.fetchBase, (unsigned)(loc + std::max<int64_t>(count, 1)));
  }
  for (const MDOperand &op : ins->operands()) {
    bool present;
    auto *n = fcGate(cast<MDNode>(op), 1, present);
    unsigned idx = mdint(n->getOperand(0)); std::string kind = mdstr(n->getOperand(1));
    Type *ty = air->getArg(idx)->getType();
    if (!present) { args[idx] = Constant::getNullValue(ty); continue; }  // disabled: what reads it is folded away under the same constant
    args[idx] = argument(n, idx, kind, ty);
}
  for (unsigned i = 0; i < args.size(); ++i) if (!args[i]) fail("metadata", "AIR argument without input metadata: #" + Twine(i));
}

// the value one AIR argument becomes in main_4
Value *Translation::argument(MDNode *n, unsigned idx, const std::string &kind, Type *ty) {
  for (auto family : {&Translation::resourceArg, &Translation::computeArg, &Translation::meshArg, &Translation::vertexArg,
                      &Translation::fragmentArg, &Translation::patchArg})
    if (Value *v = (this->*family)(n, kind, ty)) return v;
  if (kernel && kind == "air.stage_in") return X.stageIn(n, ty);
  if (kind == "air.stage_in" || kind == "air.patch_input")
    fail("metadata", "stage_in of a kernel or patch input");
  if (kernel && kind == "air.imageblock") {
    // an explicit imageblock: its cells are threadgroup memory (lowerImageblocks, imageblock.cpp); the object itself
    // carries nothing a kernel reads
    for (unsigned i = 1; i < n->getNumOperands(); ++i)
      if (auto *s = dyn_cast<MDString>(n->getOperand(i)); s && s->getString() == "explicit") return PoisonValue::get(ty);
  }
  if (StringRef(kind).contains("imageblock"))
    // Tile memory: no RTX 5050 equivalent and only Apple GPU families have it (2508c38b:docs/historico/diseno/11-astc-sparse-tile.md).
    fail("unsupported", "argument kind " + kind + ": imageblocks need tile memory (MTLGPUFamilyApple4+), which this GPU does not have");
  fail("metadata", "argument kind not translated yet: " + kind);
}

}  // namespace a2n
