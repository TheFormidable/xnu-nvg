#include "lower.h"
#include "glvc.h"

namespace a2n {

// The translation, for the command (io NULL: files) and the library (io: the AIR in memory, every output in memory;
// argv[1..] the command's options without the input, -o, --glvc or --reflect paths). Each call has its own context.
// C-024: corrupt AIR must come back as a refusal (NVGMetal: nil + NSError), never end the process. LLVM's bitcode reader
// reports some malformed records through report_bad_alloc_error (a SmallVector grown to an absurd index: a flipped
// attribute-group id, test_corrupt) or report_fatal_error, which abort / exit by default; both handlers throw the
// translation's refusal instead. LLVM is built with unwind tables, so the exception crosses its frames; what they
// held is released with the call's own LLVMContext.
void llvmErrorsRefuse() {
  static std::once_flag once;
  std::call_once(once, [] {
    install_bad_alloc_error_handler([](void *, const char *why, bool) { fail("stage", std::string("corrupt AIR (LLVM: ") + (why ? why : "allocation failed") + ")"); });
    install_fatal_error_handler([](void *, const char *why, bool) { fail("stage", std::string("corrupt AIR (LLVM: ") + (why ? why : "fatal error") + ")"); });
  });
}

int run(int argc, const char *const *argv, Io *io) {
  llvmErrorsRefuse();
  std::unique_ptr<LLVMContext> ownC = std::make_unique<LLVMContext>();
  bool linkAuto = false;
  std::string in, out = "-", entryName, reflectPath; bool classify = false, fcDefault = false, texHeap = false, heapRaw = false, metalMath = true; std::set<std::string> mathKeep; int setOverride = -1, tablePush = -1; unsigned staticSmpBase = kStaticSmpBase; bool slotMirror = false;
  std::set<unsigned> fcDefaulted;  // constants --fc-default compiled as 0: not "defined" for is_function_constant_defined
  std::map<std::string, std::string> opt;
  Ctx *Xp = nullptr;
  std::string stageForJson;
  try {
    std::string linkArg, localArg, tgArg, fcArg, buffersArg, ssboArg, visibleArg, stageInArg, tileArg; unsigned amplification = 1, samples = 1;
    bool infoLocal = false;
    std::string glvcPath; glvcw::Opts glvcOpts;
    uint32_t outputMask = 0xffffffffu;  // --output-mask: the pipeline's fragmentOutputMask, for the fragment twin
    for (int i = 1; i < argc; ++i) {
      std::string a = argv[i];
      auto next = [&]() -> std::string { if (i + 1 >= argc) fail("stage", "missing value for " + a); return argv[++i]; };
      if (a == "-o") out = next();
      else if (a == "--link") linkArg = next();
      else if (a == "--link-auto") linkAuto = true;
      else if (a == "--entry") entryName = next();
      else if (a == "--local-size") localArg = next();
      else if (a == "--info-local") infoLocal = true;   // reflection only (nvg_shader_function_info): a mesh/object size of 1,1,1
      else if (a == "--tg-len") tgArg = next();
      else if (a == "--fc") fcArg = next();
      else if (a == "--stage-in") stageInArg = next();   // a:loc:fmt:off:buf,... l:buf:stride:step:rate,... i:buf:type (space or ; separated)
      else if (a == "--reflect") reflectPath = next();
      else if (a == "--glvc") glvcPath = next();
      else if (a == "--templates") glvcOpts.templates = next();
      else if (a == "--dp-templates") glvcOpts.dpTemplates = next();
      else if (a == "--opt") glvcOpts.opt = next();
      else if (a == "--tess") glvcOpts.tess = next();
      else if (a == "--no-smem-spill") glvcOpts.noSmemSpill = true;
      else if (a == "--set") setOverride = std::stoi(next());
      else if (a == "--table-push") tablePush = std::stoi(next());
      else if (a == "--slot-mirror") slotMirror = true;
      else if (a == "--classify") classify = true;
      else if (a == "--fc-default") fcDefault = true;
      else if (a == "--amplification") amplification = std::stoul(next());
      else if (a == "--tile") tileArg = next();
      else if (a == "--samples") { samples = std::stoul(next()); if (!samples) samples = 1; }
      else if (a == "--output-mask") outputMask = (uint32_t)std::stoul(next(), nullptr, 0);
      else if (a == "--buffers") { std::string v = next(); if (v != "ssbo" && v != "table") fail("stage", "--buffers ssbo|table"); buffersArg = v; }
      else if (a == "--ssbo") ssboArg = next();
      else if (a == "--tex-heap") texHeap = true;
      else if (a == "--heap-index") {
        std::string v = next();
        if (v != "raw" && v != "metaltest") fail("stage", "--heap-index raw|metaltest");
        heapRaw = v == "raw";
      }
      else if (a == "--math-keep") { std::string v = next(); for (size_t p = 0; p <= v.size();) { size_t q = v.find(',', p); if (q == std::string::npos) q = v.size(); if (q > p) mathKeep.insert(v.substr(p, q - p)); p = q + 1; } }
      else if (a == "--math") { std::string v = next(); if (v != "metal" && v != "approx") fail("stage", "--math metal|approx"); metalMath = v == "metal"; }
      else if (a == "--static-sampler-base") staticSmpBase = std::stoul(next());
      else if (a == "--visible") visibleArg = next();
      else in = a;
    }
    if (io) {
      if (!in.empty() || out != "-" || !glvcPath.empty() || !reflectPath.empty() || classify)
        fail("stage", "the library takes the AIR in memory and returns every output: no input, -o, --glvc, --reflect or --classify");
      in = "<air>";
    }
    if (in.empty()) fail("stage", "usage: air2nvvm <x.metallib|x.air|x.bc|x.ll> [--entry f] [-o out.bc] [--reflect r.json] "
                                  "[--local-size x,y,z] [--tg-len n=bytes,..] [--fc idx|name=value,.. (a vector: idx=x:y:z:w)] [--link key=loc,..] [--link-auto] [--set s] [--classify] [--fc-default] [--amplification n] [--output-mask m] [--tile WxH [--samples n]] "
                                  "[--buffers ssbo|table] [--ssbo n,..] [--tex-heap] [--heap-index raw|metaltest] [--static-sampler-base b] [--visible f,..] "
                                  "[--math metal|approx (experimental)] [--math-keep fn,.. (experimental)] "
                                  "[--glvc out.glvc --templates dir --dp-templates dir [--opt n] [--tess spacing,order]]");
    LLVMContext &C = *ownC;
    std::unique_ptr<Module> Mp = loadModule(in, entryName, C, io);
    Module &M = *Mp;
    if (!tileArg.empty()) {
      unsigned w = 0, h = 0;
      if (sscanf(tileArg.c_str(), "%ux%u", &w, &h) != 2 || !w || !h) fail("stage", "--tile WxH");
      lowerTileFunction(M, entryName, w, h, samples);
    } else if (infoLocal)   // reflection only (static samplers): no tile size is known or matters
      lowerTileFunction(M, entryName, 32, 32, samples, true);
    std::unique_ptr<Ctx> keep = std::make_unique<Ctx>(M); Ctx &X = *keep; Xp = keep.get();
    auto splitList = [](StringRef s, auto fn) {
      for (StringRef rest = s; !rest.empty();) { auto [item, tail] = rest.split(','); rest = tail; auto [k, v] = item.rsplit('='); fn(k.str(), v.str()); }
    };
    splitList(linkArg, [&](std::string k, std::string v) { X.link[k] = std::stoul(v); });
    // a library call without templates writes no GLVC, only the reflection (NVGMetal's static samplers, argument
    // reflection, function info): varying locations exist only in the GLVC, so the ones no --link gives are placed as
    // --link-auto would, not refused (14th K1: caps' quads pipeline, "no --link location for varying
    // generated(5colorDv4_f)", from such a call on its vertex function)
    X.reflectOnly = io && glvcOpts.templates.empty();
    X.linkAuto = linkAuto || X.reflectOnly;
    splitList(tgArg, [&](std::string k, std::string v) { X.tgLen[std::stoul(k)] = std::stoul(v); });
    std::map<std::string, std::string> fcByName;   // --fc name=value (Metal's named constants): resolved below by air.function_constants
    splitList(fcArg, [&](std::string k, std::string v) {
      if (!k.empty() && k.find_first_not_of("0123456789") == std::string::npos) X.fcVal[std::stoul(k)] = v; else fcByName[k] = v;
    });
    X.amplification = amplification; X.samples = samples;
    for (StringRef r = stageInArg; !r.empty();) {
      auto [item, rest] = r.split(';'); r = rest;
      SmallVector<StringRef, 6> f; item.trim().split(f, ':');
      auto u = [&](unsigned i) { unsigned v = 0; if (i >= f.size() || f[i].getAsInteger(10, v)) fail("stage", "--stage-in: bad item " + item.str()); return v; };
      if (f.empty() || f[0].empty()) continue;
      if (f[0] == "a" && f.size() == 5) X.stageAttr[u(1)] = {u(2), u(3), u(4)};
      else if (f[0] == "l" && f.size() == 5) X.stageLayout[u(1)] = {u(2), u(3), u(4)};
      else if (f[0] == "i" && f.size() == 3) { X.stageIndexBuf = (int)u(1); X.stageIndexType = u(2); }
      else fail("stage", "--stage-in: bad item " + item.str());
    }
    if (!localArg.empty()) { unsigned i = 0; for (StringRef r = localArg; !r.empty() && i < 3; ++i) { auto [a, b] = r.split(','); X.local[i] = std::stoul(a.str()); r = b; } }

    // ---- the entry ----
    MDNode *desc = nullptr;
    for (const char *st : {"air.kernel", "air.vertex", "air.fragment", "air.mesh", "air.object", "air.intersection", "air.visible"}) {
      NamedMDNode *nm = M.getNamedMetadata(st);
      if (!nm) continue;
      for (MDNode *n : nm->operands()) {
        auto *fn = dyn_cast_or_null<Function>(n->getNumOperands() && n->getOperand(0) ? cast<ValueAsMetadata>(n->getOperand(0))->getValue() : nullptr);
        if (!fn || (!entryName.empty() && fn->getName() != entryName)) continue;
        if (desc && entryName.empty()) fail("stage", "the module has several entries: pass --entry");
        desc = n; X.stage = std::string(st).substr(4);
      }
    }
    if (!desc) fail("stage", "no AIR entry " + entryName);
    stageForJson = X.stage; entryName = cast<Function>(cast<ValueAsMetadata>(desc->getOperand(0))->getValue())->getName().str();
    if (X.stage != "kernel" && X.stage != "vertex" && X.stage != "fragment" && X.stage != "mesh" && X.stage != "object")
      fail("stage", X.stage + " functions are not translated yet (intersection/visible)");
    X.stageInAny = infoLocal && stageInArg.empty();
    if ((X.stage == "mesh" || X.stage == "object") && localArg.empty() && infoLocal) { localArg = "1,1,1"; X.local[0] = X.local[1] = X.local[2] = 1; }
    if ((X.stage == "mesh" || X.stage == "object") && localArg.empty())  // Metal sets threadsPerMesh/ObjectThreadgroup at the draw, NVIDIA compiles it in
      fail("metadata", "a " + X.stage + " function needs --local-size (the pipeline's threads per " + X.stage + " threadgroup)");
    if (X.stage == "vertex" && desc->getNumOperands() > 3)  // !{"air.patch", !"quad", !"air.patch_control_point", i32 4}
      if (auto *pn = dyn_cast<MDNode>(desc->getOperand(3)); pn && has(pn, "air.patch")) {
        X.patch = afterStr(pn, "air.patch"); X.patchCP = (unsigned)after(pn, "air.patch_control_point", 0);
        if (X.patch != "quad" && X.patch != "triangle") fail("metadata", "a [[patch(" + X.patch + ")]] post-tessellation vertex function");
      }
    X.set = setOverride >= 0 ? setOverride : X.stage == "fragment" ? 1 : 0;
    X.tablePush = tablePush; X.slotMirror = slotMirror;
    X.allSsbo = buffersArg == "ssbo";
    for (StringRef rest = ssboArg; !rest.empty();) { auto [item, tail] = rest.split(','); rest = tail; if (!item.empty()) X.ssboIdx.insert(std::stoul(item.str())); }
    auto *air = cast<Function>(cast<ValueAsMetadata>(desc->getOperand(0))->getValue());
    MDNode *outs = X.stage == "kernel" ? nullptr : cast<MDNode>(desc->getOperand(1));
    auto *ins = cast<MDNode>(desc->getOperand(2));
    X.heapRaw = heapRaw; X.texHeap = texHeap; X.staticSmpBase = staticSmpBase; X.metalMath = metalMath; X.mathKeep = mathKeep;
    // --math approx is the experimental per-application mode (off by default): NVIDIA's MUFU lowering, below Metal's
    // bounds wherever the shader asked for precise math. --math-keep is the per-function variant, equally outside
    // Metal's contract. Both are recorded in the manifest so a payload built with them is never mistaken for a
    // conformant one.
    if (!metalMath) X.notes.push_back("math: approx (experimental, not Metal-conformant: MUFU lowering, precise bounds not met)");
    else if (!mathKeep.empty()) {
      std::string k;
      for (auto &f : mathKeep) k += (k.empty() ? "" : ",") + f;
      X.notes.push_back("math: --math-keep " + k + " (experimental, not Metal-conformant for these functions)");
    }
    if (texHeap)  // the address table must cover entry 64+n of every sampled texture
      for (const MDOperand &op : ins->operands()) {
        auto *n = cast<MDNode>(op);
        bool tex = false, wr = false; int loc = -1;
        for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i) {
          auto *ms = dyn_cast<MDString>(n->getOperand(i));
          if (!ms) continue;
          if (ms->getString() == "air.texture") tex = true;
          if (ms->getString() == "air.write" || ms->getString() == "air.read_write") wr = true;
          if (ms->getString() == "air.location_index") loc = (int)mdint(n->getOperand(i + 1));
        }
        if (tex && !wr && loc >= 0) X.tableN = std::max(X.tableN, 64u + (unsigned)loc + 1);
      }
    // a write / read_write texture accessed at a level the shader chooses (a lod operand other than constant 0) reads
    // its level's heap index from the levels table, entry 31 of the address table (nvg_texture_levels_table)
    for (Function &fn : M)
      for (Instruction &I : instructions(fn))
        if (auto *c = dyn_cast<CallInst>(&I); c && c->getCalledFunction()) {
          StringRef nm = c->getCalledFunction()->getName();
          bool w = nm.starts_with("air.write_texture_"), r = nm.starts_with("air.read_texture_");
          if ((!w && !r) || nm.contains("buffer") || nm.contains("2d_ms") || c->arg_size() < 3) continue;
          if (r) { auto *acc = dyn_cast<ConstantInt>(c->getArgOperand(c->arg_size() - 1)); if (!acc || acc->getZExtValue() <= 1) continue; }
          for (unsigned i = 1; i + 1 < c->arg_size(); ++i) {
            Value *v = c->getArgOperand(i);
            if (!v->getType()->isIntegerTy() || i == 1) continue;
            if (auto *k = dyn_cast<ConstantInt>(v); k && k->isZero()) continue;
            X.tableN = std::max(X.tableN, kTableEntries + 1);
          }
        }

    // ---- function constants: the value replaces every load of its initializer global ----
    // a name given to --fc is the constant's name in air.function_constants (operand 2; operand 3 is its index)
    for (auto &[name, v] : fcByName) {
      bool found = false;
      if (NamedMDNode *fcs = M.getNamedMetadata("air.function_constants"))
        for (MDNode *n : fcs->operands())
          if (n->getNumOperands() > 3 && mdstr(n->getOperand(2)) == name) {
            unsigned idx = mdint(n->getOperand(3));
            if (X.fcVal.count(idx) && X.fcVal[idx] != v) fail("metadata", "function constant " + name + " given twice, by name and as " + Twine(idx));
            X.fcVal[idx] = v; found = true;
          }
      // Metal ignores values for constants a function does not declare (ANGLE gives one set to both stages, e.g.
      // ANGLEEmulateAlphaToCoverage on the vertex function; K1 0648 Brave vsbm failed here)
      if (!found) X.notes.push_back("fc: --fc " + name + " ignored: the module has no function constant of that name");
    }
    if (NamedMDNode *fcs = M.getNamedMetadata("air.function_constants")) {
      for (MDNode *n : fcs->operands()) {
        auto *g = dyn_cast_or_null<GlobalVariable>(cast<ValueAsMetadata>(n->getOperand(0))->getValue());
        unsigned idx = mdint(n->getOperand(3));
        if (!g) continue;
        bool used = false;
        for (User *u : g->users()) if (isa<LoadInst>(u)) used = true;
        if (!used) continue;
        auto it = X.fcVal.find(idx);
        if (it == X.fcVal.end()) {
          // a constant the pipeline gives no value is not defined, as in Metal: is_function_constant_defined is false and
          // the value reads as zero (QuartzCore's fixed_vert_lpf_gen leaves fc_perspective unset, 29th K1). --fc-default
          // (classification) did the same; it stays accepted
          it = X.fcVal.emplace(idx, "0").first;
          fcDefaulted.insert(idx);
          X.notes.push_back("function constant " + std::to_string(idx) + " (" + mdstr(n->getOperand(2)) + ") unset: not defined, read as 0");
        }
        Type *t = g->getValueType(); Constant *c;
        auto scalar = [&](Type *e, const std::string &v) -> Constant * {
          if (e->isFloatingPointTy()) return ConstantFP::get(e, std::stod(v));
          if (e->isIntegerTy()) return ConstantInt::get(e, std::stoll(v, nullptr, 0));
          fail("metadata", "function constant " + Twine(idx) + " of a struct or array type");
        };
        if (auto *vt = dyn_cast<FixedVectorType>(t)) {
          // a vector constant (QuartzCore's uchar4 fc_color_opcodes0): --fc idx=x:y:z:w, or one value for every component
          SmallVector<Constant *, 4> parts;
          for (StringRef rest = it->second; !rest.empty();) { auto [a, b] = rest.split(':'); parts.push_back(scalar(vt->getElementType(), a.str())); rest = b; }
          if (parts.size() == 1) c = ConstantVector::getSplat(vt->getElementCount(), parts[0]);
          else if (parts.size() == vt->getNumElements()) c = ConstantVector::get(parts);
          else fail("metadata", "function constant " + Twine(idx) + " has " + Twine(vt->getNumElements()) + " components, --fc gives " + Twine(parts.size()));
        } else c = scalar(t, it->second);
        for (User *u : make_early_inc_range(g->users())) if (auto *li = dyn_cast<LoadInst>(u)) { li->replaceAllUsesWith(c); li->eraseFromParent(); }
      }
    }
    // static initializers (the function-constant copies and the expressions over them AIR emits): fold each
    // instruction to a constant once the function constants have values, and forward the constant stores
    std::map<GlobalVariable *, unsigned> fcIndex;
    if (NamedMDNode *fcs = M.getNamedMetadata("air.function_constants"))
      for (MDNode *n : fcs->operands())
        if (auto *g = dyn_cast_or_null<GlobalVariable>(cast<ValueAsMetadata>(n->getOperand(0))->getValue())) fcIndex[g] = mdint(n->getOperand(3));
    // is_function_constant_defined outside the static initializers (MetalPerformanceShaders' cnnConvArray_*: `select
    // (defined(dilationRate), dilationRate, default)` in the kernel itself, mediaanalysisd 17-dic): the same answer as
    // there, a constant, so the function constant's global keeps no use
    if (Function *icd = M.getFunction("air.is_function_constant_defined"))
      for (User *u : make_early_inc_range(icd->users()))
        if (auto *ci = dyn_cast<CallInst>(u); ci && ci->getCalledFunction() == icd) {
          auto *g = dyn_cast<GlobalVariable>(ci->getArgOperand(0)->stripPointerCasts());
          if (!g || !fcIndex.count(g)) fail("legalization", "is_function_constant_defined of a value that is not a function constant");
          const unsigned idx = fcIndex[g];
          ci->replaceAllUsesWith(ConstantInt::getBool(C, X.fcVal.count(idx) && !fcDefaulted.count(idx)));
          ci->eraseFromParent();
        }
    std::vector<Function *> ctorFns;
    GlobalVariable *ctors = M.getGlobalVariable("llvm.global_ctors");
    if (ctors)
      if (auto *arr = dyn_cast<ConstantArray>(ctors->getInitializer()))
        for (Use &u : arr->operands())
          if (auto *f = dyn_cast<Function>(cast<ConstantStruct>(u.get())->getOperand(1)->stripPointerCasts())) ctorFns.push_back(f);
    // Metal also lists them in !air.static_init: Unity's [[color(rp_output_remap_mask & 15)]] gives the render target
    // index as a global (@__metal_implicit_attr_int_expr_0) that _GLOBAL__sub_I_program_source fills from the constant
    NamedMDNode *staticInit = M.getNamedMetadata("air.static_init");
    if (staticInit)
      for (MDNode *n : staticInit->operands())
        for (const MDOperand &op : n->operands())
          if (auto *vm = dyn_cast_or_null<ValueAsMetadata>(op.get()))
            if (auto *f = dyn_cast<Function>(vm->getValue()->stripPointerCasts()); f && !is_contained(ctorFns, f)) ctorFns.push_back(f);
    if (!ctorFns.empty()) {
      // an initializer may read a global another one writes (VideoToolbox's VTMetalTransferSessionShaders reads
      // _FC_src0CVFourCC, which another initializer fills): one that cannot finish yet waits for the others, and
      // only a round in which none finishes is an error (the first one's)
      for (std::vector<Function *> todo = ctorFns; !todo.empty();) {
        std::vector<Function *> later; std::optional<Fail> first;
        for (Function *f : todo) try {
          // run the initializer: the function constants are constants by now, so every branch and every stored value
          // is one (QuartzCore's ogl_metal_uber derives its feature flags over several blocks); each global it stores
          // then holds that value from the start
          const DataLayout &DL = M.getDataLayout();
          std::map<Value *, Constant *> val; std::map<GlobalVariable *, Constant *> mem;
          auto get = [&](Value *v) -> Constant * {
            if (auto *c = dyn_cast<Constant>(v)) return c;
            auto it = val.find(v);
            return it == val.end() ? nullptr : it->second;
          };
          BasicBlock *bb = &f->getEntryBlock(), *prev = nullptr;
          for (unsigned steps = 0; bb; ++steps) {
            if (steps > 100000) fail("legalization", "a static initializer that does not finish");
            BasicBlock *next = nullptr;
            for (Instruction &I : *bb) {
              Constant *c = nullptr;
              if (auto *phi = dyn_cast<PHINode>(&I)) {
                if (!prev || phi->getBasicBlockIndex(prev) < 0) fail("legalization", "a static initializer phi without its predecessor");
                c = get(phi->getIncomingValueForBlock(prev));
              } else if (auto *li = dyn_cast<LoadInst>(&I)) {
                if (auto *pc = dyn_cast_or_null<Constant>(get(li->getPointerOperand()))) {
                  APInt off(DL.getIndexTypeSizeInBits(pc->getType()), 0);
                  auto *g = dyn_cast<GlobalVariable>(pc->stripAndAccumulateConstantOffsets(DL, off, true));
                  if (g && mem.count(g)) c = ConstantFoldLoadFromConst(mem[g], li->getType(), off, DL);
                  else if (g && g->hasDefinitiveInitializer()) c = ConstantFoldLoadFromConstPtr(pc, li->getType(), DL);
                }
                if (c && c->getType() != li->getType()) c = nullptr;
                if (!c) continue;   // a load nothing here can know: an error only if a use needs it
              } else if (auto *si = dyn_cast<StoreInst>(&I)) {
                auto *pc = dyn_cast_or_null<Constant>(get(si->getPointerOperand()));
                Constant *v = get(si->getValueOperand());
                APInt off(64, 0); GlobalVariable *g = nullptr;
                if (pc) { off = APInt(DL.getIndexTypeSizeInBits(pc->getType()), 0); g = dyn_cast<GlobalVariable>(pc->stripAndAccumulateConstantOffsets(DL, off, true)); }
                Constant *now = nullptr;
                if (g && v && !off.isNegative()) {
                  Constant *was = mem.count(g) ? mem[g] : g->hasInitializer() && !isa<UndefValue>(g->getInitializer()) ? g->getInitializer()
                                                                                       : Constant::getNullValue(g->getValueType());
                  now = insertAt(was, off.getZExtValue(), v, DL);
                }
                if (!now) {
                  std::string t; raw_string_ostream os(t); si->print(os);
                  fail("legalization", "a static initializer store that is not a constant to a global: " + StringRef(t).trim().substr(0, 160));
                }
                mem[g] = now; continue;
              } else if (auto *ci = dyn_cast<CallInst>(&I)) {
                Function *cf = ci->getCalledFunction();
                StringRef cn = cf ? cf->getName() : "";
                if (cn == "air.is_function_constant_defined") {
                  auto *g = dyn_cast<GlobalVariable>(ci->getArgOperand(0)->stripPointerCasts());
                  if (!g || !fcIndex.count(g)) fail("legalization", "is_function_constant_defined of a value that is not a function constant");
                  unsigned idx = fcIndex[g];
                  c = ConstantInt::getBool(C, X.fcVal.count(idx) && !fcDefaulted.count(idx));
                } else if (cn.starts_with("air.normalize_function_constant_predicate")) {
                  if (auto *v = dyn_cast_or_null<ConstantInt>(get(ci->getArgOperand(0)))) c = ConstantInt::get(ci->getType(), v->isZero() ? 0 : 1);
                } else if (cn.starts_with("air.convert.") && !cn.contains(".sat.")) {
                  // a conversion of a constant (VideoToolbox's VTMTSComputeFunction: air.convert.f.f32.u.i1 of a bool
                  // constant): the same casts convert() emits, folded; float to integer (saturating there) stays an error
                  SmallVector<StringRef, 8> p; cn.split(p, '.');
                  Constant *v = p.size() == 6 ? get(ci->getArgOperand(0)) : nullptr;
                  Type *T = ci->getType();
                  if (v && p[2] == "f") {
                    Instruction::CastOps op = p[4] == "f" ? (T->getScalarSizeInBits() > v->getType()->getScalarSizeInBits() ? Instruction::FPExt : Instruction::FPTrunc)
                                            : p[4] == "s" ? Instruction::SIToFP : Instruction::UIToFP;
                    c = ConstantFoldCastOperand(op, v, T, DL);
                  } else if (v && T->getScalarSizeInBits() == 1)
                    c = ConstantFoldCompareInstOperands(p[4] == "f" ? CmpInst::FCMP_UNE : CmpInst::ICMP_NE, v, Constant::getNullValue(v->getType()), DL);
                  else if (v && p[4] != "f") {
                    unsigned tb = T->getScalarSizeInBits(), fb = v->getType()->getScalarSizeInBits();
                    c = ConstantFoldCastOperand(tb < fb ? Instruction::Trunc : tb == fb ? Instruction::BitCast : p[4] == "s" ? Instruction::SExt : Instruction::ZExt, v, T, DL);
                  } else fail("legalization", "a static initializer calling " + cn);
                } else fail("legalization", "a static initializer calling " + cn);
              } else if (auto *br = dyn_cast<BranchInst>(&I)) {
                if (br->isUnconditional()) next = br->getSuccessor(0);
                else {
                  auto *cond = dyn_cast_or_null<ConstantInt>(get(br->getCondition()));
                  if (!cond) fail("legalization", "a static initializer branching on a value that is not constant");
                  next = br->getSuccessor(cond->isZero() ? 1 : 0);
                }
                break;
              } else if (auto *sw = dyn_cast<SwitchInst>(&I)) {
                // a switch on a value the constants decide (VideoToolbox's VTMTSComputeFunction): its case, else default
                auto *cond = dyn_cast_or_null<ConstantInt>(get(sw->getCondition()));
                if (!cond) fail("legalization", "a static initializer switching on a value that is not constant");
                next = sw->findCaseValue(cond)->getCaseSuccessor();
                break;
              } else if (isa<ReturnInst>(&I)) {
                break;
              } else if (auto *sel = dyn_cast<SelectInst>(&I)) {
                auto *cond = dyn_cast_or_null<ConstantInt>(get(sel->getCondition()));
                if (cond) c = get(cond->isZero() ? sel->getFalseValue() : sel->getTrueValue());
              } else {
                SmallVector<Constant *, 4> ops;
                for (Value *o : I.operands()) { Constant *oc = get(o); if (!oc) { ops.clear(); break; } ops.push_back(oc); }
                if (ops.size() == I.getNumOperands()) {
                  if (auto *cmp = dyn_cast<CmpInst>(&I)) c = ConstantFoldCompareInstOperands(cmp->getPredicate(), ops[0], ops[1], DL);
                  else c = ConstantFoldInstOperands(&I, ops, DL);
                }
              }
              if (!c) {
                std::string t; raw_string_ostream os(t); I.print(os);
                fail("legalization", "a static initializer value that is not constant: " + StringRef(t).trim().substr(0, 160));
              }
              val[&I] = c;
            }
            prev = bb; bb = next;
          }
          for (auto &[g, c] : mem) { g->setInitializer(c); g->setConstant(true); }
          // and every load of them, also through a constant GEP (a flag array indexed by a constant), is that value
          for (Function &fn : M)
            for (Instruction &I : make_early_inc_range(instructions(fn)))
              if (auto *li = dyn_cast<LoadInst>(&I))
                if (auto *pc = dyn_cast<Constant>(li->getPointerOperand()))
                  if (auto *g = dyn_cast<GlobalVariable>(getUnderlyingObject(pc)); g && mem.count(g))
                    if (Constant *c = ConstantFoldLoadFromConstPtr(pc, li->getType(), DL)) { li->replaceAllUsesWith(c); li->eraseFromParent(); }
          for (auto &[g, c] : mem) g->removeDeadConstantUsers();
        } catch (Fail &e) { later.push_back(f); if (!first) first = e; }
        if (later.size() == todo.size()) throw *first;
        todo = later;
      }
      if (ctors) ctors->eraseFromParent();
      if (staticInit) staticInit->eraseFromParent();
      for (Function *f : ctorFns) { f->removeDeadConstantUsers(); if (f->use_empty()) f->eraseFromParent(); }
    }

    // ---- visible function tables ----
    // air.get_function_pointer_visible_function_table(table, i) gives a pointer the caller calls indirectly. NVIDIA's
    // compiler gets one function with no function pointers, so (as MetalTest's SPIR-V translator does, n7 capture
    // 099) the table is a buffer of 64-bit entries holding a function's id, 1 + its position among the visible
    // functions linked into the pipeline (--visible f,g,..; by default every !air.visible function in module order),
    // and each indirect call becomes a switch over those ids with a direct call per case, inlined later. An id that
    // names no linked function (an empty or foreign entry: undefined in Metal) gives the zero value, as there.
    if (Function *gfp = M.getFunction("air.get_function_pointer_visible_function_table")) {
      std::vector<Function *> vis;
      if (!visibleArg.empty()) {
        for (StringRef rest = visibleArg; !rest.empty();) {
          auto [item, tail] = rest.split(','); rest = tail;
          Function *f = M.getFunction(item);
          if (!f || f->isDeclaration()) fail("metadata", "--visible names no function defined here: " + item.str());
          vis.push_back(f);
        }
      } else if (NamedMDNode *nm = M.getNamedMetadata("air.visible")) {
        for (MDNode *n : nm->operands())
          if (auto *f = n->getNumOperands() && n->getOperand(0) ? dyn_cast<Function>(cast<ValueAsMetadata>(n->getOperand(0))->getValue()->stripPointerCasts()) : nullptr) vis.push_back(f);
      }
      IRBuilder<> VB(C);
      for (User *u : make_early_inc_range(gfp->users())) {
        auto *ci = dyn_cast<CallInst>(u);
        if (!ci) fail("metadata", "visible function table accessor used other than by a call");
        VB.SetInsertPoint(ci);
        Value *tbl = ci->getArgOperand(0), *idx = VB.CreateZExtOrTrunc(ci->getArgOperand(1), VB.getInt64Ty());
        Value *ent = VB.CreateInBoundsGEP(VB.getInt64Ty(), tbl, idx);
        Value *id = VB.CreateTrunc(VB.CreateAlignedLoad(VB.getInt64Ty(), ent, Align(8)), VB.getInt32Ty(), "visible.id");
        std::vector<Value *> work(ci->user_begin(), ci->user_end());  // the pointer's casts and calls (calls: nulled)
        std::vector<CallInst *> calls;
        for (size_t w = 0; w < work.size(); ++w) {
          Value *x = work[w];
          if (auto *c = dyn_cast<CallInst>(x); c && c->isIndirectCall() && std::find(work.begin(), work.end(), c->getCalledOperand()) != work.end()) { calls.push_back(c); work[w] = nullptr; continue; }
          if (isa<BitCastInst>(x) || isa<AddrSpaceCastInst>(x)) { for (User *uu : x->users()) work.push_back(uu); continue; }
          if (x != ci) fail("metadata", "a visible function pointer used other than to call it");
        }
        work.insert(work.begin(), ci);
        for (CallInst *c : calls) {
          // split at the call: a switch over the ids, a block per linked function of this signature, a phi
          BasicBlock *bb = c->getParent();
          BasicBlock *after = bb->splitBasicBlock(c, "visible.after");
          bb->getTerminator()->eraseFromParent();
          VB.SetInsertPoint(bb);
          BasicBlock *def = BasicBlock::Create(C, "visible.none", bb->getParent(), after);
          SwitchInst *sw = VB.CreateSwitch(id, def);
          Type *rt = c->getType();
          PHINode *phi = nullptr;
          if (!rt->isVoidTy()) { VB.SetInsertPoint(&*after->begin()); phi = VB.CreatePHI(rt, vis.size() + 1, "visible.ret"); }
          VB.SetInsertPoint(def); VB.CreateBr(after);
          if (phi) phi->addIncoming(Constant::getNullValue(rt), def);
          std::vector<Value *> args(c->arg_begin(), c->arg_end());
          for (size_t k = 0; k < vis.size(); ++k) {
            if (vis[k]->getFunctionType() != c->getFunctionType()) continue;  // another signature: never this call's target
            BasicBlock *cb = BasicBlock::Create(C, "visible." + vis[k]->getName(), bb->getParent(), after);
            VB.SetInsertPoint(cb);
            CallInst *dc = VB.CreateCall(vis[k], args);
            VB.CreateBr(after);
            sw->addCase(VB.getInt32(k + 1), cb);
            if (phi) phi->addIncoming(dc, cb);
          }
          if (phi) c->replaceAllUsesWith(phi);
          c->eraseFromParent();
        }
        for (auto it = work.rbegin(); it != work.rend(); ++it)
          if (auto *I = dyn_cast_or_null<Instruction>(*it); I && I->use_empty()) I->eraseFromParent();
      }
      if (!gfp->use_empty()) fail("metadata", "visible function table accessor still used");
      gfp->eraseFromParent();
    }

    // ---- intersection function tables (M36): intersect() with a table is expanded here (intersectTable) ----
    {
      std::vector<CallInst *> withTable;
      for (Function &F : M)
        for (Instruction &I : instructions(F)) {
          auto *ci = dyn_cast<CallInst>(&I);
          Function *f = ci ? ci->getCalledFunction() : nullptr;
          if (!f || (f->getName() != "air.intersect" && !f->getName().starts_with("air.intersect."))) continue;
          unsigned t = f->getName().contains(".instancing") ? 6 : 5;
          if (ci->arg_size() <= t) continue;
          Value *a = ci->getArgOperand(t)->stripPointerCasts();
          auto *g = dyn_cast<CallInst>(a);
          if (isa<ConstantPointerNull>(a) || (g && g->getCalledFunction() && g->getCalledFunction()->getName() == "air.get_null_intersection_function_table")) continue;
          withTable.push_back(ci);
        }
      if (!withTable.empty()) {
        Lower L(X);
        for (CallInst *ci : withTable) {
          X.B.SetInsertPoint(ci);
          Value *r = L.intersect(ci, ci->getCalledFunction()->getName());
          ci->replaceAllUsesWith(r);
          ci->eraseFromParent();
        }
      }
    }

    // ---- main_4 ----
    Function *entry = Function::Create(FunctionType::get(Type::getVoidTy(C), false), GlobalValue::ExternalLinkage, "main_4", M);
    entry->addFnAttr(Attribute::NoInline);
    X.entry = entry;
    X.B.SetInsertPoint(BasicBlock::Create(C, "entry", entry));
    IRBuilder<> &B = X.B;
    int nextId = 0;
    std::vector<Value *> args(air->arg_size(), nullptr);
    bool kernel = X.stage == "kernel", vs = X.stage == "vertex", fs = X.stage == "fragment", ms = X.stage == "mesh",
         os = X.stage == "object", mo = ms || os;
    // a mesh or object (task) stage's thread ids, as NVIDIA's lowering reads them (CPU lowerings with the driver's
    // request: b.mesh in pb30, task shaders of 2x1x1, 2x2x1, 64x1x1, 8x8x1 and 4x1x4 threads in pb37): local id
    // component i is sreg 38 + i when the local size has more than one thread along i, else 0, made 3D by
    // nv.glv.adjust_local_id (enableEXTMeshMultiDimCTAEmulation); the local index is the lane (sreg 12) when the
    // threadgroup is one warp, else (z * sy + y) * sx + x over adjust_workgroup_size; the threadgroup id is linear sreg 90
    // split by the dispatch size in driver constant bank 0 at offsets 32, 36 and 40
    auto meshLocal = [&]() -> Value * {
      if (X.cache.count("mesh.lid")) return X.cache["mesh.lid"];
      IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
      Value *v = ConstantAggregateZero::get(FixedVectorType::get(X.i32(), 3));
      for (unsigned i = 0; i < 3; ++i) if (i == 0 || X.local[i] > 1) v = B.CreateInsertElement(v, X.sreg(38 + i), uint64_t(i));
      return X.cache["mesh.lid"] = B.CreateCall(X.decl("nv.glv.adjust_local_id", v->getType(), {v->getType()}), {v});
    };
    auto meshIndex = [&]() -> Value * {
      if (X.cache.count("mesh.lidx")) return X.cache["mesh.lidx"];
      if (X.local[0] * X.local[1] * X.local[2] <= 32) {
        IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
        return X.cache["mesh.lidx"] = X.sreg(12);
      }
      Value *l = meshLocal(), *s = X.sreg3(41, "nv.glv.adjust_workgroup_size");   // at B: the entry block, before the call
      auto e = [&](Value *x, unsigned i) { return B.CreateExtractElement(x, i); };
      return X.cache["mesh.lidx"] = B.CreateAdd(B.CreateMul(B.CreateAdd(B.CreateMul(e(l, 2), e(s, 1)), e(l, 1)), e(s, 0)), e(l, 0));
    };
    auto meshGroups = [&]() -> Value * {
      if (X.cache.count("mesh.ngroups")) return X.cache["mesh.ngroups"];
      IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
      auto lc = [&](unsigned off) { return B.CreateCall(X.decl("llvm.nvvm.load.constant.i32.i32", X.i32(), {X.i32(), X.i32(), X.i32()}, true),
                                                        {B.getInt32(0), B.getInt32(0), B.getInt32(off)}); };
      Value *v = ConstantAggregateZero::get(FixedVectorType::get(X.i32(), 3));
      for (unsigned i = 0; i < 3; ++i) v = B.CreateInsertElement(v, lc(32 + 4 * i), uint64_t(i));
      return X.cache["mesh.ngroups"] = v;
    };
    auto meshGroup = [&]() -> Value * {
      if (X.cache.count("mesh.gid")) return X.cache["mesh.gid"];
      Value *n = meshGroups();
      IRBuilder<>::InsertPointGuard g(B); auto *ni = cast<Instruction>(n); B.SetInsertPoint(ni->getParent(), std::next(ni->getIterator()));
      Value *nx = B.CreateExtractElement(n, uint64_t(0)), *ny = B.CreateExtractElement(n, 1), *id = X.sreg(90), *nxy = B.CreateMul(nx, ny);
      Value *v = ConstantAggregateZero::get(FixedVectorType::get(X.i32(), 3));
      v = B.CreateInsertElement(v, B.CreateURem(id, nx), uint64_t(0));
      v = B.CreateInsertElement(v, B.CreateUDiv(B.CreateURem(id, nxy), nx), 1);
      v = B.CreateInsertElement(v, B.CreateUDiv(id, nxy), 2);
      return X.cache["mesh.gid"] = v;
    };
    // an argument or output that exists only under a function constant: {[idx,] "air.function_constant", !{pred global,
    // type, name}, kind, ...}. The predicate's value (a function constant, or a static initializer's result folded above)
    // decides; the node without the pair is handled as any other.
    auto fcGate = [&](MDNode *n, unsigned at, bool &present) -> MDNode * {
      present = true;
      if (n->getNumOperands() <= at + 1 || mdstr(n->getOperand(at)) != "air.function_constant") return n;
      auto *pn = dyn_cast<MDNode>(n->getOperand(at + 1));
      auto *g = pn ? dyn_cast_or_null<GlobalVariable>(cast<ValueAsMetadata>(pn->getOperand(0))->getValue()->stripPointerCasts()) : nullptr;
      ConstantInt *c = nullptr;
      if (g) {
        if (fcIndex.count(g)) {
          auto it = X.fcVal.find(fcIndex[g]);
          if (it != X.fcVal.end()) c = ConstantInt::get(Type::getInt64Ty(C), std::stoll(it->second, nullptr, 0));
        } else if (g->hasInitializer()) c = dyn_cast<ConstantInt>(g->getInitializer());
      }
      if (!c) fail("metadata", "an argument or output under a function constant whose value is not known (" + (pn ? mdstr(pn->getOperand(2)) : std::string("?")) + ")");
      present = !c->isZero();
      SmallVector<Metadata *, 16> ops;
      for (unsigned i = 0; i < n->getNumOperands(); ++i) if (i != at && i != at + 1) ops.push_back(n->getOperand(i));
      return MDNode::get(C, ops);
    };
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
      Value *v = nullptr;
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
      // a [[threadgroup(n)]] argument: Apple's compiler writes it as an air.buffer in address space 3 (maxthreads.air,
      // metal 32023.883); air.threadgroup is the older form
      bool tgArg = kind == "air.threadgroup" || (kind == "air.buffer" && ty->isPointerTy() && cast<PointerType>(ty)->getAddressSpace() == 3);
      if (!tgArg && (kind == "air.buffer" || kind == "air.indirect_buffer" || kind == "air.visible_function_table")) {
        int loc = after(n, "air.location_index");
        if (loc < 0) fail("metadata", "buffer without location_index");
        if (!ty->isPointerTy()) fail("resource", "a buffer argument passed by value");
        bool ro = cast<PointerType>(ty)->getAddressSpace() == 2 || has(n, "air.read");
        // an array of buffers (array_ref<T>, [[buffer(L)]] with a count, MPSNDArray's "buffers" whose count is a
        // function-constant expression the static initializers evaluated): the function gets a pointer to the N buffer
        // addresses of slots L..L+N-1 and loads entry i, so it receives a private array of them, as an array of textures
        int64_t cnt = 1; bool cntKnown = true;
        for (unsigned q = 0; q + 2 < n->getNumOperands(); ++q)
          if (mdstr(n->getOperand(q)) == "air.location_index") cntKnown = intValue(n->getOperand(q + 2), cnt);
        bool arr = cast<PointerType>(ty)->getAddressSpace() == 0;
        if ((arr || cnt != 1) && kind == "air.buffer") {
          if (!cntKnown || cnt < 1) fail("resource", "a buffer array of unknown size (its count is not a constant once the function constants are applied)");
          if (!arr) fail("resource", "a buffer array passed other than as a pointer to its addresses");
          Type *et = PointerType::get(C, 1);
          auto *A = B.CreateAlloca(ArrayType::get(et, (uint64_t)cnt), nullptr, "nvmtl.bufarr");
          for (int64_t k = 0; k < cnt; ++k)
            B.CreateStore((X.allSsbo || X.ssboIdx.count(loc + k)) ? X.ssboBase(loc + k, et, ro) : X.tableEntry(loc + k, et),
                          B.CreateConstInBoundsGEP2_64(A->getAllocatedType(), A, 0, (uint64_t)k));
          v = A; X.bufArr = true;
        } else
        v = (X.allSsbo || X.ssboIdx.count(loc)) ? X.ssboBase(loc, ty, ro) : X.tableEntry(loc, ty);
      } else if (kind == "air.primitive_acceleration_structure" || kind == "air.instance_acceleration_structure") {
        // an acceleration structure: NVGMetal binds it as the buffer that holds it (setAccelerationStructure:atBufferIndex:),
        // whose GPU address is the structure's handle (metal/core/README-rt.md); always from the address table, since
        // nv_rq_trace takes the 64-bit address (RQ-ABI.md)
        int loc = after(n, "air.location_index");
        if (loc < 0) fail("metadata", "acceleration structure without location_index");
        if (!ty->isPointerTy()) fail("resource", "an acceleration structure passed by value");
        v = X.tableEntry(loc, ty);
      } else if (kind == "air.intersection_function_table") {
        // M36: an intersection function table is its buffer (the layout intersectTable() reads)
        int loc = after(n, "air.location_index");
        if (loc < 0) fail("metadata", "intersection function table without location_index");
        v = X.tableEntry(loc, ty);
      } else if (kind == "air.texture") {
        std::string tn = afterStr(n, "air.arg_type_name");
        int tloc = (int)after(n, "air.location_index");
        if (tloc < 0) fail("metadata", "texture without a constant location_index");
        int64_t cnt = 1;   // array<texture2d<T>, n>: air.location_index L n, the textures of slots L..L+n-1
        for (unsigned q = 0; q + 2 < n->getNumOperands(); ++q)
          if (mdstr(n->getOperand(q)) == "air.location_index") { int64_t c; if (intValue(n->getOperand(q + 2), c)) cnt = c; }
        if (StringRef(tn).starts_with("array<")) {   // "array<texture2d<float, sample>, 4>": the element type
          std::string in = tn.substr(6);
          size_t cut = in.rfind(',');
          tn = cut == std::string::npos ? in : in.substr(0, cut);
        }
        auto one = [&](unsigned slot) {
          TexInfo t = parseTexType(tn);
          t.slot = slot;
          if (has(n, "air.write") || has(n, "air.read_write")) t.storage = true;
          if (X.texHeap && !t.storage) t.heap = true;
          else t.handleGlobal = X.handleGlobal(t.storage ? X.imgG : X.texG, t.storage ? "image" : "texture", t.slot, &t);
          X.resById[nextId] = t;
          return nextId++;
        };
        if (cnt > 1 || (ty->isPointerTy() && cast<PointerType>(ty)->getAddressSpace() == 0)) {
          // an array of textures (passed byval, as array<sampler, n>): an array of their handles the function indexes;
          // each load of an entry becomes the selection of its texture by the index (C-112)
          Type *et = PointerType::get(C, 1);
          auto *A = B.CreateAlloca(ArrayType::get(et, (uint64_t)cnt), nullptr, "nvmtl.texarr");
          std::vector<Value *> el;
          for (int64_t k = 0; k < cnt; ++k) {
            Value *ph = X.placeholderFor(one((unsigned)(tloc + k)), et);
            B.CreateStore(ph, B.CreateConstInBoundsGEP2_64(A->getAllocatedType(), A, 0, (uint64_t)k));
            el.push_back(ph);
          }
          X.smpArrays.push_back({A, el});
          v = A;
        } else v = X.placeholderFor(one((unsigned)tloc), ty);
      } else if (kind == "air.sampler") {
        int sloc = (int)after(n, "air.location_index");
        if (sloc < 0) fail("metadata", "sampler without a constant location_index");
        int64_t cnt = 1;   // array<sampler, n>: air.location_index L n
        for (unsigned q = 0; q + 2 < n->getNumOperands(); ++q)
          if (mdstr(n->getOperand(q)) == "air.location_index") { int64_t c; if (intValue(n->getOperand(q + 2), c)) cnt = c; }
        if (cnt > 1) {
          // its samplers are slots L..L+n-1, held in an array the function indexes (S10, audit3 s10_samplers)
          Type *et = PointerType::get(C, 2);
          auto *A = B.CreateAlloca(ArrayType::get(et, (uint64_t)cnt), nullptr, "nvmtl.smparr");
          std::vector<Value *> el;
          for (int64_t k = 0; k < cnt; ++k) {
            TexInfo s; s.slot = (unsigned)(sloc + k); s.dim = "sampler";
            s.handleGlobal = X.handleGlobal(X.smpG, "sampler", s.slot, nullptr);
            X.resById[nextId] = s; Value *ph = X.placeholderFor(nextId++, et);
            B.CreateStore(ph, B.CreateConstInBoundsGEP2_64(A->getAllocatedType(), A, 0, (uint64_t)k));
            el.push_back(ph);
          }
          X.smpArrays.push_back({A, el});
          v = A;
        } else {
        TexInfo s; s.slot = sloc; s.dim = "sampler";
        s.handleGlobal = X.handleGlobal(X.smpG, "sampler", s.slot, nullptr);
        X.resById[nextId] = s; v = X.placeholderFor(nextId++, ty);
        }
      } else if (tgArg) {
        int loc = after(n, "air.location_index");
        unsigned bytes = X.tgLen.count(loc) ? X.tgLen[loc] : 0;
        if (!bytes) {
          int64_t es = after(n, "air.arg_type_size", 4);
          bytes = std::min<int64_t>(32768, std::max<int64_t>(es, es * 512));
          X.notes.push_back("threadgroup(" + std::to_string(loc) + ") sized by default to " + std::to_string(bytes) + " bytes; pass --tg-len");
        }
        auto *at = ArrayType::get(B.getInt8Ty(), bytes);
        auto *g = new GlobalVariable(M, at, false, GlobalValue::InternalLinkage, UndefValue::get(at), "nvmtl.tg." + std::to_string(loc),
                                     nullptr, GlobalValue::NotThreadLocal, 3);
        g->setAlignment(Align(16));
        v = g;
      } else if (kernel && kind == "air.thread_position_in_grid") {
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
      } else if (ms && kind == "air.mesh") {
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
      else if (vs && kind == "air.vertex_input") {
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
      else if (fs && kind == "air.position") v = X.readAttr(FixedVectorType::get(X.f32(), 4), 0, 0);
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
      } else if (vs && !X.patch.empty() && kind == "air.position_in_patch") {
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
      } else if (kernel && kind == "air.stage_in") {
        v = X.stageIn(n, ty);
      } else if (kind == "air.stage_in" || kind == "air.patch_input")
        fail("metadata", "stage_in of a kernel or patch input");
      else if (StringRef(kind).contains("imageblock"))
        // Tile memory: no RTX 5050 equivalent and only Apple GPU families have it (metal/docs/11-astc-sparse-tile.md).
        fail("unsupported", "argument kind " + kind + ": imageblocks need tile memory (MTLGPUFamilyApple4+), which this GPU does not have");
      else fail("metadata", "argument kind not translated yet: " + kind);
      args[idx] = v;
    }
    for (unsigned i = 0; i < args.size(); ++i) if (!args[i]) fail("metadata", "AIR argument without input metadata: #" + Twine(i));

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
    CallInst *call = B.CreateCall(air, args);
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

    // [[visible]] functions called through their reference (NAME.MTL_VISIBLE_FN_REF, a declaration in section
    // air.externally_defined: MPSNDArray's ndArrayConvolution2D calls prefixPrimary_f, postfixPrimary_f... of the library
    // MPSKernelDAG stitched, PB7 MPSGraph): once the pipeline's linked functions are in the module (--link), the
    // reference is the function NAME itself, as Apple's linker resolves it; then it inlines as any other call
    for (Function &d : make_early_inc_range(X.M)) {
      if (!d.isDeclaration() || !d.getName().ends_with(".MTL_VISIBLE_FN_REF")) continue;
      Function *def = X.M.getFunction(d.getName().drop_back(strlen(".MTL_VISIBLE_FN_REF")));
      if (!def || def->isDeclaration() || def->getFunctionType() != d.getFunctionType()) continue;   // one a constant turns off
      d.replaceAllUsesWith(def);
      d.eraseFromParent();
    }
    // ---- inline everything into main_4 ----
    for (bool again = true; again;) {
      again = false;
      std::vector<CallInst *> calls;
      for (Instruction &I : instructions(entry))
        if (auto *ci = dyn_cast<CallInst>(&I)) if (Function *f = ci->getCalledFunction(); f && !f->isDeclaration()) calls.push_back(ci);
      for (CallInst *ci : calls) {
        InlineFunctionInfo ifi;
        if (!InlineFunction(*ci, ifi).isSuccess()) fail("legalization", "cannot inline " + ci->getCalledFunction()->getName());
        again = true;
      }
    }
    // a resource kept in private memory (ANGLE's fragment shaders, Brave and ChatGPT's Chromium, ronda 59: main0 stores
    // the texture and the sampler into metal::texture2d / metal::sampler allocas and their addresses into an
    // ANGLE_TextureEnv it passes by reference): with everything inlined, SROA turns those allocas back into values, so
    // each load of a handle is the handle. Run only when a handle is stored, so no other shader's IR changes.
    {
      bool stored = false;
      for (Function *p : X.placeholder) if (p)
        for (User *u : p->users())
          for (User *uu : u->users()) if (auto *st = dyn_cast<StoreInst>(uu); st && st->getValueOperand() == u) stored = true;
      // not with array<sampler, n> arguments: their arrays (X.smpArrays) are allocas the sampler lowering reads later,
      // which SROA would rewrite or delete (audit3 s10_samplers crashed, ronda 60)
      if (stored && X.smpArrays.empty()) {
        LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
        PassBuilder pb;
        pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
        pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
        FunctionPassManager fpm;
        fpm.addPass(SROAPass(SROAOptions::PreserveCFG)); fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
        fpm.run(*entry, fam);
      }
    }
    // a resource passed through a struct (CoreImage's stitched kernels: airstitcher._ci_sampler_builder packs the
    // texture and sampler into a Sampler_h that the next function unpacks): each extractvalue of a value an insertvalue
    // chain built is that value, so the texture lowering below finds its argument
    for (bool again = true; again;) {
      again = false;
      for (Instruction &I : make_early_inc_range(instructions(entry)))
        if (auto *ev = dyn_cast<ExtractValueInst>(&I))
          if (Value *v = FindInsertedValue(ev->getAggregateOperand(), ev->getIndices()); v && v != ev && v->getType() == ev->getType()) {
            ev->replaceAllUsesWith(v); ev->eraseFromParent(); again = true;
          }
      // and the struct values left without users
      for (Instruction &I : make_early_inc_range(instructions(entry)))
        if ((isa<InsertValueInst>(I) || isa<ExtractValueInst>(I)) && I.use_empty()) { I.eraseFromParent(); again = true; }
    }
    // a fragment with raster order groups that reads or writes device memory: a system-scope acquire fence right after
    // begin.psi and a release fence right before end.psi (MEMBAR.ALL.SYS + CCTL.IVALL), so the next fragment of the
    // pixel, on another SM, sees what the previous one stored. Inside the interlock NVIDIA's compiler gives buffer
    // accesses only .STRONG.SM (volatile, atomic or GLSL `coherent` alike: CPU oracle 19-dic, buf_fsic and rogbuf), which
    // reads a stale L1 and loses increments in K1 (fsic/fsivram-20261219, rogbuf-20261219: 3232 of 4096). A
    // device-scope fence makes the compiler stop (SIGILL); storage images get their coherent mode in the surface lowering
    if (X.rog) {
      bool device = false;
      std::vector<CallInst *> psi;
      for (Instruction &I : instructions(entry)) {
        if (auto *ld = dyn_cast<LoadInst>(&I); ld && ld->getPointerAddressSpace() == 1) device = true;
        if (auto *st = dyn_cast<StoreInst>(&I); st && st->getPointerAddressSpace() == 1) device = true;
        if (auto *rmw = dyn_cast<AtomicRMWInst>(&I); rmw && rmw->getPointerAddressSpace() == 1) device = true;
        if (auto *cx = dyn_cast<AtomicCmpXchgInst>(&I); cx && cx->getPointerAddressSpace() == 1) device = true;
        if (auto *ci = dyn_cast<CallInst>(&I)) if (Function *f = ci->getCalledFunction())
          if (f->getName() == "llvm.nvvm.begin.psi" || f->getName() == "llvm.nvvm.end.psi") psi.push_back(ci);
      }
      if (device)
        for (CallInst *ci : psi) {
          if (ci->getCalledFunction()->getName() == "llvm.nvvm.begin.psi") new FenceInst(M.getContext(), AtomicOrdering::Acquire, SyncScope::System, ci->getNextNode());
          else new FenceInst(M.getContext(), AtomicOrdering::Release, SyncScope::System, ci);
        }
    }
    // the AIR functions are inlined: drop every other body (their uses of globals and placeholders go with them)
    for (Function &F : M) if (&F != entry && !F.isDeclaration()) F.dropAllReferences();
    for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration() && F.use_empty()) F.eraseFromParent();
    for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration()) { F.deleteBody(); }
    // a program-scope table of constexpr samplers (constant sampler t[n] = {...}): each load of an entry becomes the
    // selection of its sampler state by the index, so every use below is an instruction (S10, audit3 s10_samplers)
    for (GlobalVariable &g : make_early_inc_range(M.globals())) {
      if (g.getAddressSpace() != 2 || !g.hasInitializer() || g.getName().starts_with("__air_sampler_state")) continue;
      auto *ca = dyn_cast<ConstantArray>(g.getInitializer());
      if (!ca || !ca->getNumOperands()) continue;
      std::vector<Constant *> st;   // each entry's sampler state
      for (Use &e : ca->operands()) {
        Constant *c = cast<Constant>(e.get());
        if (auto *cs = dyn_cast<ConstantStruct>(c); cs && cs->getNumOperands() == 1) c = cs->getOperand(0);
        auto *sg = dyn_cast<GlobalVariable>(c->stripPointerCasts());
        if (!sg || !sg->getName().starts_with("__air_sampler_state")) { st.clear(); break; }
        st.push_back(sg);
      }
      if (st.empty()) continue;
      std::vector<GetElementPtrInst *> geps;
      for (User *u : make_early_inc_range(g.users())) {
        if (auto *ce = dyn_cast<ConstantExpr>(u))
          for (User *cu : make_early_inc_range(ce->users()))
            if (auto *ci = dyn_cast<Instruction>(cu)) {
              Instruction *ni = ce->getAsInstruction(); ni->insertBefore(ci); ci->replaceUsesOfWith(ce, ni);
              if (auto *gi = dyn_cast<GetElementPtrInst>(ni)) geps.push_back(gi);
            }
        if (auto *gi = dyn_cast<GetElementPtrInst>(u)) geps.push_back(gi);
      }
      for (GetElementPtrInst *gi : geps) {
        if (gi->getPointerOperand() != &g) continue;
        // [n x {ptr}] at (0, i[, 0]) or [n x ptr] at (0, i)
        if (gi->getNumIndices() < 2 || gi->getNumIndices() > 3 || !isa<ConstantInt>(gi->getOperand(1)) || !cast<ConstantInt>(gi->getOperand(1))->isZero()) continue;
        if (gi->getNumIndices() == 3 && (!isa<ConstantInt>(gi->getOperand(3)) || !cast<ConstantInt>(gi->getOperand(3))->isZero())) continue;
        Value *idx = gi->getOperand(2);
        for (User *lu : make_early_inc_range(gi->users())) {
          auto *li = dyn_cast<LoadInst>(lu);
          if (!li || !li->getType()->isPointerTy()) fail("legalization", "a constexpr sampler table entry used other than loaded");
          IRBuilder<> lb(li);
          Value *v = ConstantExpr::getPointerCast(st.back(), li->getType());
          for (size_t k = st.size() - 1; k-- > 0;)
            v = lb.CreateSelect(lb.CreateICmpEQ(idx, ConstantInt::get(idx->getType(), k)),
                                ConstantExpr::getPointerCast(st[k], li->getType()), v);
          li->replaceAllUsesWith(v); li->eraseFromParent();
        }
        if (gi->use_empty()) gi->eraseFromParent();
      }
      g.removeDeadConstantUsers();
      if (g.use_empty()) g.eraseFromParent();
    }
    // constexpr samplers: each __air_sampler_state global becomes a static sampler slot
    {
      unsigned k = 0;
      for (GlobalVariable &g : make_early_inc_range(M.globals())) {
        if (!g.getName().starts_with("__air_sampler_state")) continue;
        g.removeDeadConstantUsers();   // the entries of a sampler table erased above
        bool inEntry = false;
        for (User *u : g.users()) if (auto *ui = dyn_cast<Instruction>(u); ui && ui->getFunction() == entry) inEntry = true;
        if (!inEntry) continue;
        TexInfo s; s.slot = 16 + k++; s.dim = "sampler";
        s.handleGlobal = X.handleGlobal(X.smpG, "sampler", s.slot, nullptr);
        // the state words: [2 x i64] (Apple's compiler today), or a lone i64 / a struct or array of integers (other
        // toolchains' spellings, C-113): its integers in order, as 64-bit words
        if (g.hasInitializer()) {
          std::vector<uint64_t> ws;
          std::function<void(Constant *)> flat = [&](Constant *c) {
            if (auto *ci = dyn_cast<ConstantInt>(c)) ws.push_back(ci->getZExtValue());
            else if (auto *cd = dyn_cast<ConstantDataSequential>(c)) { if (cd->getElementType()->isIntegerTy()) for (unsigned k = 0; k < cd->getNumElements(); ++k) ws.push_back(cd->getElementAsInteger(k)); }
            else if (isa<ConstantAggregate>(c)) for (Use &o : c->operands()) flat(cast<Constant>(o.get()));
          };
          flat(g.getInitializer());
          for (unsigned w = 0; w < 2 && w < ws.size(); ++w) X.res.back().words[w] = ws[w];
        }
        int id = nextId++; X.resById[id] = s;
        for (Use &u : make_early_inc_range(g.uses())) {
          if (auto *ui = dyn_cast<Instruction>(u.getUser()); ui && ui->getFunction() != entry) continue;
          auto *I = dyn_cast<Instruction>(u.getUser());
          if (!I) fail("legalization", "a constexpr sampler used in a constant expression");
          IRBuilder<>::InsertPointGuard gd(B);
          if (auto *phi = dyn_cast<PHINode>(I)) B.SetInsertPoint(phi->getIncomingBlock(u)->getTerminator()); else B.SetInsertPoint(I);
          u.set(X.placeholderFor(id, g.getType()));
        }
        if (g.use_empty()) g.eraseFromParent();
      }
    }

    dropDyldTables(M);   // a dynamic library's import tables (air2nvvm_link already resolved the imports)
    // llvm.used / llvm.compiler.used only keep Apple's function-constant predicates alive
    for (const char *u : {"llvm.used", "llvm.compiler.used"}) if (GlobalVariable *g = M.getGlobalVariable(u)) g->eraseFromParent();
    // a scalar constant (a function constant's copy, a folded predicate): its loads become the value
    for (GlobalVariable &g : make_early_inc_range(M.globals())) {
      if (g.getAddressSpace() != 2 || !g.isConstant() || !g.hasInitializer() || g.getValueType()->isAggregateType()) continue;
      for (User *u : make_early_inc_range(g.users()))
        if (auto *li = dyn_cast<LoadInst>(u); li && li->getType() == g.getValueType()) { li->replaceAllUsesWith(g.getInitializer()); li->eraseFromParent(); }
      g.removeDeadConstantUsers();
      if (g.use_empty()) g.eraseFromParent();
    }
    // initialized constant-space data (lookup tables): a private copy, as NVIDIA's own lowering does for const arrays
    for (GlobalVariable &g : make_early_inc_range(M.globals())) {
      if (g.getAddressSpace() != 2 || g.use_empty()) continue;
      if (!g.hasInitializer() || isa<UndefValue>(g.getInitializer())) fail("legalization", "constant-space global without a value: " + g.getName());
      IRBuilder<> eb(&*entry->getEntryBlock().getFirstInsertionPt());
      AllocaInst *a = eb.CreateAlloca(g.getValueType(), nullptr, g.getName());
      a->setAlignment(g.getAlign().valueOrOne());
      eb.CreateStore(g.getInitializer(), a);
      // constant expressions over it (a GEP into the table, nested ones, ones a phi takes) as instructions first
      convertUsersOfConstantsToInstructions({&g});
      retarget(&g, a);
    }
    if (X.payload) retypePayload(X.payload);
    for (GlobalVariable &g : make_early_inc_range(M.globals())) {
      if (&g == X.payload) {   // the payload's record, not a threadgroup block's; it does not make the stage use shared memory
        Res r; r.kind = "payload"; r.glob = g.getName().str(); r.bytes = M.getDataLayout().getTypeAllocSize(g.getValueType()); X.res.push_back(r);
        continue;
      }
      // a constant expression left over from a function of the module that is not this entry's (gone) is no use
      if (g.getAddressSpace() == 3) g.removeDeadConstantUsers();
      if (g.getAddressSpace() == 3 && !g.use_empty()) {
        X.usesShared = true; X.sharedBytes += M.getDataLayout().getTypeAllocSize(g.getValueType());
        Res r; r.kind = "shared"; r.glob = g.getName().str(); r.bytes = M.getDataLayout().getTypeAllocSize(g.getValueType()); X.res.push_back(r);
      }
    }

    // branches the function constants decided: fold them and drop the blocks they leave unreachable, so a texture
    // chosen by a constant (QuartzCore's fixed_frag: an attachment or Metal's null texture through a phi) is one value
    // before the texture lowering looks for its argument
    // (only where function constants exist: every other shader keeps the exact IR it was validated with)
    for (bool again = (bool)M.getNamedMetadata("air.function_constants"); again;) {
      again = false;
      for (BasicBlock &bb : *entry) again |= ConstantFoldTerminator(&bb, true);
      {   // blocks no branch reaches (not removeUnreachableBlocks: it also turns what follows a noreturn call, the
          // object stage's llvm.nvvm.exit, into unreachable, which changes every validated object stage)
        SmallPtrSet<BasicBlock *, 32> seen; SmallVector<BasicBlock *, 32> work{&entry->getEntryBlock()};
        while (!work.empty()) { BasicBlock *bb = work.pop_back_val(); if (seen.insert(bb).second) for (BasicBlock *s : successors(bb)) work.push_back(s); }
        SmallVector<BasicBlock *, 8> dead;
        for (BasicBlock &bb : *entry) if (!seen.count(&bb)) dead.push_back(&bb);
        if (!dead.empty()) { DeleteDeadBlocks(dead); again = true; }
      }
      for (BasicBlock &bb : *entry)
        for (PHINode &phi : make_early_inc_range(bb.phis()))
          if (Value *v = phi.hasConstantValue(); v && v != &phi) { phi.replaceAllUsesWith(v); phi.eraseFromParent(); again = true; }
      for (Instruction &I : make_early_inc_range(instructions(entry)))
        // not pointers: the buffer and push lowerings walk the GEPs and casts the arguments became
        if (!isa<PHINode>(I) && !I.mayHaveSideEffects() && !isa<CallInst>(I) && !I.getType()->isPtrOrPtrVectorTy())
          if (Constant *c = ConstantFoldInstruction(&I, M.getDataLayout())) { I.replaceAllUsesWith(c); I.eraseFromParent(); again = true; }
      for (Instruction &I : make_early_inc_range(instructions(entry)))
        if (auto *sel = dyn_cast<SelectInst>(&I))
          if (auto *c = dyn_cast<ConstantInt>(sel->getCondition())) {
            sel->replaceAllUsesWith(c->isZero() ? sel->getFalseValue() : sel->getTrueValue()); sel->eraseFromParent(); again = true;
          }
    }

    // ---- lower air.* calls; refuse everything else that is not NVVM ----
    std::set<std::string> airNames = reachableAir(entry);
    if (X.metalMath && !X.mathKeep.count("div")) preciseDiv(X, entry);
    {
      Lower L(X);
      // array<sampler, n> arguments: a copy of one (memcpy into a local) reads the argument's array, and each load of an
      // entry becomes the selection of its sampler by the index
      for (auto &sa : X.smpArrays) {
        AllocaInst *A = sa.first; const std::vector<Value *> &el = sa.second;
        for (bool again = true; again;) {
          again = false;
          for (User *u : make_early_inc_range(A->users()))
            if (auto *mc = dyn_cast<MemCpyInst>(u); mc && mc->getRawSource()->stripPointerCasts() == A)
              if (auto *dst = dyn_cast<AllocaInst>(mc->getRawDest()->stripPointerCasts())) {
                mc->eraseFromParent(); dst->replaceAllUsesWith(A); dst->eraseFromParent(); again = true; break;
              }
        }
        std::vector<std::pair<Value *, Value *>> work{{A, nullptr}};   // (pointer, entry index or null for entry 0)
        for (size_t w = 0; w < work.size(); ++w) {
          auto [ptr, idx] = work[w];
          for (User *u : make_early_inc_range(ptr->users())) {
            if (auto *c = dyn_cast<CastInst>(u)) { work.push_back({c, idx}); continue; }
            if (auto *g = dyn_cast<GetElementPtrInst>(u); g && g->getPointerOperand() == ptr && !idx) {
              // (0, i[, 0]) over [n x ptr] or [n x {ptr}]
              auto zero = [&](unsigned o) { auto *c = dyn_cast<ConstantInt>(g->getOperand(o)); return c && c->isZero(); };
              if (g->getNumIndices() >= 2 && g->getNumIndices() <= 3 && zero(1) && (g->getNumIndices() == 2 || zero(3))) work.push_back({g, g->getOperand(2)});
              else if (g->getNumIndices() == 2 && zero(1) && zero(2)) work.push_back({g, nullptr});
              continue;
            }
            if (auto *li = dyn_cast<LoadInst>(u); li && li->getType()->isPointerTy()) {
              IRBuilder<> lb(li);
              Value *r = el.back();
              if (!idx) r = el[0];
              else if (auto *ki = dyn_cast<ConstantInt>(idx); ki && ki->getZExtValue() < el.size()) r = el[ki->getZExtValue()];
              else for (size_t k = el.size() - 1; k-- > 0;)
                r = lb.CreateSelect(lb.CreateICmpEQ(idx, ConstantInt::get(idx->getType(), k)), el[k], r);
              if (r->getType() != li->getType()) r = lb.CreatePointerCast(r, li->getType());
              li->replaceAllUsesWith(r); li->eraseFromParent();
            }
          }
        }
      }
      std::vector<CallInst *> calls;
      for (Instruction &I : instructions(entry)) if (auto *ci = dyn_cast<CallInst>(&I)) calls.push_back(ci);
      std::vector<std::string> pending;
      for (CallInst *ci : calls) {
        try { L.call(ci); } catch (Fail &f) { if (f.cat != "intrinsic") throw; pending.push_back(f.msg); }
      }
      for (bool again = true; again;) {   // the samplers' selects, now without users (nested ones last)
        again = false;
        for (auto &kv : L.selInfo)
          if (auto *si = dyn_cast_or_null<SelectInst>(kv.second.sel); si && si->getParent() && si->use_empty()) {
            si->eraseFromParent(); kv.second.sel = nullptr; again = true;
          }
      }
      for (auto &sa : X.smpArrays) {   // the arrays, only written now
        std::vector<Instruction *> dead;
        std::vector<Value *> ws{sa.first};
        bool other = false;
        for (size_t w = 0; w < ws.size(); ++w)
          for (User *u : ws[w]->users()) {
            auto *I = cast<Instruction>(u);
            if (isa<StoreInst>(I) && cast<StoreInst>(I)->getPointerOperand() == ws[w]) dead.push_back(I);
            else if (isa<GetElementPtrInst>(I) || isa<CastInst>(I)) { ws.push_back(I); dead.push_back(I); }
            else if (!isa<IntrinsicInst>(I)) other = true;
            else dead.push_back(I);   // lifetime markers
          }
        if (other) fail("resource", "an array<sampler, n> argument used other than to pick a sampler");
        for (auto it = dead.rbegin(); it != dead.rend(); ++it) (*it)->eraseFromParent();
        sa.first->eraseFromParent();
      }
      // a handle also stored into a local copy of its struct that nothing reads a handle back from (No Man's Sky passes
      // an argument-buffer struct by value; inlined, SROA cannot split the copy, indexed by a variable): dead stores
      auto deadCopy = [](Value *ptr) {
        auto *a = dyn_cast<AllocaInst>(getUnderlyingObject(ptr));
        if (!a) return false;
        SmallVector<Value *, 16> ws{a};
        for (size_t w = 0; w < ws.size(); ++w)
          for (User *u : ws[w]->users()) {
            if (isa<GetElementPtrInst>(u) || isa<CastInst>(u)) { ws.push_back(u); continue; }
            if (auto *l = dyn_cast<LoadInst>(u)) { if (l->getType()->isPointerTy()) return false; continue; }
            if (isa<StoreInst>(u) && cast<StoreInst>(u)->getPointerOperand() == ws[w]) continue;
            if (auto *ii = dyn_cast<IntrinsicInst>(u); ii && ii->isLifetimeStartOrEnd()) continue;
            return false;   // a call, a memcpy out of it, a pointer escaping: it may be read
          }
        return true;
      };
      for (LoadInst *ld : L.dynLoads)
        for (User *u : make_early_inc_range(ld->users()))
          if (auto *st = dyn_cast<StoreInst>(u); st && st->getValueOperand() == ld && deadCopy(st->getPointerOperand()))
            st->eraseFromParent();
      for (LoadInst *ld : L.dynLoads) {
        if (!ld->use_empty()) fail("resource", "a texture or sampler handle from an argument buffer used other than to sample");
        ld->eraseFromParent();
      }
      if (!pending.empty()) {
        std::set<std::string> u(pending.begin(), pending.end()); std::string all;
        for (auto &s : u) all += (all.empty() ? "" : "; ") + s;
        fail("intrinsic", all);
      }
    }
    // the placeholders were consumed by the texture lowering; anything left means a texture escaped into memory
    // a handle stored into a field of a private struct that nothing reads back (MPSNDArray's _MPSNDArrays keeps a null
    // texture2d beside its buffers, PB7 MPSGraph ndArrayConvolution2D; the other fields are read, so SROA keeps the
    // alloca): every access to the alloca is at a constant offset and none overlaps the handle's bytes, so the store is dead
    auto deadSlot = [&](StoreInst *st) {
      const DataLayout &DL = X.M.getDataLayout();
      APInt off(64, 0);
      Value *base = st->getPointerOperand()->stripAndAccumulateConstantOffsets(DL, off, true);
      auto *a = dyn_cast<AllocaInst>(base);
      if (!a) return false;
      int64_t lo = off.getSExtValue(), hi = lo + (int64_t)DL.getTypeStoreSize(st->getValueOperand()->getType());
      SmallVector<std::pair<Value *, int64_t>, 16> ws{{a, 0}};
      for (size_t w = 0; w < ws.size(); ++w)
        for (User *u : ws[w].first->users()) {
          int64_t at = ws[w].second;
          if (auto *g = dyn_cast<GetElementPtrInst>(u)) {
            APInt o(64, 0);
            if (!g->accumulateConstantOffset(DL, o)) return false;
            ws.push_back({g, at + o.getSExtValue()}); continue;
          }
          if (isa<BitCastInst>(u) || isa<AddrSpaceCastInst>(u)) { ws.push_back({u, at}); continue; }
          if (auto *ii = dyn_cast<IntrinsicInst>(u); ii && ii->isLifetimeStartOrEnd()) continue;
          Type *t = nullptr;
          if (auto *l = dyn_cast<LoadInst>(u)) t = l->getType();
          else if (auto *s2 = dyn_cast<StoreInst>(u); s2 && s2->getPointerOperand() == ws[w].first) { if (s2 == st) continue; t = nullptr; }
          else return false;   // a call, a memcpy, the address escaping: it may be read
          if (t) { int64_t e = at + (int64_t)DL.getTypeStoreSize(t); if (at < hi && lo < e) return false; }
        }
      return true;
    };
    for (Function *p : X.placeholder) if (p) {
      for (User *u : make_early_inc_range(p->users())) {
        auto *ci = cast<CallInst>(u);
        for (User *uu : make_early_inc_range(ci->users()))
          if (auto *st = dyn_cast<StoreInst>(uu); st && st->getValueOperand() == ci && deadSlot(st)) st->eraseFromParent();
        if (!ci->use_empty()) {
          bool deadOnly = true;
          for (User *uu : ci->users()) if (!isa<Instruction>(uu) || !cast<Instruction>(uu)->use_empty() || !isa<CastInst>(uu)) deadOnly = false;
          if (!deadOnly) fail("resource", "a texture or sampler handle used as data (argument buffer or stored pointer)");
        }
        for (User *uu : make_early_inc_range(ci->users())) cast<Instruction>(uu)->eraseFromParent();
        ci->eraseFromParent();
      }
      p->eraseFromParent();
    }
    // a buffer array (nvmtl.bufarr) reaches its loads through private memory: with the dead handle stores gone, SROA
    // turns the arrays back into the table's values, so no generic pointer to private memory reaches NVIDIA's compiler
    // (ndArrayConvolution2D kept one in _MPSNDArrays and the GLV compiler faulted on it)
    if (X.bufArr) {
      LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
      PassBuilder pb;
      pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
      pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
      FunctionPassManager fpm;
      fpm.addPass(SROAPass(SROAOptions::PreserveCFG));
      fpm.run(*entry, fam);
      for (Instruction &I : instructions(entry))
        if (auto *ci = dyn_cast<CallInst>(&I); ci && ci->getCalledFunction() && ci->getCalledFunction()->getName().ends_with(".MTL_VISIBLE_FN_REF"))
          fail("resource", "a [[visible]] function called through its reference that the pipeline does not link: " + ci->getCalledFunction()->getName().drop_back(strlen(".MTL_VISIBLE_FN_REF")).str());
      for (Instruction &I : instructions(entry))
        if (auto *a = dyn_cast<AllocaInst>(&I); a && a->getName().starts_with("nvmtl.bufarr"))
          fail("resource", "a buffer array indexed by a variable (its private array of addresses is not resolved yet)");
    }
    linkCurveLib(X);
    linkMathLib(X, entry);
    normalizeAddressSpaces(X, entry);
    {
      // storage-buffer bases and threadgroup globals -> NVIDIA's typed word accesses (lowerWordAccess)
      std::map<Value *, WordBlock> roots;
      for (auto &kv : X.ssboG)
        for (User *u : kv.second->users())
          if (auto *g = dyn_cast<GetElementPtrInst>(u); g && g->getFunction() == entry) roots[g] = {kv.second, 1};
      std::vector<std::pair<GlobalVariable *, GlobalVariable *>> tg;  // original -> [N x i32] retyped
      std::vector<GlobalVariable *> shared;
      for (GlobalVariable &g : M.globals()) if (g.getAddressSpace() == 3 && !g.use_empty()) shared.push_back(&g);
      for (GlobalVariable *g : shared) {
        convertUsersOfConstantsToInstructions({g});
        uint64_t bytes = M.getDataLayout().getTypeAllocSize(g->getValueType());
        auto *at = ArrayType::get(B.getInt32Ty(), (bytes + 3) / 4);
        auto *w = new GlobalVariable(M, at, false, GlobalValue::InternalLinkage, UndefValue::get(at), g->getName() + ".words",
                                     nullptr, GlobalValue::NotThreadLocal, 3);
        w->setAlignment(std::max(Align(4), g->getAlign().valueOrOne()));
        roots[g] = {w, 3}; tg.push_back({g, w});
      }
      lowerWordAccess(X, entry, roots);
      X.sharedBytes = 0;
      for (auto &[g, w0] : tg) {
        if (!g->use_empty()) fail("resource", "threadgroup global " + g->getName() + " still used after lowering");
        const WordBlock &wb = roots.at(g); GlobalVariable *w = wb.g;   // retyped by lowerWordAccess for sub-word stores
        std::string n = g->getName().str();
        g->eraseFromParent(); w->setName(n);
        uint64_t bytes = M.getDataLayout().getTypeAllocSize(w->getValueType());
        bool isPayload = false; for (Res &r : X.res) if (r.kind == "payload" && r.glob == n) isPayload = true;
        if (isPayload) { X.payloadBytes = bytes; X.payload = nullptr; } else X.sharedBytes += bytes;   // the global is gone; its Res keeps the name
        for (Res &r : X.res) if ((r.kind == "shared" || r.kind == "payload") && r.glob == n) { r.bytes = bytes; r.comp = wb.unit == 1 ? "u8" : wb.unit == 2 ? "u16" : ""; }
      }
    }

    gepAggregateAllocas(entry);
    scalarizeReductions(entry);
    cvtHalf(X, entry);

    // ---- drop AIR, set the NVVM target ----
    std::vector<Function *> dead;
    for (Function &F : M) if (&F != entry && (F.use_empty() || F.getName().starts_with("air."))) dead.push_back(&F);
    for (Function *F : dead) { if (!F->use_empty()) fail("legalization", "unlowered use of " + F->getName()); F->eraseFromParent(); }
    for (GlobalVariable &g : make_early_inc_range(M.globals())) if (g.use_empty() && g.getName() != "llvm.used") g.eraseFromParent();
    if (GlobalVariable *u = M.getGlobalVariable("llvm.used")) u->eraseFromParent();
    if (GlobalVariable *u = M.getGlobalVariable("llvm.compiler.used")) u->eraseFromParent();
    std::vector<NamedMDNode *> mds;
    for (NamedMDNode &N : M.named_metadata()) mds.push_back(&N);
    for (NamedMDNode *N : mds) N->eraseFromParent();
    for (Instruction &I : instructions(entry)) {  // AIR's tbaa/alias scopes/loop hints are left as they are; strip debug locs
      I.setDebugLoc(DebugLoc());
    }
    for (GlobalVariable &g : M.globals()) {
      unsigned as = g.getAddressSpace();
      // 5: a ray query (nvmtl.rq, the private global NVIDIA's frontend gives rayQueryEXT)
      if (as != 1 && as != 3 && as != 4 && !(as == 5 && g.getName().starts_with("nvmtl.rq"))) fail("legalization", "global " + g.getName() + " in address space " + Twine(as));
    }
    M.setDataLayout(kDataLayout); M.setTargetTriple(kTriple); M.setSourceFileName("AIR");

    // !glvc.bindings: one entry per GLVC type record, the global at a variable's first record
    std::vector<Metadata *> binds, ifaces;
    // a texture, image or sampler argument the function never uses (QuartzCore's variable_blur_downsample takes a
    // sampler and samples with a constexpr one): its handle global is gone with its uses, and there is nothing to bind
    X.res.erase(std::remove_if(X.res.begin(), X.res.end(), [&](const Res &r) {
      if ((r.kind != "texture" && r.kind != "image" && r.kind != "sampler") || M.getGlobalVariable(r.glob, true)) return false;
      X.notes.push_back(r.kind + " " + std::to_string(r.slot) + " is never used: not bound");
      return true;
    }), X.res.end());
    for (Res &r : X.res) {
      GlobalVariable *g = M.getGlobalVariable(r.glob, true);
      if (!g) fail("legalization", "lost global " + r.glob);
      binds.push_back(ValueAsMetadata::get(g)); ifaces.push_back(ValueAsMetadata::get(g));
      for (unsigned k = 1; k < r.records(); ++k) binds.push_back(nullptr);
    }
    M.getOrInsertNamedMetadata("glvc.epi")->addOperand(MDNode::get(C, {ValueAsMetadata::get(entry)}));
    M.getOrInsertNamedMetadata("glvc.bindings")->addOperand(MDNode::get(C, binds));
    M.getOrInsertNamedMetadata("glvc.interfaces")->addOperand(MDNode::get(C, ifaces));
    // a tessellation evaluation stage's control-point inputs: NVIDIA's props for such a slot add 4,1 and 5,1 to the
    // slot's own (n7 capture 080: {19, 3, 2, 4, 1, 5, 1} for location 0, read per vertex and written as color)
    for (unsigned s : X.patchInSlots) {
      bool merged = false;
      for (Metadata *&m : X.attrProps) {
        auto *pn = cast<MDNode>(m);
        if (mdint(pn->getOperand(0)) != (int64_t)s) continue;
        SmallVector<Metadata *, 8> ops(pn->op_begin(), pn->op_end());
        for (int x : {4, 1, 5, 1}) ops.push_back(ConstantAsMetadata::get(B.getInt32(x)));
        m = MDNode::get(C, ops); merged = true;
      }
      if (!merged) X.prop({(int)s, 4, 1, 5, 1});
    }
    if (X.stage == "mesh")  // NVIDIA lists them by slot
      std::stable_sort(X.attrProps.begin(), X.attrProps.end(), [](Metadata *a, Metadata *b) {
        return mdint(cast<MDNode>(a)->getOperand(0)) < mdint(cast<MDNode>(b)->getOperand(0)); });
    if (!X.attrProps.empty())
      M.getOrInsertNamedMetadata("nvvm.annotations")->addOperand(MDNode::get(C,
          {ValueAsMetadata::get(entry), MDString::get(C, "attribute_properties"), MDNode::get(C, X.attrProps)}));

    // a kernel's switch becomes compare-and-branch: NVIDIA's compiler turns a dense one into a BRX jump table, whose
    // NVuc sections (16, 0x1210) the S3 writer has measured in fragment stages only (kind_known)
    if (X.stage == "kernel") {
      LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
      PassBuilder pb;
      pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
      pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
      FunctionPassManager fpm; fpm.addPass(LowerSwitchPass());
      for (Function &f : M)
        if (!f.isDeclaration()) fpm.run(f, fam);
    }

    // PB7: MPSGraph's conv2D wrote 0 on the RTX 5050 where its two float4 accumulators leave the loop through a merge
    // with zero from the guard that skips the loop (phi [acc, exit], [zeroinitializer, guard]): the accumulators were
    // right at the stores (instrumented) and the same IR computes right with that merge through volatile private
    // memory, without the skip path or without contraction (NVIDIA's compiler, its FFMA chain). Such a merge of a
    // float vector from inside a loop with a constant goes through a volatile private slot: one store on each
    // incoming edge, one load where the phi was.
    if (X.stage == "kernel")
      for (Function &f : M) {
        if (f.isDeclaration()) continue;
        DominatorTree dt(f); LoopInfo li(dt);
        std::vector<PHINode *> merges;
        for (BasicBlock &bb : f)
          for (PHINode &p : bb.phis()) {
            auto *vt = dyn_cast<FixedVectorType>(p.getType());
            if (!vt || !vt->getElementType()->isFloatingPointTy() || li.isLoopHeader(&bb)) continue;
            bool cst = false, fromLoop = false;
            for (Value *v : p.incoming_values()) {
              if (isa<Constant>(v)) cst = true;
              else if (auto *I = dyn_cast<Instruction>(v))
                if (Loop *l = li.getLoopFor(I->getParent()); l && !l->contains(&bb)) fromLoop = true;
            }
            if (cst && fromLoop) merges.push_back(&p);
          }
        for (PHINode *p : merges) {
          IRBuilder<> eb(&*f.getEntryBlock().getFirstInsertionPt());
          AllocaInst *slot = eb.CreateAlloca(p->getType(), nullptr, "nvmtl.loopmerge");
          SmallPtrSet<BasicBlock *, 4> seen;
          for (unsigned i = 0; i < p->getNumIncomingValues(); i++)
            if (seen.insert(p->getIncomingBlock(i)).second)
              IRBuilder<>(p->getIncomingBlock(i)->getTerminator()).CreateStore(p->getIncomingValue(i), slot, true);
          IRBuilder<> lb(&*p->getParent()->getFirstInsertionPt());
          LoadInst *ld = lb.CreateLoad(p->getType(), slot, true);
          ld->takeName(p); p->replaceAllUsesWith(ld); p->eraseFromParent();
        }
      }

    std::string verr; raw_string_ostream vos(verr);
    if (verifyModule(M, &vos)) fail("legalization", "verifier: " + vos.str().substr(0, 400));

    if (io) { raw_string_ostream bs(io->bc); WriteBitcodeToFile(M, bs); }
    if (!out.empty() && out != "-") {
      std::error_code ec; raw_fd_ostream os(out, ec);
      if (ec) fail("stage", "cannot write " + out);
      if (StringRef(out).ends_with(".ll")) M.print(os, nullptr); else WriteBitcodeToFile(M, os);
    }
    if (io && !glvcOpts.templates.empty()) {   // the library writes the GLVC when given the templates
      if (glvcOpts.dpTemplates.empty()) fail("stage", "the GLVC needs --templates and --dp-templates");
      io->glvc = glvcw::build(X, io->bc, glvcOpts);
    }
    if (!glvcPath.empty()) {
      if (glvcOpts.templates.empty() || glvcOpts.dpTemplates.empty()) fail("stage", "--glvc needs --templates and --dp-templates");
      SmallVector<char, 0> bcv; { raw_svector_ostream bs(bcv); WriteBitcodeToFile(M, bs); }
      std::string g = glvcw::build(X, std::string(bcv.data(), bcv.size()), glvcOpts);
      std::error_code ec; raw_fd_ostream os(glvcPath, ec);
      if (ec) fail("stage", "cannot write " + glvcPath);
      os << g;
    }
    // threadgroup memory of the function's own globals, without its [[threadgroup(n)]] arguments (Metal's
    // staticThreadgroupMemoryLength), and the kernel's [[max_total_threads_per_threadgroup]] (0 when it has none)
    uint64_t ownShared = 0;
    for (const Res &r : X.res) if (r.kind == "shared" && !StringRef(r.glob).starts_with("nvmtl.tg.")) ownShared += r.bytes;
    int64_t maxTotalThreads = 0;
    for (unsigned i = 3; i < desc->getNumOperands(); ++i)
      if (auto *pn = dyn_cast_or_null<MDNode>(desc->getOperand(i)); pn && has(pn, "air.max_work_group_size"))   // maxthreads.air
        maxTotalThreads = after(pn, "air.max_work_group_size", 0);
    // ---- reflection ----
    std::string j;
    raw_string_ostream js(j);
    js << "{\"status\":\"ok\",\"entry\":\"" << jsonEsc(entryName) << "\",\"stage\":\"" << X.stage << "\",\"set\":" << X.set
       << ",\"local_size\":[" << X.local[0] << "," << X.local[1] << "," << X.local[2] << "],\"buffer_mask\":" << X.bufferMask
       << ",\"shared_bytes\":" << X.sharedBytes << ",\"own_shared_bytes\":" << ownShared
       << ",\"max_total_threads_per_threadgroup\":" << maxTotalThreads << ",\"uses\":{\"barrier\":" << (X.usesBarrier ? "true" : "false")
       << ",\"shared\":" << (X.usesShared ? "true" : "false") << ",\"num_groups\":" << (X.usesNumGroups ? "true" : "false")
       << ",\"subgroup\":" << (X.usesSubgroup ? "true" : "false") << ",\"discard\":" << (X.usesDiscard ? "true" : "false")
       << ",\"instance\":" << (X.usesInstance ? "true" : "false") << "}";
    if (X.stencilExport) js << ",\"stencil_export\":true";
    if (X.rog) js << ",\"raster_order_groups\":true";
    if (!X.patch.empty()) js << ",\"patch\":\"" << X.patch << "\",\"control_points\":" << X.patchCP;
    if (X.stage == "mesh") js << ",\"mesh\":{\"vertices\":" << X.meshNV << ",\"primitives\":" << X.meshNP << ",\"topology\":\"" << X.meshTopo << "\"}";
    if (X.fetchMask) {  // [[color(n)]] reads: the attachment and the fragment texture slot its copy is bound at
      js << ",\"fetch\":[";
      for (unsigned i = 0, k = 0; i < 8; ++i) if (X.fetchMask >> i & 1) js << (k++ ? "," : "") << "{\"color\":" << i << ",\"slot\":" << X.fetchSlot[i] << "}";
      js << "]";
    }
    js << ",\"resources\":[";
    for (size_t i = 0; i < X.res.size(); ++i) {
      Res &r = X.res[i];
      js << (i ? "," : "") << "{\"kind\":\"" << r.kind << "\",\"global\":\"" << r.glob << "\",\"set\":" << r.set << ",\"binding\":" << r.binding
         << ",\"slot\":" << r.slot << ",\"bytes\":" << r.bytes << ",\"dim\":\"" << r.dim << "\",\"comp\":\"" << r.comp << "\",\"depth\":"
         << (r.depth ? "true" : "false") << ",\"readonly\":" << (r.readonly ? "true" : "false") << ",\"words\":[" << r.words[0] << "," << r.words[1] << "]}";
    }
    js << "],\"arguments\":" << argReflection(cast<MDNode>(desc->getOperand(2)));
    js << ",\"air_intrinsics\":[";
    { size_t i = 0; for (auto &s : airNames) js << (i++ ? "," : "") << "\"" << s << "\""; }
    js << "]";
    if (linkAuto) {   // the locations of the varyings this function uses, in the order it declares them
      js << ",\"links\":[";
      for (size_t i = 0; i < X.linkOrder.size(); ++i) js << (i ? "," : "") << "{\"name\":\"" << jsonEsc(X.linkOrder[i]) << "\",\"location\":" << X.link[X.linkOrder[i]] << "}";
      js << "]";
      if (io) for (auto &n : X.linkOrder) io->links += (io->links.empty() ? "" : ",") + n + "=" + std::to_string(X.link[n]);
    }
    if (X.stage == "fragment") js << ",\"fragment_twin\":" << fragmentTwin(M, entry, X.fragIn, outputMask, io ? &io->info : nullptr, X.dualSource);
    if (X.stage == "vertex" && !X.patch.empty()) {
      js << ",\"patch_inputs\":" << patchReads(M, X.patchInSize, io ? &io->info : nullptr);
      if (io) { io->info.patch_kind = X.patch == "quad" ? 2 : 1; io->info.patch_control_points = X.patchCP; }
    }
    if (io) {
      static const std::map<std::string, int> sk = {{"kernel", AIR2NVVM_KERNEL}, {"vertex", AIR2NVVM_VERTEX}, {"fragment", AIR2NVVM_FRAGMENT},
                                                     {"mesh", AIR2NVVM_MESH}, {"object", AIR2NVVM_OBJECT}};
      io->info.stage = sk.at(X.stage);
      for (int i = 0; i < 3; ++i) io->info.local[i] = X.local[i];
      io->info.shared_bytes = X.sharedBytes;
      io->info.own_shared_bytes = ownShared;
      io->info.max_total_threads = maxTotalThreads;
      io->info.fetch_mask = (uint8_t)X.fetchMask;
      io->info.viewport_index = X.viewportIndex;
      io->info.stencil_export = X.stencilExport;
      io->info.raster_order_groups = X.rog;
      for (unsigned i = 0; i < 8; ++i) io->info.fetch_slot[i] = (uint8_t)X.fetchSlot[i];
    }
    js << ",\"notes\":[";
    for (size_t i = 0; i < X.notes.size(); ++i) js << (i ? "," : "") << "\"" << jsonEsc(X.notes[i]) << "\"";
    js << "]}";
    js.flush();
    if (io) io->reflect = j;
    if (!reflectPath.empty()) { std::error_code ec; raw_fd_ostream os(reflectPath, ec); os << j << "\n"; }
    if (classify) llvm::outs() << j << "\n";
    return 0;
  } catch (Fail &f) {
    if (io) { io->error = "[" + f.cat + "] " + f.msg; return 2; }
    if (classify) {
      llvm::outs() << "{\"status\":\"refused\",\"stage\":\"" << stageForJson << "\",\"category\":\"" << f.cat << "\",\"message\":\"" << jsonEsc(f.msg) << "\"}\n";
      return 0;
    }
    errs() << "air2nvvm: [" << f.cat << "] " << f.msg << "\n";
    return 2;
  }
  catch (std::exception &e) {   // std::stoul of a bad option value
    if (io) { io->error = std::string("[stage] bad option value: ") + e.what(); return 2; }
    errs() << "air2nvvm: [stage] bad option value: " << e.what() << "\n";
    return 2;
  }
}

}  // namespace a2n

using namespace a2n;

#ifndef AIR2NVVM_NO_MAIN
int main(int argc, char **argv) { return run(argc, argv, nullptr); }
#endif
extern "C" int air2nvvm_translate(const void *air, size_t air_len, int argc, const char *const *argv, struct air2nvvm_out *out) {
  memset(out, 0, sizeof *out);
  if (!air || !air_len || argc < 0 || (argc && !argv)) return AIR2NVVM_BAD_ARGS;
  std::vector<const char *> a;
  a.push_back("air2nvvm");
  for (int i = 0; i < argc; ++i) a.push_back(argv[i]);
  Io io; io.data = (const char *)air; io.len = air_len;
  int rc = run((int)a.size(), a.data(), &io);
  if (rc) { out->error = dupBytes(io.error); return AIR2NVVM_REFUSED; }
  out->bitcode = (uint8_t *)dupBytes(io.bc); out->bitcode_len = io.bc.size();
  out->reflect = dupBytes(io.reflect);
  out->info = io.info;
  if (!io.links.empty() && !(out->links = dupBytes(io.links))) { air2nvvm_out_free(out); return AIR2NVVM_NO_MEMORY; }
  if (!io.glvc.empty()) { out->glvc = (uint8_t *)dupBytes(io.glvc); out->glvc_len = io.glvc.size(); }
  if (!out->bitcode || !out->reflect || (!io.glvc.empty() && !out->glvc)) { air2nvvm_out_free(out); return AIR2NVVM_NO_MEMORY; }
  return AIR2NVVM_OK;
}

extern "C" void air2nvvm_out_free(struct air2nvvm_out *out) {
  free(out->bitcode); free(out->glvc); free(out->reflect); free(out->error); free(out->links);
  memset(out, 0, sizeof *out);
}
