// The translation's setup: the options into Ctx, the entry function and its stage.
#include "translation.h"

namespace a2n {

void Translation::setup() {
  auto &entryName = o.entryName; auto &linkArg = o.linkArg; auto &localArg = o.localArg; auto &tgArg = o.tgArg; auto &fcArg = o.fcArg; auto &buffersArg = o.buffersArg; auto &ssboArg = o.ssboArg; auto &stageInArg = o.stageInArg; auto &linkAuto = o.linkAuto; auto &texHeap = o.texHeap; auto &heapRaw = o.heapRaw; auto &metalMath = o.metalMath; auto &slotMirror = o.slotMirror; auto &infoLocal = o.infoLocal; auto &mathKeep = o.mathKeep; auto &setOverride = o.setOverride; auto &tablePush = o.tablePush; auto &staticSmpBase = o.staticSmpBase; auto &amplification = o.amplification; auto &samples = o.samples; auto &glvcOpts = o.glvcOpts;
  auto splitList = [](StringRef s, auto fn) {
    for (StringRef rest = s; !rest.empty();) { auto [item, tail] = rest.split(','); rest = tail; auto [k, v] = item.rsplit('='); fn(k.str(), v.str()); }
  };
  splitList(linkArg, [&](std::string k, std::string v) { X.link[k] = std::stoul(v); });
  // a library call without templates writes no GLVC, only the reflection (NVGMetal's static samplers, argument
  // reflection, function info): varying locations exist only in the GLVC, so the ones no --link gives are placed as
  // --link-auto would, not refused (14th K1: caps' quads pipeline, "no --link location for varying
  // generated(5colorDv4_f)", from such a call on its vertex function)
  X.preBlackwell = !glvcOpts.arch.empty();
  X.reflectOnly = io && glvcOpts.templates.empty();
  X.linkAuto = linkAuto || X.reflectOnly;
  splitList(tgArg, [&](std::string k, std::string v) { X.tgLen[std::stoul(k)] = std::stoul(v); });
     // --fc name=value (Metal's named constants): resolved below by air.function_constants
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
  desc = nullptr;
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
  X.tablePush = tablePush; X.slotMirror = slotMirror; X.colorMapArg = o.colorMapArg;
  X.allSsbo = buffersArg == "ssbo";
  for (StringRef rest = ssboArg; !rest.empty();) { auto [item, tail] = rest.split(','); rest = tail; if (!item.empty()) X.ssboIdx.insert(std::stoul(item.str())); }
  air = cast<Function>(cast<ValueAsMetadata>(desc->getOperand(0))->getValue());
  outs = X.stage == "kernel" ? nullptr : cast<MDNode>(desc->getOperand(1));
  ins = cast<MDNode>(desc->getOperand(2));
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
        if (nm.starts_with("air.write_imageblock_slice_to_texture_2d") && c->arg_size() >= 9) {   // (..., lod, i1, access)
          auto *k = dyn_cast<ConstantInt>(c->getArgOperand(c->arg_size() - 3));
          if (!k || !k->isZero()) X.tableN = std::max(X.tableN, kTableEntries + 1);
          continue;
        }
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
}

}  // namespace a2n
