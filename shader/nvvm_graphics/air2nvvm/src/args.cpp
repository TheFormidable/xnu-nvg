// The command line (and the library's argument list) into Options.
#include "translation.h"

namespace a2n {

void parseOptions(int argc, const char *const *argv, Io *io, Options &o) {
  auto &in = o.in; auto &out = o.out; auto &entryName = o.entryName; auto &reflectPath = o.reflectPath; auto &linkArg = o.linkArg; auto &localArg = o.localArg; auto &tgArg = o.tgArg; auto &fcArg = o.fcArg; auto &colorMapArg = o.colorMapArg; auto &buffersArg = o.buffersArg; auto &ssboArg = o.ssboArg; auto &visibleArg = o.visibleArg; auto &stageInArg = o.stageInArg; auto &tileArg = o.tileArg; auto &glvcPath = o.glvcPath; auto &linkAuto = o.linkAuto; auto &classify = o.classify; auto &fcDefault = o.fcDefault; auto &texHeap = o.texHeap; auto &heapRaw = o.heapRaw; auto &metalMath = o.metalMath; auto &slotMirror = o.slotMirror; auto &infoLocal = o.infoLocal; auto &mathKeep = o.mathKeep; auto &setOverride = o.setOverride; auto &tablePush = o.tablePush; auto &staticSmpBase = o.staticSmpBase; auto &amplification = o.amplification; auto &samples = o.samples; auto &outputMask = o.outputMask; auto &glvcOpts = o.glvcOpts;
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
    else if (a == "--color-map") colorMapArg = next();   // the attachment each [[color(n)]] output goes to, n = 0..7; 8: none
    else if (a == "--stage-in") stageInArg = next();   // a:loc:fmt:off:buf,... l:buf:stride:step:rate,... i:buf:type (space or ; separated)
    else if (a == "--reflect") reflectPath = next();
    else if (a == "--glvc") glvcPath = next();
    else if (a == "--templates") glvcOpts.templates = next();
    else if (a == "--dp-templates") glvcOpts.dpTemplates = next();
    else if (a == "--opt") glvcOpts.opt = next();
    else if (a == "--arch") glvcOpts.arch = next();   // the card's NVVM_ARCH_*; none: the templates' (RTX 50)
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
}

}  // namespace a2n
