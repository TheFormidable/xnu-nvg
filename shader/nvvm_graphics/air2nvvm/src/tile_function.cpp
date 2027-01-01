// --tile: an implicit-imageblock tile function as a compute kernel.
// Adapted from the driver of reference (translator/src/native/tile_imageblock.rs, commit 9b26f25) onto LLVM IR:
//   NullMoth NVIDIA driver for macOS
//   Copyright (c) 2026 NullMoth Systems.
//   SPDX-License-Identifier: GPL-3.0-only
// To be replaced from docs/reescritura/tile-function.md (docs/PROCEDENCIA.md, category C).
#include "common.h"

namespace a2n {

void lowerTileFunction(Module &M, const std::string &entry, unsigned tw, unsigned th, unsigned samples, bool optional) {
  LLVMContext &C = M.getContext();
  NamedMDNode *nm = M.getNamedMetadata("air.kernel");
  unsigned ei = 0; MDNode *desc = nullptr; Function *F = nullptr;
  for (unsigned i = 0; nm && i < nm->getNumOperands(); ++i) {
    MDNode *d = nm->getOperand(i);
    auto *vm = d->getNumOperands() > 2 ? dyn_cast_or_null<ValueAsMetadata>(d->getOperand(0)) : nullptr;
    auto *f = vm ? dyn_cast<Function>(vm->getValue()) : nullptr;
    if (!f || (!entry.empty() && f->getName() != entry)) continue;
    if (F && optional) return;
    if (F) fail("stage", "the module has several entries: pass --entry");
    ei = i; desc = d; F = f;
  }
  if (!F && optional) return;
  if (!F) fail("stage", "--tile: no tile (kernel) entry " + entry);
  auto *list = cast<MDNode>(desc->getOperand(2));
  int ib = -1;
  for (const MDOperand &op : list->operands()) {
    auto *n = cast<MDNode>(op);
    if (!has(n, "air.imageblock")) continue;
    if (!has(n, "implicit")) {
      // a kernel's explicit imageblock is threadgroup memory (imageblock.cpp), not a tile function's attachments
      if (optional) return;
      fail("unsupported", "tile function: explicit-layout imageblocks are not carried");
    }
    ib = (int)mdint(n->getOperand(0));
  }
  if (ib < 0 && optional) return;
  if (ib < 0 || (unsigned)ib >= F->arg_size()) fail("unsupported", "tile function without an implicit imageblock argument");
  for (Function &g : M)
    if (!g.use_empty() && (g.getName().starts_with("air.get_imageblock_width") || g.getName().starts_with("air.get_imageblock_height") ||
                           g.getName().contains("imageblock_data") || g.getName().contains("explicit_imageblock") || g.getName().contains("threadgroup_imageblock")))
      fail("unsupported", "tile function uses " + g.getName() + ", which is not carried (only implicit-layout imageblocks)");

  // the accesses, and the type each attachment is read or written as
  std::vector<CallInst *> calls; std::map<unsigned, bool> atts;  // attachment -> half
  for (Function &g : M) {
    StringRef name = g.getName();
    const bool load = name.starts_with("air.load.implicit_imageblock."), store = name.starts_with("air.store.implicit_imageblock.");
    if (!load && !store) continue;
    for (User *u : g.users()) {
      auto *ci = dyn_cast<CallInst>(u);
      if (!ci || ci->getFunction() != F) fail("unsupported", "tile function: imageblock access outside the tile function's own body");
      Type *t = load ? ci->getType() : ci->getArgOperand(0)->getType();
      if (!t->getScalarType()->isHalfTy() && !t->getScalarType()->isFloatTy())
        fail("unsupported", "tile function: only half and float attachments are carried (" + name + ")");
      auto *a = dyn_cast<ConstantInt>(ci->getArgOperand(load ? 0 : 1));
      if (!a) fail("unsupported", "tile function: imageblock access with a computed attachment index");
      if (a->getZExtValue() >= 8) fail("unsupported", "tile function: a render pass has at most 8 colour attachments");
      auto *rate = dyn_cast<ConstantInt>(ci->getArgOperand(load ? 2 : 3));
      if (samples > 1 && (!rate || rate->getZExtValue() != 2))
        fail("unsupported", "tile function: a multisampled attachment is accessed per sample only (imageblock_data_rate::sample)");
      const bool half = t->getScalarType()->isHalfTy();
      auto [it, fresh] = atts.insert({(unsigned)a->getZExtValue(), half});
      if (!fresh && it->second != half) fail("unsupported", "tile function: one attachment accessed as both half and float");
      calls.push_back(ci);
    }
  }
  if (calls.empty()) fail("unsupported", "tile function has no implicit imageblock access");

  // the same function without the imageblock, with the attachment textures and the tile's index appended
  Type *i32 = Type::getInt32Ty(C), *v2 = FixedVectorType::get(i32, 2);
  std::vector<Type *> params; AttributeList old = F->getAttributes(); std::vector<AttributeSet> attrs;
  for (unsigned i = 0; i < F->arg_size(); ++i)
    if ((int)i != ib) { params.push_back(F->getArg(i)->getType()); attrs.push_back(old.getParamAttrs(i)); }
  const unsigned base = params.size();
  for (size_t k = 0; k < atts.size(); ++k) params.push_back(PointerType::get(C, 1));
  params.push_back(v2);
  attrs.resize(params.size());
  if (!F->getArg(ib)->use_empty()) fail("unsupported", "tile function uses the imageblock object itself");
  Function *N = Function::Create(FunctionType::get(F->getReturnType(), params, false), F->getLinkage(), F->getAddressSpace());
  M.getFunctionList().insert(F->getIterator(), N);
  N->takeName(F);
  N->setAttributes(AttributeList::get(C, old.getFnAttrs(), old.getRetAttrs(), attrs));
  N->splice(N->begin(), F);
  for (unsigned i = 0, j = 0; i < F->arg_size(); ++i)
    if ((int)i != ib) { N->getArg(j)->takeName(F->getArg(i)); F->getArg(i)->replaceAllUsesWith(N->getArg(j++)); }
  std::map<unsigned, Value *> tex; unsigned slot = base;
  for (auto &[a, half] : atts) tex[a] = N->getArg(slot++);
  Value *tg = N->getArg(slot);

  for (CallInst *ci : calls) {
    IRBuilder<> B(ci);
    const bool load = ci->getCalledFunction()->getName().starts_with("air.load.");
    const unsigned a = (unsigned)cast<ConstantInt>(ci->getArgOperand(load ? 0 : 1))->getZExtValue();
    Type *et = atts[a] ? Type::getHalfTy(C) : Type::getFloatTy(C), *t4 = FixedVectorType::get(et, 4);
    const std::string sfx = std::string(samples > 1 ? "_ms" : "") + (atts[a] ? ".v4f16" : ".v4f32");
    Value *coord = ci->getArgOperand(load ? 1 : 2);
    Value *smp = samples > 1 ? B.CreateZExtOrTrunc(ci->getArgOperand(load ? 3 : 4), i32) : nullptr;
    Value *p = B.CreateAdd(B.CreateMul(tg, ConstantVector::get({B.getInt32(tw), B.getInt32(th)})), B.CreateZExtOrTrunc(coord, v2));
    auto emit = [&](const std::string &fn, Type *ret, std::vector<Value *> args) {
      std::vector<Type *> ts; for (Value *v : args) ts.push_back(v->getType());
      return B.CreateCall(M.getOrInsertFunction(fn, FunctionType::get(ret, ts, false)), args);
    };
    if (load) {
      std::vector<Value *> args{tex[a], p, smp ? smp : B.getInt32(0), B.getInt32(1)};  // sample or lod, access::read
      Value *r = B.CreateExtractValue(emit("air.read_texture_2d" + sfx, StructType::get(C, {t4, B.getInt8Ty()}), args), 0);
      if (auto *vt = dyn_cast<FixedVectorType>(ci->getType())) {
        if (vt->getNumElements() != 4) {
          std::vector<int> m; for (unsigned i = 0; i < vt->getNumElements(); ++i) m.push_back(i);
          r = B.CreateShuffleVector(r, m);
        }
      } else r = B.CreateExtractElement(r, (uint64_t)0);
      ci->replaceAllUsesWith(r);
    } else {
      Value *v = ci->getArgOperand(0), *v4 = v;
      if (auto *vt = dyn_cast<FixedVectorType>(v->getType())) {
        if (vt->getNumElements() != 4) {
          std::vector<int> m; for (unsigned i = 0; i < 4; ++i) m.push_back(i < vt->getNumElements() ? i : vt->getNumElements());
          v4 = B.CreateShuffleVector(v, Constant::getNullValue(vt), m);
        }
      } else v4 = B.CreateInsertElement(Constant::getNullValue(t4), v, (uint64_t)0);
      std::vector<Value *> args{tex[a], p};
      if (smp) args.push_back(smp);
      args.insert(args.end(), {v4, B.getInt32(0), B.getInt32(3)});  // texel, lod, access::read_write
      emit("air.write_texture_2d" + sfx, B.getVoidTy(), args);
    }
    ci->eraseFromParent();
  }
  if (Function *g = M.getFunction("air.get_imageblock_samples")) {
    std::vector<User *> users(g->user_begin(), g->user_end());
    for (User *u : users)
      if (auto *ci = dyn_cast<CallInst>(u)) { ci->replaceAllUsesWith(ConstantInt::get(ci->getType(), samples)); ci->eraseFromParent(); }
  }

  // the argument list: the imageblock's node goes, the later ones move down, ours follow
  auto num = [&](unsigned v) -> Metadata * { return ConstantAsMetadata::get(ConstantInt::get(i32, v)); };
  auto str = [&](StringRef v) -> Metadata * { return MDString::get(C, v); };
  std::vector<Metadata *> nodes;
  for (const MDOperand &op : list->operands()) {
    auto *n = cast<MDNode>(op);
    const int at = (int)mdint(n->getOperand(0));
    if (at == ib) continue;
    std::vector<Metadata *> f(n->op_begin(), n->op_end());
    if (at > ib) f[0] = num(at - 1);
    nodes.push_back(MDNode::get(C, f));
  }
  unsigned at = base;
  for (auto &[a, half] : atts) {
    const std::string type = std::string(samples > 1 ? "texture2d_ms<" : "texture2d<") + (half ? "half" : "float") + ", read_write>";
    nodes.push_back(MDNode::get(C, {num(at++), str("air.texture"), str("air.location_index"), num(kTileTextureBase + a), num(1), str("air.read_write"),
                                    str("air.arg_type_name"), str(type), str("air.arg_name"), str("tile_attachment" + std::to_string(a))}));
  }
  nodes.push_back(MDNode::get(C, {num(at), str("air.threadgroup_position_in_grid"), str("air.arg_type_name"), str("uint2"), str("air.arg_name"), str("tile_index")}));
  std::vector<Metadata *> d(desc->op_begin(), desc->op_end());
  d[0] = ValueAsMetadata::get(N); d[2] = MDNode::get(C, nodes);
  nm->setOperand(ei, MDNode::get(C, d));
  F->replaceAllUsesWith(N);
  F->eraseFromParent();
}

}  // namespace a2n
