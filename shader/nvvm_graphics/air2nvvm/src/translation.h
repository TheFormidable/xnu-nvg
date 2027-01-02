// One translation: the command line (Options) and the phases that turn the AIR entry into the NVVM module, in the
// order run() (translate.cpp) calls them. The state they share is the members below; the rest lives in Ctx.
#pragma once
#include "lower.h"
#include "glvc.h"

namespace a2n {

struct Options {
  std::string in, out = "-", entryName, reflectPath, linkArg, localArg, tgArg, fcArg, buffersArg, ssboArg, visibleArg, stageInArg, tileArg, glvcPath, colorMapArg;
  bool linkAuto = false, classify = false, fcDefault = false, texHeap = false, heapRaw = false, metalMath = true, slotMirror = false, infoLocal = false;
  std::set<std::string> mathKeep;
  int setOverride = -1, tablePush = -1;
  unsigned staticSmpBase = kStaticSmpBase, amplification = 1, samples = 1;
  uint32_t outputMask = 0xffffffffu;  // --output-mask: the pipeline's fragmentOutputMask, for the fragment twin
  glvcw::Opts glvcOpts;
};
void parseOptions(int argc, const char *const *argv, Io *io, Options &o);

struct Translation {
  Options &o; Io *io; Ctx &X;
  Module &M = X.M; LLVMContext &C = X.C; IRBuilder<> &B = X.B;
  Translation(Options &o, Io *io, Ctx &x) : o(o), io(io), X(x) {}

  std::map<std::string, std::string> fcByName;   // --fc name=value (Metal's named constants)
  std::set<unsigned> fcDefaulted;  // constants --fc-default compiled as 0: not "defined" for is_function_constant_defined
  std::map<GlobalVariable *, unsigned> fcIndex;
  MDNode *desc = nullptr, *outs = nullptr, *ins = nullptr;
  Function *air = nullptr, *entry = nullptr;
  CallInst *call = nullptr;
  std::vector<Value *> args;
  std::set<std::string> airNames;
  std::string stageForJson;
  int nextId = 0;
  bool kernel = false, vs = false, fs = false, ms = false, os = false, mo = false;

  void setup();
  void specializeConstants();
  void runStaticInitializers();
  void lowerVisibleTables();
  void lowerIntersectionTables();
  void emitEntry();
  void emitOutputs();
  void lowerTensorOps();   // bodies for __tensorops_impl_* (lower_tensor.cpp)
  void promoteTensorDescriptors();
  void inlineAll();
  void lowerImageblocks();
  void lowerStaticSamplers();
  void prepareGlobals();
  void foldConstantBranches();
  void lowerAirCalls();
  void dropHandles();
  void resolveBufferArrays();
  void lowerMemory();
  void dropAir();
  void emitMetadata();
  void finishKernel();
  void retypeAllocaGeps();
  void exactIntExp2();
  void writeModule();
  void writeReflection();

  Value *argument(MDNode *n, unsigned idx, const std::string &kind, Type *ty);
  Value *resourceArg(MDNode *n, const std::string &kind, Type *ty);
  Value *computeArg(MDNode *n, const std::string &kind, Type *ty);
  Value *meshArg(MDNode *n, const std::string &kind, Type *ty);
  Value *vertexArg(MDNode *n, const std::string &kind, Type *ty);
  Value *fragmentArg(MDNode *n, const std::string &kind, Type *ty);
  Value *patchArg(MDNode *n, const std::string &kind, Type *ty);
  Value *meshLocal();
  Value *meshIndex();
  Value *meshGroups();
  Value *meshGroup();
  MDNode *fcGate(MDNode *n, unsigned at, bool &present);
};

// [[buffer]] tensor arguments are read as buffers holding their descriptor (lower_tensor.cpp)
void retagTensorArgs(Module &M);

}  // namespace a2n
