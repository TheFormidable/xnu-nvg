#include "common.h"

namespace a2n {
// outputMask: the pipeline's fragmentOutputMask (4 bits per render target, component c of target t at bit 4t + c; pb32:
// the color write mask of each attachment within its format's components). NVIDIA's compiler drops the writes it
// excludes and then whatever only fed them, and the vertex stage's dead outputs follow the inputs still read (pb32 c002:
// a red-green mask leaves the z and w of every varying dead), so the twin is computed the same way
std::string fragmentTwin(Module &M, Function *entry, const std::map<unsigned, Ctx::FragIn> &fragIn, uint32_t outputMask,
                                air2nvvm_info *info, bool dualSource) {
  std::unique_ptr<Module> c = CloneModule(M);
  for (Function &f : *c) {
    if (!f.getName().starts_with("llvm.nvvm.write.render.target.comp.")) continue;
    for (User *u : make_early_inc_range(f.users())) {
      auto *call = dyn_cast<CallInst>(u);
      auto *rt = call ? dyn_cast<ConstantInt>(call->getArgOperand(0)) : nullptr, *cp = call ? dyn_cast<ConstantInt>(call->getArgOperand(1)) : nullptr;
      if (rt && cp && rt->getZExtValue() < 8 && !(outputMask >> (4 * rt->getZExtValue() + cp->getZExtValue()) & 1)) call->eraseFromParent();
    }
  }
  {
    LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
    PassBuilder pb;
    pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
    ModulePassManager mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O2);
    mpm.run(*c, mam);
  }
  std::map<unsigned, unsigned> reads;   // slot -> components
  unsigned fragCoord = 0, pointCoord = 0, builtins = 0;
  for (Function &f : *c) {
    StringRef nm = f.getName();
    bool attr = nm.starts_with("llvm.nvvm.read.attribute."), sreg = nm == "llvm.nvvm.read.sreg.i32";
    if (!attr && !sreg) continue;
    for (User *u : f.users()) {
      auto *call = dyn_cast<CallInst>(u);
      if (!call || call->use_empty()) continue;
      auto arg = [&](unsigned i) { auto *ci = dyn_cast<ConstantInt>(call->getArgOperand(i)); return ci ? (int64_t)ci->getZExtValue() : -1; };
      if (sreg) { if (arg(0) == 2) builtins |= 4; continue; }   // sample index
      int64_t kind = arg(0), slot = arg(1);
      unsigned n = call->getType()->isVectorTy() ? cast<FixedVectorType>(call->getType())->getNumElements() : 1;
      // lane for lane, as NVIDIA's compiler scalarizes: Apple's AIR does gl_FragCoord.xy + v as a 4-wide add and keeps
      // .xy (Graphite's fragments, research/webgl/msl): counting that add as reading z and w gave a twin with the
      // position's z live, and the driver refused the real pipeline's fresh keys (bisect2, pb32d deadOutputMask)
      unsigned m = n > 1 ? usedComponents(call, n, 0, true) : 1;
      if (!m) continue;
      if (kind == 0 && slot == 0) fragCoord |= m;
      else if (kind == 4 && slot == 7) pointCoord |= m;
      else if (kind == 2 && slot == 17) builtins |= 1;
      else if (kind == 2 && slot == 4) builtins |= 8;
      else if (kind == 2 && slot == 2) builtins |= 2;   // primitive id (NVG_S3_TWIN_PRIMITIVE_ID)
      else if (kind == 2 && slot == 5) builtins |= 16;
      else if (kind == 0 && slot >= 55 && slot <= 57) builtins |= 512;    // NVG_S3_TWIN_BARY
      else if (kind == 0 && slot >= 52 && slot <= 54) builtins |= 1024;   // NVG_S3_TWIN_BARY_NOPERSP
      else if ((kind == 0 || kind == 4 || kind == 10) && slot >= (int64_t)kUserSlotBase) reads[(unsigned)slot] |= m;
      else fail("legalization", "fragment twin: attribute read (" + Twine(kind) + ", " + Twine(slot) + ") of no known input");
    }
  }
  // what the fragment does besides its colour outputs, after the optimizer (dead writes gone): the donation's twin does it
  // too (native/inproc/nvg_s3_twin.h NVG_S3_TWIN_WRITES_DEPTH 32, _WRITES_SAMPLE_MASK 64, _DISCARDS 128)
  for (Function &f : *c) {
    StringRef nm = f.getName();
    if (f.use_empty()) continue;
    if (nm == "llvm.nvvm.write.frag.depth") builtins |= 32;
    else if (nm == "llvm.nvvm.write.coverage") builtins |= 64;
    else if (nm == "llvm.nvvm.discard.fragment") builtins |= 128;
  }
  if (dualSource) builtins |= 256;   // NVG_S3_TWIN_DUAL_SOURCE: the twin writes color(0) index(1) too
  (void)entry;
  std::string j; raw_string_ostream js(j);
  js << "{\"inputs\":[";
  bool first = true;
  for (auto &[slot, m] : reads) {
    auto it = fragIn.find(slot);
    if (it == fragIn.end()) fail("legalization", "fragment twin: slot " + Twine(slot) + " read but not an input");
    js << (first ? "" : ",") << "{\"location\":" << slot - kUserSlotBase << ",\"size\":" << it->second.size << ",\"read\":" << m
       << ",\"type\":" << it->second.type << ",\"interp\":" << it->second.interp << ",\"aux\":" << (it->second.centroid ? 1 : 0) << "}";
    first = false;
    if (info) {
      if (info->n_twin >= 32) fail("legalization", "fragment twin: more than 32 inputs read");
      info->twin[info->n_twin++] = {(uint8_t)(slot - kUserSlotBase), (uint8_t)it->second.size, (uint8_t)m, (uint8_t)it->second.type,
                                    (uint8_t)it->second.interp, (uint8_t)(it->second.centroid ? 1 : 0)};
    }
  }
  if (info) { info->has_twin = 1; info->frag_coord = (uint8_t)fragCoord; info->point_coord = (uint8_t)pointCoord; info->builtins = builtins; }
  js << "],\"frag_coord\":" << fragCoord << ",\"point_coord\":" << pointCoord << ",\"builtins\":" << builtins << "}";
  return js.str();
}

// ---- tessellation evaluation reads (the donation's evaluation twin, native/inproc/nvg_s3_tess.h) ----
// The keys of a tessellated pipeline follow what the evaluation stage reads live of the control points the stage before it
// writes (pb52: tezw), as the fragment twin follows the fragment's reads. Which components survive is read the same way, from
// an optimized clone of the module: each remaining control point attribute read (kind 0, a user slot, a vertex index) and the
// components its users extract.
std::string patchReads(Module &M, const std::map<unsigned, unsigned> &sizes, air2nvvm_info *info) {
  std::unique_ptr<Module> c = CloneModule(M);
  {
    LoopAnalysisManager lam; FunctionAnalysisManager fam; CGSCCAnalysisManager cam; ModuleAnalysisManager mam;
    PassBuilder pb;
    pb.registerModuleAnalyses(mam); pb.registerCGSCCAnalyses(cam); pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam); pb.crossRegisterProxies(lam, fam, cam, mam);
    ModulePassManager mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O2);
    mpm.run(*c, mam);
  }
  std::map<unsigned, unsigned> reads;   // slot -> components
  for (Function &f : *c) {
    if (!f.getName().starts_with("llvm.nvvm.read.attribute.")) continue;
    for (User *u : f.users()) {
      auto *call = dyn_cast<CallInst>(u);
      if (!call || call->use_empty()) continue;
      auto *kind = dyn_cast<ConstantInt>(call->getArgOperand(0)), *slot = dyn_cast<ConstantInt>(call->getArgOperand(1));
      if (!kind || !slot || kind->getZExtValue() != 0 || slot->getZExtValue() < kUserSlotBase) continue;
      unsigned sl = (unsigned)slot->getZExtValue();
      auto it = sizes.find(sl);
      if (it == sizes.end()) fail("legalization", "tessellation evaluation reads: slot " + Twine(sl) + " is no control point field");
      unsigned n = call->getType()->isVectorTy() ? cast<FixedVectorType>(call->getType())->getNumElements() : 1;
      unsigned m = n > 1 ? usedComponents(call, n, 0, true) : 1;
      if (m) reads[sl] |= m;
    }
  }
  std::string j; raw_string_ostream js(j);
  js << "[";
  bool first = true;
  for (auto &[slot, m] : reads) {
    unsigned size = sizes.at(slot);
    js << (first ? "" : ",") << "{\"location\":" << slot - kUserSlotBase << ",\"size\":" << size << ",\"read\":" << m << "}";
    first = false;
    if (info) {
      if (info->n_patch >= 16) fail("legalization", "tessellation evaluation reads: more than 16 control point fields");
      info->patch[info->n_patch++] = {(uint8_t)(slot - kUserSlotBase), (uint8_t)size, (uint8_t)m};
    }
  }
  js << "]";
  return js.str();
}

}  // namespace a2n
