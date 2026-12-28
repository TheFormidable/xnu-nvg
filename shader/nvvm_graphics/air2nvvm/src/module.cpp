#include "common.h"

namespace a2n {

// ---- texture type from air.arg_type_name ("texture2d<float, sample>", "depth2d_array<float>", ...) ----
TexInfo parseTexType(const std::string &tn) {
  TexInfo t;
  std::string base = tn.substr(0, tn.find('<'));
  std::string args = tn.find('<') == std::string::npos ? "" : tn.substr(tn.find('<') + 1);
  if (StringRef(base).starts_with("depth")) { t.depth = true; base = "texture" + base.substr(5); }
  static const auto &dims = *new const std::map<std::string, std::string>{
      {"texture1d", "1d"}, {"texture1d_array", "1darray"}, {"texture2d", "2d"}, {"texture2d_array", "2darray"},
      {"texture3d", "3d"}, {"texturecube", "cube"}, {"texturecube_array", "cubearray"}, {"texture2d_ms", "2dms"},
      {"texture2d_ms_array", "2dmsarray"}, {"texture_buffer", "buffer"}};
  // texture buffers are spelled texture_buffer<T> in Metal source, but the runtime compiler of macOS 15 names the
  // argument texturebuffer_1d<T> (MoltenVK's texel buffers, Minecraft 26.4 terrain, K1 14-dic): the same resource
  if (base == "texturebuffer_1d" || base == "texture_buffer_1d" || base == "texturebuffer") base = "texture_buffer";
  auto it = dims.find(base);
  if (it == dims.end()) fail("resource", "texture type " + tn);
  t.dim = it->second;
  StringRef a(args);
  t.comp = a.starts_with("uint") || a.starts_with("ushort") ? "u" : a.starts_with("int") || a.starts_with("short") ? "i" : "f";
  t.storage = a.contains("write");  // write or read_write
  return t;
}

unsigned dimCode(const std::string &d) {  // NVIDIA's texture/surface dimension field (measured)
  static const auto &m = *new const std::map<std::string, unsigned>{{"1d", 0}, {"1darray", 1}, {"buffer", 2}, {"2d", 3}, {"2dms", 3},
                                                     {"2darray", 4}, {"2dmsarray", 4}, {"3d", 5}, {"cube", 7}, {"cubearray", 8}};
  return m.at(d);
}

unsigned spatial(const std::string &d) {
  return d == "1d" || d == "1darray" || d == "buffer" ? 1 : d == "3d" || d == "cube" || d == "cubearray" ? 3 : 2;
}

bool isArray(const std::string &d) { return StringRef(d).ends_with("array"); }

std::unique_ptr<Module> loadModule(const std::string &path, const std::string &entry, LLVMContext &C, const Io *io) {
  ErrorOr<std::unique_ptr<MemoryBuffer>> buf = io ? ErrorOr<std::unique_ptr<MemoryBuffer>>(MemoryBuffer::getMemBufferCopy(StringRef(io->data, io->len), path))
                                                  : MemoryBuffer::getFile(path);
  if (!buf) fail("stage", "cannot read " + path);
  StringRef data = (*buf)->getBuffer();
  auto defines = [&](Module &m) { return entry.empty() || (m.getFunction(entry) && !m.getFunction(entry)->isDeclaration()); };
  if (data.starts_with("MTLB")) {
    // a metallib: every function's module is a wrapped bitcode file (0x0B17C0DE, version, offset, size, cputype)
    for (size_t at = 0; (at = data.find(StringRef("\xde\xc0\x17\x0b", 4), at)) != StringRef::npos; at += 4) {
      if (at + 20 > data.size()) break;
      uint32_t off = support::endian::read32le(data.data() + at + 8), size = support::endian::read32le(data.data() + at + 12);
      if (at + off + size > data.size()) continue;
      auto mb = MemoryBuffer::getMemBuffer(data.substr(at, off + size), path, false);
      auto m = parseBitcodeFile(mb->getMemBufferRef(), C);
      if (!m) { consumeError(m.takeError()); continue; }
      if (defines(**m)) { StripDebugInfo(**m); return std::move(*m); }
    }
    fail("stage", "no module in the metallib defines " + (entry.empty() ? std::string("an entry") : entry));
  }
  SMDiagnostic err;
  std::unique_ptr<Module> M = parseIR((*buf)->getMemBufferRef(), err, C);
  if (!M) { std::string s; raw_string_ostream os(s); err.print("air2nvvm", os); fail("stage", os.str()); }
  // debug information (a .metallib built with -g / -gline-tables-only): nothing NVIDIA's compiler takes, and the
  // translation drops the named metadata it hangs from (llvm.dbg.cu), so it goes whole, first
  StripDebugInfo(*M);
  return M;
}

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
// ---- linked functions (air2nvvm_link): MTLLinkedFunctions' functions / privateFunctions resolved into the entry's module ----
// Apple's dynamic-library tables (a module compiled against MTLDynamicLibrary: air.dyld_lib_table, air.dyld_str_table
// with the libraries' install names, air.dyld_flat_table with the imported functions). Only Apple's loader reads them:
// here the imports are linked in statically (air2nvvm_link with the libraries' functions), so the tables go. An import
// still undeclared is named with its library's install name (the caller forgot preloadedLibraries).
void dropDyldTables(Module &M) {
  std::string libs;
  if (GlobalVariable *s = M.getGlobalVariable("air.dyld_str_table", true))
    if (auto *cda = dyn_cast_or_null<ConstantDataArray>(s->hasInitializer() ? s->getInitializer() : nullptr)) {
      StringRef r = cda->getRawDataValues();
      SmallVector<StringRef, 4> ts; r.split(ts, '\0', -1, false);
      for (StringRef t : ts) libs += (libs.empty() ? "" : ", ") + t.str();
    }
  if (GlobalVariable *ft = M.getGlobalVariable("air.dyld_flat_table", true)) {
    if (ft->hasInitializer())
      if (auto *a = dyn_cast<ConstantArray>(ft->getInitializer()))
        for (Value *op : a->operands())
          if (auto *f = dyn_cast<Function>(op->stripPointerCasts()))
            if (f->isDeclaration())
              fail("link", "function " + f->getName().str() + " of a dynamic library (" + libs +
                           ") is not defined: the library is not among the pipeline's preloaded libraries");
  }
  for (GlobalVariable &g : make_early_inc_range(M.globals()))
    if (g.hasSection() && g.getSection().starts_with("air.dyld_")) {
      g.replaceAllUsesWith(PoisonValue::get(g.getType())); g.eraseFromParent();
    }
}

}  // namespace a2n

using namespace a2n;
extern "C" int air2nvvm_link(const void *air, size_t air_len, const char *entry, const void *const *mods, const size_t *lens,
                             const char *const *names, int n, uint8_t **out, size_t *out_len, char **error) {
  llvmErrorsRefuse();
  if (out) *out = nullptr;
  if (out_len) *out_len = 0;
  if (error) *error = nullptr;
  if (!air || !air_len || !entry || n < 0 || (n && (!mods || !lens)) || !out || !out_len) return AIR2NVVM_BAD_ARGS;
  std::string err;
  try {
    LLVMContext C;
    Io io; io.data = (const char *)air; io.len = air_len;
    std::unique_ptr<Module> M = loadModule("air", entry, C, &io);
    std::vector<std::string> visNames;   // the linked visible functions, in the order of mods: a table entry's id is 1 + its position
    struct Isect { std::string fn, kind; int id; MDNode *outs, *ins; };
    std::vector<Isect> isects;           // the linked intersection functions (M36): id = 1 + the position of their module
    for (int i = 0; i < n; ++i) {
      Io li; li.data = (const char *)mods[i]; li.len = lens[i];
      std::unique_ptr<Module> L = loadModule("linked", "", C, &li);
      // a specialised visible function is called by its specializedName (RenderBox: IconRendering's clampToEdges_v1 and
      // its own distanceGradient_v1 as "custom_fn"): its definition takes that name before anything looks for it
      if (names && names[i] && *names[i])
        if (NamedMDNode *nv = L->getNamedMetadata("air.visible"); nv && nv->getNumOperands() == 1 && nv->getOperand(0)->getNumOperands())
          if (auto *vm = dyn_cast_or_null<ValueAsMetadata>(nv->getOperand(0)->getOperand(0).get()))
            if (auto *vf = dyn_cast<Function>(vm->getValue()->stripPointerCasts()); vf && !vf->isDeclaration() && vf->getName() != names[i]) {
              if (L->getNamedValue(names[i])) fail("link", "linked function " + std::to_string(i) + ": " + names[i] + " is taken in its module");
              vf->setName(names[i]);
            }
      // a visible function (M5) is reached through a visible function table, never by name: declared here, so the
      // linker (only what is needed) brings its definition in for the table's switch (--visible)
      if (NamedMDNode *nv = L->getNamedMetadata("air.visible"))
        for (MDNode *vn : nv->operands())
          if (vn->getNumOperands())
            if (auto *vm = dyn_cast_or_null<ValueAsMetadata>(vn->getOperand(0).get()))
              if (auto *vf = dyn_cast<Function>(vm->getValue()->stripPointerCasts()); vf && !vf->isDeclaration()) {
                if (std::find(visNames.begin(), visNames.end(), vf->getName().str()) == visNames.end()) visNames.push_back(vf->getName().str());
                if (!M->getFunction(vf->getName())) M->getOrInsertFunction(vf->getName(), vf->getFunctionType());
              }
      if (NamedMDNode *ni = L->getNamedMetadata("air.intersection"))
        for (MDNode *in : ni->operands()) {
          auto *vm = in->getNumOperands() >= 4 ? dyn_cast_or_null<ValueAsMetadata>(in->getOperand(0).get()) : nullptr;
          auto *vf = vm ? dyn_cast<Function>(vm->getValue()->stripPointerCasts()) : nullptr;
          if (!vf || vf->isDeclaration()) continue;
          isects.push_back({vf->getName().str(), mdstr(in->getOperand(3)), i + 1, dyn_cast<MDNode>(in->getOperand(1)), dyn_cast<MDNode>(in->getOperand(2))});
          if (!M->getFunction(vf->getName())) M->getOrInsertFunction(vf->getName(), vf->getFunctionType());
        }
      // a linked function is called, not an entry of its own: its stage metadata stays behind
      for (const char *st : {"air.kernel", "air.vertex", "air.fragment", "air.mesh", "air.object", "air.intersection", "air.visible"})
        if (NamedMDNode *nm = L->getNamedMetadata(st)) L->eraseNamedMetadata(nm);
      /* its "keep these" lists too: linked in, they would name functions LinkOnlyNeeded leaves behind (internal ones
       * become declarations the verifier refuses; Apple's stitching libraries list such functions) */
      for (const char *keep : {"llvm.used", "llvm.compiler.used"})
        if (GlobalVariable *g = L->getNamedGlobal(keep)) g->eraseFromParent();
      L->setDataLayout(M->getDataLayout()); L->setTargetTriple(M->getTargetTriple());
      if (Linker::linkModules(*M, std::move(L), Linker::LinkOnlyNeeded)) fail("link", "linked function " + std::to_string(i) + ": link failed");
    }
    dropDyldTables(*M);
    // the visible function tables' ids (M5): the linked visible functions in the order they were given (the pipeline's
    // linkedFunctions), as !air.visible, which the translation numbers when no --visible names them
    if (!visNames.empty()) {
      NamedMDNode *nv = M->getOrInsertNamedMetadata("air.visible");
      nv->clearOperands();
      for (const std::string &nm : visNames)
        if (Function *vf = M->getFunction(nm); vf && !vf->isDeclaration()) nv->addOperand(MDNode::get(C, {ValueAsMetadata::get(vf)}));
    }
    if (!isects.empty()) {
      NamedMDNode *nv = M->getOrInsertNamedMetadata("nvg.isect");
      nv->clearOperands();
      for (const Isect &e : isects)
        if (Function *vf = M->getFunction(e.fn); vf && !vf->isDeclaration())
          nv->addOperand(MDNode::get(C, {ValueAsMetadata::get(vf), ConstantAsMetadata::get(ConstantInt::get(Type::getInt32Ty(C), e.id)),
                                         MDString::get(C, e.kind), e.outs, e.ins}));
    }
    std::string bc; { raw_string_ostream bs(bc); WriteBitcodeToFile(*M, bs); }
    *out = (uint8_t *)dupBytes(bc); *out_len = bc.size();
    if (!*out) return AIR2NVVM_NO_MEMORY;
    return AIR2NVVM_OK;
  } catch (Fail &f) { err = "[" + f.cat + "] " + f.msg; }
  catch (std::exception &e) { err = e.what(); }
  if (error) *error = dupBytes(err);
  return AIR2NVVM_REFUSED;
}
