// Tile functions as compute kernels over the pass's colours (docs/reescritura/tile-function.md; interface in common.h).
// The kernel's implicit imageblock argument goes; each colour it touches comes in as a read_write texture instead.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 TheFormidable
#include "common.h"

namespace a2n {
namespace {

constexpr unsigned kColors = 8;
constexpr int kRatePerSample = 2;          // Metal's imageblock_data_rate::sample
constexpr unsigned kAccessReadWrite = 3;   // the last operand of AIR's texel reads and writes

struct Access {
  CallInst *call;
  bool store;
  unsigned color;
  // the operands after the stored value
  Value *coord() const { return call->getArgOperand(store + 1); }
  Value *sample() const { return call->getArgOperand(store + 3); }
  Type *texel() const { return store ? call->getArgOperand(0)->getType() : call->getType(); }
};

struct Kernel {
  MDNode *node = nullptr;   // its !air.kernel entry: function, outputs, arguments, ...
  Function *fn = nullptr;
  int implicit = -1;        // the position of the implicit imageblock among the arguments
  bool isExplicit = false;
};

std::vector<Kernel> kernelsOf(Module &M, const std::string &entry) {
  std::vector<Kernel> found;
  NamedMDNode *list = M.getNamedMetadata("air.kernel");
  if (!list) return found;
  for (MDNode *node : list->operands()) {
    if (node->getNumOperands() < 3) continue;
    auto *ref = dyn_cast_or_null<ValueAsMetadata>(node->getOperand(0).get());
    auto *args = dyn_cast_or_null<MDNode>(node->getOperand(2).get());
    auto *fn = ref ? dyn_cast<Function>(ref->getValue()->stripPointerCasts()) : nullptr;
    if (!fn || !args || fn->isDeclaration() || (!entry.empty() && fn->getName() != entry)) continue;
    Kernel k;
    k.node = node;
    k.fn = fn;
    for (const MDOperand &op : args->operands()) {
      auto *arg = dyn_cast<MDNode>(op.get());
      if (!arg || arg->getNumOperands() < 2 || mdstr(arg->getOperand(1)) != "air.imageblock") continue;
      if (has(arg, "implicit")) k.implicit = (int)mdint(arg->getOperand(0));
      else k.isExplicit = true;
    }
    found.push_back(k);
  }
  return found;
}

Access parseAccess(CallInst *call, bool store, unsigned samples) {
  const std::string name = call->getCalledFunction()->getName().str();
  if (call->arg_size() != 4u + store) fail("intrinsic", "operands of " + name);
  Access a{call, store, 0};
  auto *color = dyn_cast<ConstantInt>(call->getArgOperand(store));
  if (!color) fail("unsupported", "tile function: the colour attachment of an imageblock access is computed");
  if (color->getZExtValue() >= kColors) fail("unsupported", "tile function: colour " + Twine(color->getZExtValue()) + ", and a pass has " + Twine(kColors));
  a.color = (unsigned)color->getZExtValue();
  if (samples > 1) {
    auto *rate = dyn_cast<ConstantInt>(call->getArgOperand(store + 2));
    if (!rate || rate->getSExtValue() != kRatePerSample)
      fail("unsupported", "tile function: a multisampled imageblock access that is not per sample");
  }
  Type *elt = a.texel()->getScalarType();
  auto *vec = dyn_cast<FixedVectorType>(a.texel());
  if (!(elt->isHalfTy() || elt->isFloatTy()) || (vec && vec->getNumElements() > 4))
    fail("unsupported", "tile function: " + name + ": only half and float colours");
  auto *at = dyn_cast<FixedVectorType>(a.coord()->getType());
  if (!at || at->getNumElements() != 2 || !at->getElementType()->isIntegerTy()) fail("intrinsic", "coordinate of " + name);
  return a;
}

// v with `want` components: the first ones of a longer vector, or zeros after a shorter one's
Value *resize(IRBuilder<> &B, Value *v, Type *want) {
  if (v->getType() == want) return v;
  auto *from = dyn_cast<FixedVectorType>(v->getType()), *to = dyn_cast<FixedVectorType>(want);
  if (!to) return B.CreateExtractElement(v, uint64_t(0));
  Value *out = Constant::getNullValue(to);
  const unsigned n = std::min(from ? from->getNumElements() : 1, to->getNumElements());
  for (uint64_t i = 0; i < n; ++i) out = B.CreateInsertElement(out, from ? B.CreateExtractElement(v, i) : v, i);
  return out;
}

}  // namespace

void lowerTileFunction(Module &M, const std::string &entry, unsigned tw, unsigned th, unsigned samples, bool optional) {
  std::vector<Kernel> kernels = kernelsOf(M, entry);
  if (kernels.size() != 1 || kernels[0].implicit < 0) {
    if (optional) return;
    if (kernels.empty()) fail("stage", "tile function: no kernel " + entry);
    if (kernels.size() > 1) fail("stage", "the module has several kernels: pass --entry");
    if (kernels[0].isExplicit) fail("unsupported", "tile function with an explicit imageblock layout");
    fail("stage", "tile function: " + kernels[0].fn->getName() + " has no imageblock argument");
  }
  Function *old = kernels[0].fn;
  MDNode *node = kernels[0].node;
  const unsigned gone = (unsigned)kernels[0].implicit;
  if (kernels[0].isExplicit) fail("unsupported", "tile function with an explicit imageblock layout");
  if (gone >= old->arg_size()) fail("metadata", "tile function: the imageblock's argument index");
  if (!old->getArg(gone)->use_empty()) fail("unsupported", "tile function: the imageblock is used as an object");

  // what the function does with its imageblock; all of it is checked before anything changes
  std::vector<Access> accesses;
  std::vector<CallInst *> counts;
  Type *kinds[kColors] = {};
  for (Function &f : M) {
    const StringRef name = f.getName();
    if (!name.starts_with("air.") || !name.contains("imageblock") || f.use_empty()) continue;
    const bool load = name.starts_with("air.load.implicit_imageblock."), store = name.starts_with("air.store.implicit_imageblock.");
    const bool count = name.starts_with("air.get_imageblock_samples");
    if (!load && !store && !count) fail("unsupported", "tile function: " + name + " is not supported");
    for (User *u : f.users()) {
      auto *call = dyn_cast<CallInst>(u);
      if (!call || call->getCalledFunction() != &f) fail("unsupported", "tile function: " + name + " used other than in a call");
      if (call->getFunction() != old) fail("unsupported", "tile function: imageblock access from another function, " + call->getFunction()->getName());
      if (count) { counts.push_back(call); continue; }
      Access a = parseAccess(call, store, samples);
      Type *elt = a.texel()->getScalarType(), *&kind = kinds[a.color];
      if (kind && kind != elt) fail("unsupported", "tile function: colour " + Twine(a.color) + " is used both as half and as float");
      kind = elt;
      accesses.push_back(a);
    }
  }
  if (accesses.empty()) fail("unsupported", "tile function without any imageblock access");

  // the new signature: the arguments that stay, the textures, the threadgroup's position
  LLVMContext &C = M.getContext();
  Type *i32 = Type::getInt32Ty(C), *texture = PointerType::get(C, 1);
  auto *uint2 = FixedVectorType::get(i32, 2);
  std::vector<Type *> types;
  std::vector<AttributeSet> attrs;
  for (Argument &a : old->args())
    if (a.getArgNo() != gone) {
      types.push_back(a.getType());
      attrs.push_back(old->getAttributes().getParamAttrs(a.getArgNo()));
    }

  auto text = [&](const Twine &s) -> Metadata * { return MDString::get(C, s.str()); };
  auto number = [&](unsigned n) -> Metadata * { return ConstantAsMetadata::get(ConstantInt::get(i32, n)); };
  std::vector<Metadata *> described;
  for (const MDOperand &op : cast<MDNode>(node->getOperand(2))->operands()) {
    auto *arg = dyn_cast<MDNode>(op.get());
    if (!arg || !arg->getNumOperands() || !isInt(arg->getOperand(0))) { described.push_back(op.get()); continue; }
    const unsigned index = (unsigned)mdint(arg->getOperand(0));
    if (index == gone) continue;
    if (index > gone) {
      SmallVector<Metadata *, 16> fields(arg->op_begin(), arg->op_end());
      fields[0] = number(index - 1);
      arg = MDNode::get(C, fields);
    }
    described.push_back(arg);
  }
  unsigned textureArg[kColors] = {};
  for (unsigned c = 0; c < kColors; ++c) {
    if (!kinds[c]) continue;
    textureArg[c] = (unsigned)types.size();
    const std::string type = (samples > 1 ? std::string("texture2d_ms<") : std::string("texture2d<")) + (kinds[c]->isHalfTy() ? "half" : "float") + ", read_write>";
    described.push_back(MDNode::get(C, {number(textureArg[c]), text("air.texture"), text("air.location_index"), number(kTileTextureBase + c), number(1),
                                        text("air.read_write"), text("air.arg_type_name"), text(type), text("air.arg_name"), text("tile_color" + Twine(c))}));
    types.push_back(texture);
  }
  const unsigned groupArg = (unsigned)types.size();
  described.push_back(MDNode::get(C, {number(groupArg), text("air.threadgroup_position_in_grid"), text("air.arg_type_name"), text("uint2"),
                                      text("air.arg_name"), text("tile_position")}));
  types.push_back(uint2);

  // the same body under the new signature
  Function *fn = Function::Create(FunctionType::get(old->getReturnType(), types, false), old->getLinkage(), old->getAddressSpace(), "", &M);
  fn->copyAttributesFrom(old);
  fn->setAttributes(AttributeList::get(C, old->getAttributes().getFnAttrs(), old->getAttributes().getRetAttrs(), attrs));
  fn->takeName(old);
  fn->splice(fn->begin(), old);
  for (Argument &a : old->args())
    if (a.getArgNo() != gone) {
      Argument *now = fn->getArg(a.getArgNo() - (a.getArgNo() > gone));
      a.replaceAllUsesWith(now);
      now->takeName(&a);
    }
  old->replaceAllUsesWith(fn);   // its metadata too
  old->eraseFromParent();
  node->replaceOperandWith(2, MDNode::get(C, described));

  IRBuilder<> B(&*fn->getEntryBlock().getFirstNonPHIOrDbgOrAlloca());
  Value *corner = B.CreateMul(fn->getArg(groupArg), ConstantVector::get({B.getInt32(tw), B.getInt32(th)}), "tile.corner");
  std::set<Function *> callees;
  for (const Access &a : accesses) {
    B.SetInsertPoint(a.call);
    callees.insert(a.call->getCalledFunction());
    auto *four = FixedVectorType::get(kinds[a.color], 4);
    const std::string form = std::string(samples > 1 ? "_texture_2d_ms.v4" : "_texture_2d.v4") + (kinds[a.color]->isHalfTy() ? "f16" : "f32");
    SmallVector<Value *, 6> args = {fn->getArg(textureArg[a.color]), B.CreateAdd(corner, B.CreateZExtOrTrunc(a.coord(), uint2), "tile.pixel")};
    if (samples > 1) args.push_back(B.CreateZExtOrTrunc(a.sample(), i32));
    if (a.store) args.push_back(resize(B, a.call->getArgOperand(0), four));
    if (a.store || samples == 1) args.push_back(B.getInt32(0));   // level
    args.push_back(B.getInt32(kAccessReadWrite));
    SmallVector<Type *, 6> argTypes;
    for (Value *v : args) argTypes.push_back(v->getType());
    Type *result = a.store ? B.getVoidTy() : (Type *)StructType::get(C, {four, B.getInt8Ty()});
    CallInst *texel = B.CreateCall(M.getOrInsertFunction("air." + std::string(a.store ? "write" : "read") + form, FunctionType::get(result, argTypes, false)), args);
    if (!a.store) a.call->replaceAllUsesWith(resize(B, B.CreateExtractValue(texel, 0), a.texel()));
    a.call->eraseFromParent();
  }
  for (CallInst *call : counts) {
    callees.insert(call->getCalledFunction());
    call->replaceAllUsesWith(ConstantInt::get(call->getType(), samples));
    call->eraseFromParent();
  }
  for (Function *f : callees) f->eraseFromParent();
}

}  // namespace a2n
