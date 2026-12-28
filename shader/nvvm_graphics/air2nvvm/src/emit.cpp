// The outputs: bitcode, GLVC and the reflection JSON.
#include "translation.h"
#include "glvc.h"

namespace a2n {

void Translation::writeModule() {
  auto &out = o.out; auto &glvcPath = o.glvcPath; auto &glvcOpts = o.glvcOpts;
  // from the module as written: the library's other kernels may have asked for tensor cores, this one only if it calls them
  for (const Function &f : M)
    if (f.getName().starts_with("nv.coopmat.muladd.") && !f.use_empty()) X.usesCooperativeMatrix = true;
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
}

void Translation::writeReflection() {
  auto &entryName = o.entryName; auto &reflectPath = o.reflectPath; auto &linkAuto = o.linkAuto; auto &classify = o.classify; auto &outputMask = o.outputMask;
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
     << ",\"subgroup\":" << (X.usesSubgroup ? "true" : "false")
     << (X.usesCooperativeMatrix ? ",\"cooperative_matrix\":true" : "") << ",\"discard\":" << (X.usesDiscard ? "true" : "false")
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
    static const auto &sk = *new const std::map<std::string, int>{{"kernel", AIR2NVVM_KERNEL}, {"vertex", AIR2NVVM_VERTEX}, {"fragment", AIR2NVVM_FRAGMENT},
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
}

}  // namespace a2n
