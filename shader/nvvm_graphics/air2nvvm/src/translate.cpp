#include "translation.h"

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
  Options o;
  std::string stageForJson;
  try {
    parseOptions(argc, argv, io, o);
    std::unique_ptr<Module> Mp = loadModule(o.in, o.entryName, *ownC, io);
    if (!o.tileArg.empty()) {
      unsigned w = 0, h = 0;
      if (sscanf(o.tileArg.c_str(), "%ux%u", &w, &h) != 2 || !w || !h) fail("stage", "--tile WxH");
      lowerTileFunction(*Mp, o.entryName, w, h, o.samples);
    } else if (o.infoLocal)   // reflection only (static samplers): no tile size is known or matters
      lowerTileFunction(*Mp, o.entryName, 32, 32, o.samples, true);
    std::unique_ptr<Ctx> X = std::make_unique<Ctx>(*Mp);
    retagTensorArgs(*Mp);
    Translation t(o, io, *X);
    try {
      t.setup();
      t.specializeConstants();
      t.runStaticInitializers();
      t.lowerVisibleTables();
      t.lowerIntersectionTables();
      t.emitEntry();
      t.emitOutputs();
      t.lowerTensorOps();
      t.inlineAll();
      t.lowerImageblocks();
      t.lowerStaticSamplers();
      t.prepareGlobals();
      t.foldConstantBranches();
      t.lowerAirCalls();
      t.promoteTensorDescriptors();
      t.dropHandles();
      t.resolveBufferArrays();
      t.lowerMemory();
      t.dropAir();
      t.emitMetadata();
      t.finishKernel();
      t.writeModule();
      t.writeReflection();
    } catch (...) { stageForJson = t.stageForJson; throw; }
    return 0;
  } catch (Fail &f) {
    if (io) { io->error = "[" + f.cat + "] " + f.msg; return 2; }
    if (o.classify) {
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
