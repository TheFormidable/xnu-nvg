// air2nvvm: Metal AIR -> NVVM SOLID graphics IR, as an LLVM-to-LLVM transformation.
// v1 (research branch). No Mesa, no NIR, no SPIR-V, no NAK.
//
// Input : AIR as Apple's Metal toolchain writes it: a .metallib, a wrapped .air bitcode file, raw
//         bitcode or LLVM text. One entry function is translated (--entry, or the module's only one).
// Output: an NVVM SOLID module (bitcode, or text with -o x.ll) in the direct form documented in
//         ../CONTRACT.md: NVIDIA's own intrinsics for stage I/O, textures, surfaces and SIMD groups,
//         native LLVM loads/stores/atomics for Metal buffers and threadgroup memory. The shader body
//         keeps its LLVM instructions; only air.* calls, arguments and address spaces are rewritten.
//         --reflect writes the resource layout as JSON; tools/air2glvc.py turns both into a GLVC that
//         NVIDIA's GLVDeserializeGLVC + GLVCompileNVVMIRToUCode compile. --glvc out.glvc --templates DIR
//         --dp-templates DIR [--opt N] [--tess spacing,order] writes that GLVC itself, with the device template's
//         dp/cgopts (what air2glvc.py + dp_template.py apply write, byte for byte: tools/check_glvc_writer.sh).
//
// Resource ABI (the NVMTL plugin's, PR #36 nvmtl_air_nir_abi.h): set S binding 640 holds the
// buffer-address table (31 x u64, stride 8), [[buffer(n)]] is entry n; textures 32+n (sampled or
// read), 480+n (write / read_write), samplers 160+n; constexpr samplers 176+k. A kernel reads 48
// bytes of push constants (threads_per_grid, thread_base, threadgroup_base, threadgroups_per_grid).
// S is 0 for kernels and vertex functions, 1 for fragment functions (--set overrides).
//
// Errors are classified (--classify prints one JSON line instead of failing): stage, metadata,
// resource, intrinsic, legalization. Unsupported constructs are refused, never guessed.
#pragma once
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DebugInfo.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include <mutex>
#include "llvm/IR/InlineAsm.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/SHA256.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Analysis/ConstantFolding.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/IR/ReplaceConstant.h"
#include "llvm/Transforms/Utils/Local.h"
#include "llvm/Transforms/Scalar/SROA.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Analysis/Utils/Local.h"
#include "llvm/IR/CFG.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/Transforms/Utils/Cloning.h"
#include "llvm/Transforms/Utils/LowerSwitch.h"
#include "llvm/Passes/PassBuilder.h"
#include "../air2nvvm_api.h"
#include <array>
#include "llvm/Linker/Linker.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include "../../../../metal/core/nvg_icb_gpu.h"  // the ICB record layout NVGMetal reads (M12 phase 2)

using namespace llvm;

namespace a2n {


const char *const kDataLayout =
    "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-"
    "i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8";
const char *const kTriple = "nvsass-nvidia-spirv";
const unsigned kUserSlotBase = 19;  // location N -> attribute slot 19+N (measured)
const unsigned kTableBinding = 640, kTableEntries = 31, kPushWords = 12;
const unsigned kStencilPushWord = 7;   // the stencil export bit of the draw (nvg_render.h NVG_STENCIL_PUSH_WORD)
const unsigned kTexBase = 32, kImgBase = 480, kSmpBase = 160, kStaticSmpBase = 176;
// [[color(n)]] inputs (framebuffer fetch): NVMTL's input attachment n at set 3, binding 192 + n
const unsigned kFetchSet = 3, kFetchBase = 192;

struct Fail { std::string cat, msg; };

[[noreturn]] inline void fail(const std::string &cat, const Twine &m) { throw Fail{cat, m.str()}; }
std::string mdstr(const Metadata *m);
bool isInt(const Metadata *m);
int64_t mdint(const Metadata *m);
bool has(const MDNode *n, StringRef s);
bool intValue(const Metadata *m, int64_t &v);
int64_t after(const MDNode *n, StringRef key, int64_t dflt = -1);
std::string afterStr(const MDNode *n, StringRef key);
std::string structMembers(const MDNode *st, int depth = 0);
std::string argReflection(const MDNode *args);
std::string jsonEsc(const std::string &s);

// ---- resources (the reflection; tools/air2glvc.py builds the GLVC records from it, in this order) ----
struct Res {
  std::string kind;   // table | ssbo | push | texture | image | sampler | shared | payload | input_attachment
  std::string glob;   // the module global it binds
  unsigned set = 0, binding = 0, slot = 0, bytes = 0;
  std::string dim, comp;  // texture/image: 1d 2d 3d cube 1darray 2darray cubearray 2dms 2dmsarray buffer; f i u
  bool depth = false, readonly = false;
  uint64_t words[2] = {0, 0};  // constexpr sampler state
  unsigned records() const {
    return kind == "push" ? 1 + 12 : kind == "table" || kind == "ssbo" ? 3 : kind == "shared" || kind == "payload" || kind == "texheap" || kind == "smpheap" || kind == "imgheap" ? 2 : 1;
  }
};

// dyn: a texture or sampler handle loaded from memory (an argument buffer): its heap index is read at run time from
// the low word the handle was loaded from (MetalTest's argument-buffer ABI, n7g argumentOracle)
struct TexInfo { std::string dim, comp; bool depth = false, storage = false, heap = false, null = false; unsigned slot = 0; Value *handleGlobal = nullptr;
                 LoadInst *dyn = nullptr;
                 SelectInst *sel = nullptr; TexInfo *selT = nullptr, *selF = nullptr; };   // a sampler picked by a condition (S10)

struct Ctx {
  Module &M; LLVMContext &C; IRBuilder<> B;
  std::string stage;  // kernel | vertex | fragment
  unsigned set = 0;
  unsigned local[3] = {1, 1, 1};
  std::map<unsigned, unsigned> tgLen;
  // a kernel's [[stage_in]] (MTLStageInputOutputDescriptor, --stage-in): attribute location -> format, offset, buffer;
  // buffer -> stride, step function, step rate; the index buffer of the Indexed steps (buffer, MTLIndexType)
  struct StageAttr { unsigned fmt, off, buf; }; struct StageLayout { unsigned stride, step, rate; };
  std::map<unsigned, StageAttr> stageAttr; std::map<unsigned, StageLayout> stageLayout; int stageIndexBuf = -1; unsigned stageIndexType = 0;
  bool stageInAny = false;   // reflection only (--info-local without --stage-in): a [[stage_in]] attribute reads as 0, its code is never run
  std::map<unsigned, std::string> fcVal;
  unsigned amplification = 1;  // --amplification: the pipeline's vertex amplification count
  unsigned samples = 1;        // --samples: the pipeline's rasterSampleCount (get_num_samples() in a fragment)
  std::map<std::string, unsigned> link;
  std::vector<Metadata *> attrProps;
  // a post-tessellation vertex function ([[patch(quad, n)]]): NVIDIA's tessellation evaluation stage
  std::string patch; unsigned patchCP = 0;
  std::vector<unsigned> patchInSlots;
  std::map<unsigned, unsigned> patchInSize;   // slot -> components of the control point field read there
  // a fragment stage's user inputs by attribute slot: vector size, type (0 f32, 1 i32, 2 u32), interpolation (0 smooth,
  // 1 flat, 2 noperspective), centroid; for the S3 graphics key twin (native/inproc/nvg_s3_twin.h, pb21-pb24)
  struct FragIn { unsigned size, type, interp; bool centroid; };
  std::map<unsigned, FragIn> fragIn;  // the control-point attribute slots it reads
  std::vector<Res> res;
  Function *entry = nullptr;
  GlobalVariable *table = nullptr, *push = nullptr;
  // [[buffer(n)]] ABI: the NVMTL address table at binding 640 (default), or, as MetalTest's SPIR-V route binds a
  // buffer it can address directly, a storage buffer at set S binding n (--buffers ssbo, or --ssbo n,..)
  bool allSsbo = false; std::set<unsigned> ssboIdx;
  std::map<unsigned, GlobalVariable *> ssboG;
  std::map<unsigned, GlobalVariable *> texG, imgG, smpG;
  std::map<std::string, GlobalVariable *> sheapG;   // storage heaps (set 2 binding 2) by image type
  bool viewportIndex = false;  // the function writes [[viewport_array_index]] (its pipeline takes setViewports' array)
  unsigned fetchBase = 0, fetchMask = 0, fetchSlot[8] = {};  // [[color(n)]] reads: their texture slots start at fetchBase
  // --tex-heap: MetalTest's sampled-texture ABI. A [[texture(n)]] read without write access is a descriptor of the
  // bindless heap at set 2 binding 0 (one image[] variable per image type), indexed by the low 17 bits of address-table
  // entry 64+n (0 selects 1), exactly as its SPIR-V translator writes it (n7g: textureRead, sampleTexel). The table then
  // covers entry 64+n: tableN entries.
  bool texHeap = false; unsigned tableN = kTableEntries;
  // --table-push W (NVGMetal's object functions, M11): the address table is not set S binding 640 but device memory whose
  // address is push words W, W+1 (nvg_render.h NVG_OBJECT_PUSH_TABLE); [[buffer(n)]] = a global load of entry n. The
  // proprietary driver hands the task stage a wrong set 3 table (K1 rondas 45-53); push words reach it.
  int tablePush = -1;
  // --heap-index raw (NVG Binding ABI v2, NVGMetal): a heap index is used as read, 0 being "no resource" that the heap
  // never writes (a handle 0 is the application's error, as in Metal). Default: MetalTest's form, where 0 selects 1.
  bool heapRaw = false;
  std::string colorMapArg;   // --color-map (entry_outputs.cpp)
  // a library call without templates: reflection only, no GLVC (NVGMetal's static samplers, argument reflection, function
  // info); a texture an argument buffer holds takes the heap path there too, whichever ABI compiles it later (14th K1:
  // probe_argbuf_tex failed in NVGMTLTextures' reflection call, which passes no --heap-index)
  bool reflectOnly = false;
  // Metal precision (MSL 4.1, 8.4): precise air.* math and plain fdiv go through mathlib/metal_math.c (correctly
  // rounded div/sqrt/rsqrt, <= 4-6 ulp transcendentals, <= 1 ulp half); --math approx keeps the bare MUFU lowering
  bool metalMath = true;
  std::set<std::string> mathKeep;  // --math-keep fn,..: these keep the MUFU lowering (div = the shader's fdiv)
  // binding of constexpr sampler k: 176+k in NVMTL; MetalTest's translator puts them elsewhere (n7g: 160 in a shader
  // without sampler arguments), so build_payload.py passes the binding its SPIR-V declares (--static-sampler-base)
  unsigned staticSmpBase = kStaticSmpBase;
  bool slotMirror = false;   // --slot-mirror (M11 object functions): texture/storage slot n at binding base + 127 - n, sampler n < 16 at 160 + 15 - n
  std::map<std::string, GlobalVariable *> heapG; std::map<unsigned, Value *> heapH;
  GlobalVariable *smpHeap = nullptr;  // sampler[] at set 2 binding 1: samplers an argument buffer selects
  std::map<int, TexInfo> resById;  // placeholder id -> texture / sampler
  Function *placeholder[8] = {};
  bool bufArr = false;   // a [[buffer(L)]] array was given as a private array of addresses (nvmtl.bufarr)
  std::map<std::string, Value *> cache;
  uint32_t bufferMask = 0;
  bool usesTensors = false, usesCooperativeMatrix = false;   // lower_tensor.cpp
  bool usesBarrier = false, usesShared = false, usesNumGroups = false, usesSubgroup = false, usesDiscard = false, usesInstance = false, dualSource = false, stencilExport = false, rog = false;
  unsigned sharedBytes = 0;
  // a mesh function (Metal mesh<V, P, NV, NP, topology>): the attribute slot of each vertex and primitive member index
  // (air.mesh_type_info, linked by name like a vertex output), the maximum counts and the topology (point, line, triangle)
  std::map<unsigned, unsigned> meshVtxSlot, meshPrimSlot;
  unsigned meshNV = 0, meshNP = 0, meshClip = 0; std::string meshTopo;
  // an object function (Metal [[object]], NVIDIA's task stage, model 5267): its payload (also a mesh function's
  // [[payload]] argument) and the threadgroup words mesh_grid_properties sets
  GlobalVariable *payload = nullptr; unsigned payloadBytes = 0; bool grid = false;
  // interpolant<T, ...> fragment inputs (pull-model interpolation): a placeholder global per input, read by the
  // air.interpolate_* calls at their own place in the pixel
  struct Interp { unsigned slot, k; bool half; };
  std::map<GlobalVariable *, Interp> interpG;
  void taskGrid(Value *x, Value *y, Value *z) {
    auto wt = decl("llvm.nvvm.write.mesh.task.i32", B.getVoidTy(), {i32(), i32()});
    B.CreateCall(wt, {B.getInt32(4), B.CreateMul(B.CreateMul(x, y), z)});
    B.CreateCall(wt, {B.getInt32(8), x}); B.CreateCall(wt, {B.getInt32(12), y}); B.CreateCall(wt, {B.getInt32(16), z});
  }
  std::vector<std::string> notes;
  std::vector<std::pair<AllocaInst *, std::vector<Value *>>> smpArrays;   // array<sampler, n> arguments: their entries

  Ctx(Module &m) : M(m), C(m.getContext()), B(m.getContext()) {}
  Type *i32() { return B.getInt32Ty(); }
  Type *f32() { return B.getFloatTy(); }

  FunctionCallee decl(const std::string &n, Type *ret, ArrayRef<Type *> args, bool readnone = false) {
    FunctionCallee f = M.getOrInsertFunction(n, FunctionType::get(ret, args, false));
    if (auto *fn = dyn_cast<Function>(f.getCallee())) { fn->addFnAttr(Attribute::NoUnwind); if (readnone) fn->setDoesNotAccessMemory(); }
    return f;
  }
  static std::string suffix(Type *t) {
    if (auto *vt = dyn_cast<FixedVectorType>(t)) return "v" + std::to_string(vt->getNumElements()) + suffix(vt->getElementType());
    if (t->isFloatTy()) return "f32";
    if (t->isIntegerTy(32)) return "i32";
    fail("legalization", "attribute type not 32-bit");
  }
  // llvm.nvvm.read.attribute.<ty>(i32 kind, i32 slot, i32 0, i32 undef, i32 undef)
  Value *readAttr(Type *ty, unsigned kind, unsigned slot) {
    auto f = decl("llvm.nvvm.read.attribute." + suffix(ty), ty, {i32(), i32(), i32(), i32(), i32()});
    cast<Function>(f.getCallee())->setOnlyReadsMemory();
    return B.CreateCall(f, {B.getInt32(kind), B.getInt32(slot), B.getInt32(0), UndefValue::get(i32()), UndefValue::get(i32())});
  }
  // a per-control-point input of a tessellation evaluation stage, as NVIDIA's lowering reads it (n7 capture 080):
  // llvm.nvvm.read.attribute.<ty>(i32 kind, i32 slot, i32 0, i32 vertex, i32 undef)
  Value *readAttrAt(Type *ty, unsigned kind, unsigned slot, Value *vertex) {
    auto f = decl("llvm.nvvm.read.attribute." + suffix(ty), ty, {i32(), i32(), i32(), i32(), i32()});
    cast<Function>(f.getCallee())->setOnlyReadsMemory();
    return B.CreateCall(f, {B.getInt32(kind), B.getInt32(slot), B.getInt32(0), vertex, UndefValue::get(i32())});
  }
  void writeAttr(Value *v, unsigned kind, unsigned slot) {
    auto f = decl("llvm.nvvm.write.attribute." + suffix(v->getType()), B.getVoidTy(), {i32(), i32(), i32(), i32(), i32(), v->getType()});
    B.CreateCall(f, {B.getInt32(kind), B.getInt32(slot), B.getInt32(0), UndefValue::get(i32()), UndefValue::get(i32()), v});
  }
  // a mesh output, as NVIDIA's lowering writes one (pb30 and its CPU lowering of the same SPIR-V with the driver's request):
  // llvm.nvvm.write.attribute.<ty>(i32 0, i32 slot, i32 0, i32 vertex-or-primitive, i32 0, v)
  void writeAttrAt(Value *v, unsigned slot, Value *at) {
    auto f = decl("llvm.nvvm.write.attribute." + suffix(v->getType()), B.getVoidTy(), {i32(), i32(), i32(), i32(), i32(), v->getType()});
    B.CreateCall(f, {B.getInt32(0), B.getInt32(slot), B.getInt32(0), at, B.getInt32(0), v});
  }
  Value *sreg(unsigned n) { return B.CreateCall(decl("llvm.nvvm.read.sreg.i32", i32(), {i32()}, true), {B.getInt32(n)}); }
  // an interpolation offset as NVIDIA's lowering packs it for read.attribute kind 10 (CPU oracles 15-dic, interpolateAtOffset
  // and interpolateAtSample): x and y in 1/16 pixel, 4 bits each, at bits 8 and 24
  Value *ipaOffset(Value *x16, Value *y16) {
    auto bfi = decl("llvm.nvvm.bfi.i32", i32(), {i32(), i32(), i32(), i32()}, true);
    Value *a = B.CreateCall(bfi, {B.getInt32(0), x16, B.getInt32(8), B.getInt32(4)});
    return B.CreateCall(bfi, {a, y16, B.getInt32(24), B.getInt32(4)});
  }
  // the offset of sample s: the driver's sample-position byte in constant bank 0 at offset s (x low nibble, y high)
  Value *sampleIpaOffset(Value *s) {
    Value *b = B.CreateZExt(B.CreateCall(decl("llvm.nvvm.load.constant.i8.i32", B.getInt8Ty(), {i32(), i32(), i32()}, true),
                                         {B.getInt32(0), B.getInt32(0), s}), i32());
    return ipaOffset(b, B.CreateLShr(b, 4));
  }
  // a <3 x i32> system value as NVIDIA's lowering reads it: three sregs, then its nv.glv.adjust_* pseudo-op
  Value *sreg3(unsigned base, const char *adjust) {
    std::string key = std::string("sreg3.") + std::to_string(base);
    if (cache.count(key)) return cache[key];
    IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
    Value *v = UndefValue::get(FixedVectorType::get(i32(), 3));
    for (unsigned i = 0; i < 3; ++i) v = B.CreateInsertElement(v, sreg(base + i), i);
    if (adjust) v = B.CreateCall(decl(adjust, v->getType(), {v->getType()}), {v});
    return cache[key] = v;
  }
  // a load from a descriptor-backed addrspace(4) global (table, push words, texture/sampler handles) the way NVIDIA's
  // lowering writes it: nv.glv.load_<ty>_p4_i(ptr, 0, INT_MAX, 0, 0, undef). A plain LLVM load of these
  // `constant undef` globals is folded to undef by the optimizer at glvOptLevel 1-3 (the driver uses 2), which
  // deletes everything that depends on it.
  Value *ldc(Type *t, Value *p) {
    std::string sfx = t->isIntegerTy(64) ? "i64" : t->isIntegerTy(32) ? "i" : "";
    if (sfx.empty()) fail("legalization", "descriptor load of an unsupported type");
    auto f = decl("nv.glv.load_" + sfx + "_p4_i", t, {p->getType(), i32(), i32(), i32(), i32(), i32()});
    return B.CreateCall(f, {p, B.getInt32(0), B.getInt32(0x7fffffff), B.getInt32(0), B.getInt32(0), UndefValue::get(i32())});
  }
  // element i of a struct { [N x T] } descriptor global through NVIDIA's access chain, as its lowering addresses
  // push constants and uniform blocks: nv.glv.accesschain._p4_<T>._p4.<Struct>.3_i(base, %Struct undef, 0, 0, i)
  Value *chain(GlobalVariable *g, Type *elt, Value *i) {
    auto *st = cast<StructType>(g->getValueType());
    std::string n = "nv.glv.accesschain._p4_" + std::string(elt->isIntegerTy(64) ? "i64" : "i") + "._p4." + st->getName().str() + ".3_i";
    auto f = decl(n, g->getType(), {g->getType(), st, i32(), i32(), i32()});
    return B.CreateCall(f, {g, UndefValue::get(st), B.getInt32(0), B.getInt32(0), i});
  }
  // &g->member0[i] as a GEP instruction: only the storage-buffer base (lowerWordAccess turns every access through
  // it into NVIDIA's accesschain form). Descriptors themselves are always addressed with nv.glv.accesschain: with the
  // record words the ICD resolves (glvc_splice.py records) it compiles to the driver's own constant-bank reads, where
  // a GEP became a global load (CONTRACT.md §11e).
  Value *gep3(GlobalVariable *g, unsigned i) {
    return B.Insert(GetElementPtrInst::CreateInBounds(g->getValueType(), g, {B.getInt32(0), B.getInt32(0), B.getInt32(i)}));
  }
  // [[buffer(n)]] as a storage buffer { uint v[]; } at set S binding n: its base address, as the argument's type
  Value *ssboBase(unsigned n, Type *ptrTy, bool readonly) {
    GlobalVariable *&g = ssboG[n];
    if (!g) {
      auto *ty = StructType::create(C, {ArrayType::get(i32(), 0)}, "NVMTLBuf" + std::to_string(n));
      g = new GlobalVariable(M, ty, false, GlobalValue::InternalLinkage, UndefValue::get(ty), "nvmtl.buf." + std::to_string(n),
                             nullptr, GlobalValue::NotThreadLocal, 1);
      Res r; r.kind = "ssbo"; r.glob = g->getName().str(); r.set = set; r.binding = n; r.slot = n; r.readonly = readonly; res.push_back(r);
    } else if (!readonly) {
      for (Res &r : res) if (r.glob == g->getName()) r.readonly = false;
    }
    bufferMask |= 1u << n;
    Value *p = gep3(g, 0);
    if (cast<PointerType>(ptrTy)->getAddressSpace() == 1) return p;
    return B.CreateAddrSpaceCast(p, ptrTy);  // constant (2): retyped to addrspace(1) with everything else below
  }
  // push constants as the 12-member block MetalTest's SPIR-V declares (metal2vulkan_dispatch_region): one record
  // per member, so the location the ICD assigns each member (record word 29) can be carried over member by member
  Value *pushWord(unsigned i) {
    if (!push) {
      auto *ty = StructType::create(C, std::vector<Type *>(kPushWords, i32()), "NVMTLPush");
      push = new GlobalVariable(M, ty, true, GlobalValue::InternalLinkage, UndefValue::get(ty), "nvmtl.push", nullptr,
                                GlobalValue::NotThreadLocal, 4);
      Res r; r.kind = "push"; r.glob = push->getName().str(); r.bytes = 4 * kPushWords; res.push_back(r);
    }
    for (Res &r : res) if (r.kind == "push") r.slot |= 1u << i;  // members read (record "used" flags)
    auto *st = cast<StructType>(push->getValueType());
    auto f = decl("nv.glv.accesschain._p4_i._p4." + st->getName().str() + ".2_i", push->getType(), {push->getType(), st, i32(), i32()});
    return ldc(i32(), B.CreateCall(f, {push, UndefValue::get(st), B.getInt32(0), B.getInt32(i)}));
  }
  void ensureTable() {
    if (table) return;
    if (tablePush >= 0) fail("resource", "a texture or levels entry of the address table: the table is in memory (--table-push), not set 3");
    auto *ty = StructType::create(C, {ArrayType::get(B.getInt64Ty(), tableN)}, "NVMTLTable");
    table = new GlobalVariable(M, ty, true, GlobalValue::InternalLinkage, UndefValue::get(ty), "nvmtl.table", nullptr,
                               GlobalValue::NotThreadLocal, 4);
    Res r; r.kind = "table"; r.glob = table->getName().str(); r.set = set; r.binding = kTableBinding; r.bytes = 8 * tableN;
    res.push_back(r);
  }
  GlobalVariable *heapGlobal(const TexInfo &t) {
    std::string key = t.dim + t.comp + (t.depth ? "d" : "");
    GlobalVariable *&g = heapG[key];
    if (!g) {
      auto *ty = ArrayType::get(i32(), 0);
      g = new GlobalVariable(M, ty, true, GlobalValue::InternalLinkage, UndefValue::get(ty), "nvmtl.heap." + key, nullptr,
                             GlobalValue::NotThreadLocal, 4);
      Res r; r.kind = "texheap"; r.glob = g->getName().str(); r.set = 2; r.binding = 0; r.slot = t.slot;
      r.dim = t.dim; r.comp = t.comp; r.depth = t.depth; res.push_back(r);
    }
    return g;
  }
  // element idx of a heap ([0 x i32] descriptor array). The chain takes the pointee type as its second operand, as
  // every chain of mode 3 does: without it gpucomp drops the array index (stride 0) and every texture reads heap
  // entry 0 (round 12's n12; SASS now equals the driver's)
  Value *heapAt(GlobalVariable *g, Value *idx) {
    auto *aty = g->getValueType();
    auto f = decl("nv.glv.accesschain._p4_i._p4_a0_i.3_i", g->getType(), {g->getType(), aty, i32(), i32()});
    return ldc(i32(), B.CreateCall(f, {g, UndefValue::get(aty), B.getInt32(0), idx}));
  }
  // the heap descriptor of a sampled texture (--tex-heap), read once at the top of the entry
  Value *heapHandle(const TexInfo &t) {
    auto it = heapH.find(t.slot);
    if (it != heapH.end()) return it->second;
    GlobalVariable *g = heapGlobal(t);
    ensureTable();
    IRBuilder<>::InsertPointGuard guard(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
    Value *w = B.CreateTrunc(ldc(B.getInt64Ty(), chain(table, B.getInt64Ty(), B.getInt32(64 + t.slot))), i32());
    Value *idx = B.CreateAnd(w, B.getInt32(0x1ffff));
    if (!heapRaw) idx = B.CreateSelect(B.CreateICmpEQ(idx, B.getInt32(0)), B.getInt32(1), idx);
    return heapH[t.slot] = heapAt(g, idx);
  }
  // a handle an argument buffer holds (TexInfo::dyn), at the current insertion point: the low word of the 64-bit
  // value it was loaded from is the heap index, as MetalTest's SPIR-V translator reads it (n7g argumentOracle): a
  // texture's low 17 bits (0 selects 1) in the image heap at set 2 binding 0, a sampler's low 11 bits in the sampler
  // heap at set 2 binding 1. The driver's SASS reads the latter from constant bank 3 (record word 28 = 3).
  Value *dynHandle(const TexInfo &t, Value *lod = nullptr) {
    Value *w = B.CreateLoad(i32(), t.dyn->getPointerOperand());
    if (t.dim == "sampler") {
      if (!smpHeap) {
        auto *ty = ArrayType::get(i32(), 0);
        smpHeap = new GlobalVariable(M, ty, true, GlobalValue::InternalLinkage, UndefValue::get(ty), "nvmtl.smpheap", nullptr,
                                     GlobalValue::NotThreadLocal, 4);
        Res r; r.kind = "smpheap"; r.glob = smpHeap->getName().str(); r.set = 2; r.binding = 1; r.dim = "sampler"; res.push_back(r);
      }
      return heapAt(smpHeap, B.CreateAnd(w, B.getInt32(0x7ff)));
    }
    Value *idx = B.CreateAnd(w, B.getInt32(0x1ffff));
    if (t.storage) return heapAt(storageHeap(t), lod ? B.CreateAdd(idx, B.CreateZExtOrTrunc(lod, i32())) : idx);
    if (!heapRaw) idx = B.CreateSelect(B.CreateICmpEQ(idx, B.getInt32(0)), B.getInt32(1), idx);
    return heapAt(heapGlobal(t), idx);
  }
  // a write / read_write texture's descriptor at level lod: its level-0 storage view sits at heap index idx (set 2
  // binding 2) and level k at idx + k (nvg_args_heap_texture_levels); idx is word [slot] of the levels table that
  // entry 31 of the address table points to. The record words of that heap binding are resolved by the measured
  // rules (desc kind 0x30, layout word 19/20 = 0x82000: pb41sto, 14-dic).
  GlobalVariable *storageHeap(const TexInfo &t) {
    if (!heapRaw) fail("resource", "the heap's storage images need NVGMetal's heap (--heap-index raw)");
    // vertex: pb41v (GPU, 14-dic) measured word 42 = 0x82000 there too, the layout's word 15 (rule "layout f")
    // mesh: pb41m (GPU, 15-dic) measured the same words (model 5268 rules, the vertex ones on the same layout)
    if (stage == "object")
      fail("resource", "the heap's storage images in an object function: no record rules are measured for that stage");
    std::string key = t.dim + t.comp;
    GlobalVariable *&g = sheapG[key];
    if (!g) {
      auto *ty = ArrayType::get(i32(), 0);
      g = new GlobalVariable(M, ty, true, GlobalValue::InternalLinkage, UndefValue::get(ty), "nvmtl.sheap." + key, nullptr,
                             GlobalValue::NotThreadLocal, 4);
      Res r; r.kind = "imgheap"; r.glob = g->getName().str(); r.set = 2; r.binding = 2; r.slot = t.slot;
      r.dim = t.dim; r.comp = t.comp; res.push_back(r);
    }
    return g;
  }
  Value *storageLevelHandle(const TexInfo &t, Value *lod) {
    if (t.dyn) return dynHandle(t, lod);   // an argument buffer's texture: its heap index + lod
    GlobalVariable *g = storageHeap(t);
    if (tableN <= kTableEntries) fail("resource", "levels table: the address table was sized before the level access was seen");
    ensureTable();
    Value *a = ldc(B.getInt64Ty(), chain(table, B.getInt64Ty(), B.getInt32(kTableEntries)));
    Value *p = B.CreateIntToPtr(a, PointerType::get(C, 1));
    Value *idx = B.CreateLoad(i32(), B.CreateInBoundsGEP(i32(), p, B.getInt32(t.slot)));
    return heapAt(g, B.CreateAdd(idx, B.CreateZExtOrTrunc(lod, i32())));
  }
  // a kernel's [[stage_in]] attribute (air.stage_in, air.location_index L), fetched as Metal's stage-in does: the
  // element of thread_position_in_grid.x (or .y; through the index buffer for the Indexed steps; / the step rate) of
  // its buffer's layout, converted from the attribute's MTLAttributeFormat to the argument's type. The buffer is the
  // address table's entry, as [[buffer(n)]]; missing components read as Metal's (0, 0, 0, 1)
  Value *stageIn(MDNode *n, Type *ty) {
    int loc = -1;
    for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i)
      if (auto *s = dyn_cast<MDString>(n->getOperand(i)); s && s->getString() == "air.location_index")
        if (auto *c = mdconst::dyn_extract<ConstantInt>(n->getOperand(i + 1))) loc = (int)c->getZExtValue();
    auto at = stageAttr.find((unsigned)loc);
    if (stageInAny && loc >= 0 && at == stageAttr.end()) return Constant::getNullValue(ty);
    if (loc < 0 || at == stageAttr.end()) fail("stage", "kernel [[stage_in]] attribute " + Twine(loc) + " has no stageInputDescriptor attribute");
    auto ly = stageLayout.find(at->second.buf);
    if (ly == stageLayout.end()) fail("stage", "stageInputDescriptor buffer " + Twine(at->second.buf) + " has no layout");
    // the format: components, bytes each, kind (0 float, 1 half, 2 unorm, 3 snorm, 4 uint, 5 sint)
    struct F { unsigned n, bytes, kind; };
    static const auto &fmts = *new const std::map<unsigned, F>{
      {1, {2, 1, 4}}, {2, {3, 1, 4}}, {3, {4, 1, 4}}, {4, {2, 1, 5}}, {5, {3, 1, 5}}, {6, {4, 1, 5}},
      {7, {2, 1, 2}}, {8, {3, 1, 2}}, {9, {4, 1, 2}}, {10, {2, 1, 3}}, {11, {3, 1, 3}}, {12, {4, 1, 3}},
      {13, {2, 2, 4}}, {14, {3, 2, 4}}, {15, {4, 2, 4}}, {16, {2, 2, 5}}, {17, {3, 2, 5}}, {18, {4, 2, 5}},
      {19, {2, 2, 2}}, {20, {3, 2, 2}}, {21, {4, 2, 2}}, {22, {2, 2, 3}}, {23, {3, 2, 3}}, {24, {4, 2, 3}},
      {25, {2, 2, 1}}, {26, {3, 2, 1}}, {27, {4, 2, 1}}, {28, {1, 4, 0}}, {29, {2, 4, 0}}, {30, {3, 4, 0}}, {31, {4, 4, 0}},
      {32, {1, 4, 5}}, {33, {2, 4, 5}}, {34, {3, 4, 5}}, {35, {4, 4, 5}}, {36, {1, 4, 4}}, {37, {2, 4, 4}}, {38, {3, 4, 4}}, {39, {4, 4, 4}},
      {45, {1, 1, 4}}, {46, {1, 1, 5}}, {47, {1, 1, 2}}, {48, {1, 1, 3}}, {49, {1, 2, 4}}, {50, {1, 2, 5}}, {51, {1, 2, 2}}, {52, {1, 2, 3}},
      {53, {1, 2, 1}}};
    // the packed 32-bit formats (MTLAttributeFormat 40 Int1010102Normalized, 41 UInt1010102Normalized, 42
    // UChar4Normalized_BGRA): one word, its fields to floats as Metal's vertex fetch does (PB7)
    const unsigned fmtv = at->second.fmt;
    // 54 FloatRG11B10 and 55 FloatRGB9E5: unsigned small floats, three components (w reads 1)
    const bool packed = fmtv == 40 || fmtv == 41 || fmtv == 42 || fmtv == 54 || fmtv == 55;
    auto fi = fmts.find(fmtv);
    if (!packed && fi == fmts.end()) fail("unsupported", "kernel stage-in attribute format " + Twine(fmtv) + " is not fetched yet");
    const F f = packed ? F{4, 4, 0} : fi->second;
    // the element index
    Value *gid = sreg3(44, "nv.glv.adjust_workgroup_id"), *sz = sreg3(41, "nv.glv.adjust_workgroup_size"), *lid = sreg3(38, "nv.glv.adjust_local_id");
    Value *base = UndefValue::get(gid->getType());
    for (unsigned i = 0; i < 3; ++i) base = B.CreateInsertElement(base, pushWord(3 + i), i);
    Value *pos = B.CreateAdd(B.CreateAdd(B.CreateMul(gid, sz), lid), base);
    const unsigned step = ly->second.step;   // MTLStepFunction: 0 constant, 5 X, 6 Y, 7 X indexed, 8 Y indexed
    Value *idx;
    if (step == 0) idx = B.getInt32(0);
    else if (step >= 5 && step <= 8) {
      idx = B.CreateExtractElement(pos, step == 5 || step == 7 ? 0 : 1);
      if (step >= 7) {
        if (stageIndexBuf < 0) fail("stage", "an Indexed stage-in step without an index buffer");
        Type *it = stageIndexType == 1 ? i32() : B.getInt16Ty();   // MTLIndexType: 0 uint16, 1 uint32
        Value *ib = tableEntry((unsigned)stageIndexBuf, PointerType::get(C, 1));
        idx = B.CreateZExt(B.CreateLoad(it, B.CreateGEP(it, ib, idx)), i32());
      }
      if (ly->second.rate > 1) idx = B.CreateUDiv(idx, B.getInt32(ly->second.rate));
    } else fail("stage", "stage-in step function " + Twine(step) + " in a kernel");
    Value *bp = tableEntry(at->second.buf, PointerType::get(C, 1));
    Value *off = B.CreateAdd(B.CreateMul(B.CreateZExt(idx, B.getInt64Ty()), B.getInt64(ly->second.stride)), B.getInt64(at->second.off));
    Value *ep = B.CreateGEP(B.getInt8Ty(), bp, off);
    Type *ct = f.kind <= 1 ? (f.kind == 0 ? f32() : (Type *)B.getHalfTy()) : (Type *)IntegerType::get(C, 8 * f.bytes);
    Type *et = ty->getScalarType();
    unsigned k = ty->isVectorTy() ? cast<FixedVectorType>(ty)->getNumElements() : 1;
    Value *out = k > 1 ? (Value *)UndefValue::get(ty) : nullptr, *one = nullptr;
    Value *pk[4] = {};
    if (packed) {
      if (!et->isFloatingPointTy()) fail("stage", "stage-in attribute " + Twine(loc) + ": a normalized format for an integer argument");
      auto *w = B.CreateLoad(i32(), ep);
      w->setAlignment(Align(4));
      for (unsigned c = 0; c < 4; ++c) {
        if ((fmtv == 54 || fmtv == 55) && c == 3) { pk[c] = ConstantFP::get(f32(), 1.0); continue; }
        if (fmtv == 55) {   // 9-bit mantissas sharing the exponent in bits 27-31: m * 2^(e - 24)
          Value *m = B.CreateAnd(B.CreateLShr(w, B.getInt32(9 * c)), B.getInt32(0x1ff));
          Value *scale = B.CreateBitCast(B.CreateShl(B.CreateAdd(B.CreateLShr(w, B.getInt32(27)), B.getInt32(103)), B.getInt32(23)), f32());
          pk[c] = B.CreateFMul(B.CreateUIToFP(m, f32()), scale);
          continue;
        }
        if (fmtv == 54) {   // r, g: 5-bit exponent + 6-bit mantissa (bits 0-10, 11-21); b: 5 + 5 (bits 22-31)
          const unsigned mb = c == 2 ? 5 : 6;
          Value *v = B.CreateAnd(B.CreateLShr(w, B.getInt32(11 * c)), B.getInt32((1u << (mb + 5)) - 1));
          Value *e = B.CreateLShr(v, B.getInt32(mb)), *m = B.CreateAnd(v, B.getInt32((1u << mb) - 1));
          Value *frac = B.CreateShl(m, B.getInt32(23 - mb));
          Value *biased = B.CreateSelect(B.CreateICmpEQ(e, B.getInt32(31)), B.getInt32(255), B.CreateAdd(e, B.getInt32(112)));
          Value *normal = B.CreateBitCast(B.CreateOr(B.CreateShl(biased, B.getInt32(23)), frac), f32());
          Value *tiny = B.CreateFMul(B.CreateUIToFP(m, f32()), ConstantFP::get(f32(), std::ldexp(1.0, -14 - (int)mb)));
          pk[c] = B.CreateSelect(B.CreateICmpEQ(e, B.getInt32(0)), tiny, normal);
          continue;
        }
        if (fmtv == 42) {   // bytes b, g, r, a in memory
          Value *b = B.CreateAnd(B.CreateLShr(w, B.getInt32(8 * (c == 0 ? 2 : c == 2 ? 0 : c))), B.getInt32(0xff));
          pk[c] = B.CreateFMul(B.CreateUIToFP(b, f32()), ConstantFP::get(f32(), 1.0 / 255.0));
          continue;
        }
        const unsigned bits = c == 3 ? 2 : 10, sh = 10 * c;
        if (fmtv == 41) {
          Value *b = B.CreateAnd(B.CreateLShr(w, B.getInt32(sh)), B.getInt32((1u << bits) - 1));
          pk[c] = B.CreateFMul(B.CreateUIToFP(b, f32()), ConstantFP::get(f32(), 1.0 / double((1u << bits) - 1)));
        } else {   // signed fields: shift up to the sign bit, arithmetic shift down
          Value *b = B.CreateAShr(B.CreateShl(w, B.getInt32(32 - sh - bits)), B.getInt32(32 - bits));
          pk[c] = B.CreateBinaryIntrinsic(Intrinsic::maxnum, B.CreateFMul(B.CreateSIToFP(b, f32()), ConstantFP::get(f32(), 1.0 / double((1u << (bits - 1)) - 1))),
                                         ConstantFP::get(f32(), -1.0));
        }
      }
    }
    for (unsigned c = 0; c < k; ++c) {
      Value *e;
      if (packed && c < 4) {
        e = pk[c];
        if (e->getType() != et) e = et->getPrimitiveSizeInBits() > 32 ? B.CreateFPExt(e, et) : B.CreateFPTrunc(e, et);
      } else if (c < f.n) {
        auto *li = B.CreateLoad(ct, B.CreateGEP(ct, ep, B.getInt64(c)));
        li->setAlignment(Align(f.bytes));
        e = li;
        const double mx = std::ldexp(1.0, 8 * (int)f.bytes - (f.kind == 3 ? 1 : 0)) - 1;
        if (f.kind == 2) e = B.CreateFMul(B.CreateUIToFP(e, f32()), ConstantFP::get(f32(), 1.0 / mx));
        else if (f.kind == 3) e = B.CreateBinaryIntrinsic(Intrinsic::maxnum, B.CreateFMul(B.CreateSIToFP(e, f32()), ConstantFP::get(f32(), 1.0 / mx)), ConstantFP::get(f32(), -1.0));
        // to the argument's element type
        if (et->isFloatingPointTy()) {
          if (f.kind == 4) e = B.CreateUIToFP(e, et);
          else if (f.kind == 5) e = B.CreateSIToFP(e, et);
          else if (e->getType() != et) e = et->getPrimitiveSizeInBits() > e->getType()->getPrimitiveSizeInBits() ? B.CreateFPExt(e, et) : B.CreateFPTrunc(e, et);
        } else {
          if (f.kind >= 4) e = f.kind == 5 ? B.CreateSExtOrTrunc(e, et) : B.CreateZExtOrTrunc(e, et);
          else fail("stage", "stage-in attribute " + Twine(loc) + ": a float format for an integer argument");
        }
      } else {
        if (!one) one = et->isFloatingPointTy() ? (Value *)ConstantFP::get(et, 1.0) : (Value *)ConstantInt::get(et, 1);
        e = c == 3 ? one : Constant::getNullValue(et);
      }
      out = k > 1 ? B.CreateInsertElement(out, e, uint64_t(c)) : e;
    }
    return out;
  }
  Value *tableEntry(unsigned n, Type *ptrTy) {
    if (n >= kTableEntries) fail("resource", "[[buffer(" + Twine(n) + ")]] beyond the 31-entry address table");
    bufferMask |= 1u << n;
    if (tablePush >= 0) {   // the table's address from two push words (read once at the top of the entry), entry n from memory
      Value *&base = cache["table.push"];
      if (!base) {
        IRBuilder<>::InsertPointGuard g(B); B.SetInsertPoint(&entry->getEntryBlock(), entry->getEntryBlock().getFirstInsertionPt());
        Value *lo = B.CreateZExt(pushWord((unsigned)tablePush), B.getInt64Ty()), *hi = B.CreateZExt(pushWord((unsigned)tablePush + 1), B.getInt64Ty());
        base = B.CreateIntToPtr(B.CreateOr(lo, B.CreateShl(hi, 32)), PointerType::get(C, 1));
      }
      Value *a = B.CreateAlignedLoad(B.getInt64Ty(), B.CreateInBoundsGEP(B.getInt64Ty(), base, B.getInt32(n)), Align(8));
      return B.CreateIntToPtr(a, ptrTy);
    }
    ensureTable();
    Value *a = ldc(B.getInt64Ty(), chain(table, B.getInt64Ty(), B.getInt32(n)));
    return B.CreateIntToPtr(a, ptrTy);
  }
  GlobalVariable *handleGlobal(std::map<unsigned, GlobalVariable *> &m, const std::string &kind, unsigned slot, const TexInfo *ti) {
    auto it = m.find(slot);
    if (it != m.end()) return it->second;
    unsigned base = kind == "texture" ? kTexBase : kind == "image" ? kImgBase : kSmpBase;
    auto *g = new GlobalVariable(M, i32(), true, GlobalValue::InternalLinkage, UndefValue::get(i32()),
                                 "nvmtl." + kind + "." + std::to_string(slot), nullptr, GlobalValue::NotThreadLocal, 4);
    Res r; r.kind = kind; r.glob = g->getName().str(); r.set = set; r.slot = slot;
    r.binding = (kind == "sampler" && slot >= 16) ? staticSmpBase + (slot - 16) : base + slot;
    // M11: the driver gives an object (task) stage the mesh stage's set 0 descriptors, so an object function's textures and
    // samplers are written into the mesh's set; mirrored, they take the far end of each band and leave the mesh's own
    // low slots alone (nvg_device.c nvg_args_object_mirror does the same to the writes)
    if (slotMirror && kind != "sampler" && slot < 128) r.binding = base + 127 - slot;
    if (slotMirror && kind == "sampler" && slot < 16) r.binding = base + 15 - slot;
    if (ti) { r.dim = ti->dim; r.comp = ti->comp; r.depth = ti->depth; }
    res.push_back(r);
    return m[slot] = g;
  }
  // the sampler a texel read of a sampled cube samples with (PB7): nearest, clamp_to_edge on s/t/r, mip nearest,
  // compare never, lod clamp [0, 65504] (nvg_sampler.c's word 0), in the first free constexpr sampler slot
  GlobalVariable *cubeReadSmp = nullptr;
  GlobalVariable *cubeReadSampler() {
    if (cubeReadSmp) return cubeReadSmp;
    unsigned slot = 16;
    while (smpG.count(slot)) ++slot;
    if (slot > 31) return nullptr;
    cubeReadSmp = handleGlobal(smpG, "sampler", slot, nullptr);
    res.back().words[0] = 1ull | 1ull << 3 | 1ull << 6 | 1ull << 13 | 8ull << 16 | 0x7bffull << 40;
    return cubeReadSmp;
  }
  Value *placeholderFor(int id, Type *ty) {
    unsigned as = cast<PointerType>(ty)->getAddressSpace();
    if (!placeholder[as])
      placeholder[as] = cast<Function>(decl("air2nvvm.res.p" + std::to_string(as), ty, {i32()}, true).getCallee());
    return B.CreateCall(placeholder[as], {B.getInt32(id)});
  }
  void prop(std::vector<int> kv) {
    std::vector<Metadata *> ops;
    for (int x : kv) ops.push_back(ConstantAsMetadata::get(B.getInt32(x)));
    attrProps.push_back(MDNode::get(C, ops));
  }
  // --link-auto: a varying with no --link location takes the lowest location no other varying has, in the order the
  // function declares them (what NVGMetal links a pipeline's stages with: the fragment's inputs first, then the
  // vertex or mesh outputs it does not read); the reflection then lists every location ("links")
  bool linkAuto = false;
  std::vector<std::string> linkOrder;
  unsigned slotFor(const std::string &name) {
    auto it = link.find(name);
    if (it == link.end() && linkAuto) {
      unsigned loc = 0;
      for (bool taken = true; taken; ) { taken = false; for (auto &kv : link) if (kv.second == loc) { taken = true; ++loc; break; } }
      if (loc >= 32) fail("metadata", "more than 32 varying locations");
      it = link.emplace(name, loc).first;
    }
    if (it == link.end()) fail("metadata", "no --link location for varying " + name);
    if (std::find(linkOrder.begin(), linkOrder.end(), name) == linkOrder.end()) linkOrder.push_back(name);
    return kUserSlotBase + it->second;
  }
};
TexInfo parseTexType(const std::string &tn);
unsigned dimCode(const std::string &d);
unsigned spatial(const std::string &d);
bool isArray(const std::string &d);

// ---- the module: metallib / wrapped bitcode / bitcode / text ----
// the library's input and outputs (air2nvvm_translate): AIR in memory, bitcode / GLVC / reflection out in memory. The
// input is copied (getMemBufferCopy): LLVM's text parser needs a NUL after the last byte, which the caller's buffer
// need not have (pb39k s3: a3.ll failed "expected top-level entity" past its end on the Mac)
struct Io { const char *data = nullptr; size_t len = 0; std::string bc, glvc, reflect, error, links; air2nvvm_info info{}; };
std::unique_ptr<Module> loadModule(const std::string &path, const std::string &entry, LLVMContext &C, const Io *io = nullptr);
Value *mapScalar(IRBuilder<> &B, Value *v, const std::function<Value *(Value *)> &f);
Value *mapScalar2(IRBuilder<> &B, Value *a, Value *b, const std::function<Value *(Value *, Value *)> &f);
Value *cf(IRBuilder<> &B, Type *t, double v);
Value *atanS(IRBuilder<> &B, Value *x);
Value *atan2S(IRBuilder<> &B, Value *y, Value *x);
Value *asinS(IRBuilder<> &B, Value *x);
Value *acosS(IRBuilder<> &B, Value *x);
Value *mmCall(Ctx &X, IRBuilder<> &B, const std::string &fn, ArrayRef<Value *> args);
Value *powConstInt(IRBuilder<> &B, Value *x, Value *y);
void preciseDiv(Ctx &X, Function *F);
std::set<std::string> reachableAir(Function *root);
void expandForNvvm(Function *F);
void fuseMathCalls(Ctx &X, Function *F);
void linkCurveLib(Ctx &X);
void linkMathLib(Ctx &X, Function *entry);
void cvtHalf(Ctx &X, Function *F);
void scalarizeReductions(Function *F);
void expandRounding(Function &F);
void gepAggregateAllocas(Function *F);
void indexFromOwnType(Function *F);
void oneStepAddresses(Function *F);
Constant *insertAt(Constant *agg, uint64_t off, Constant *v, const DataLayout &DL);
void retarget(Value *old, Value *nw);
void retypePayload(GlobalVariable *g);
void normalizeAddressSpaces(Ctx &X, Function *F);

// Memory NVIDIA's compiler only addresses through its typed access forms: every access through a pointer derived from
// one of these blocks becomes nv.glv.accesschain(block, word index) + nv.glv.load/store on 32-bit words, with the
// pointer arithmetic carried as an i32 byte offset.
//  - [[buffer(n)]] bound as a storage buffer (struct { [0 x i32] } in addrspace(1)): a native load or store through a
//    pointer into the block makes the compiler treat it as a relocated global variable instead of a descriptor (NVuc
//    section 59, which the ICD never patches: Xid 13 on the RTX 5050 in window n4).
//  - threadgroup memory (addrspace(3) globals, retyped to [N x i32]): native accesses compile, but the compiler places
//    the variable at shared offset 0x100, outside the block the ICD sizes; the threadgroup barrier test then reads 0
//    (window n5). The accesschain form compiles to the driver's own STS/LDS [R.X4] (CONTRACT.md §11f).
struct WordBlock {
  mutable GlobalVariable *g;   // the typed global the access chain starts at
  unsigned as;                 // 1 storage buffer, 3 threadgroup
  mutable bool half = false;   // storage buffer retyped { [0 x half] } for halfword stores (lowerWordAccess)
  mutable unsigned unit = 4;   // threadgroup: 1 or 2 when the block is retyped [N x i8] / [N x i16] for sub-word stores
};
void lowerWordAccess(Ctx &X, Function *F, const std::map<Value *, WordBlock> &roots);
bool elementwiseCall(const CallInst *c);
unsigned usedComponents(Value *v, unsigned n, int depth = 0, bool elementwise = false);
std::string fragmentTwin(Module &M, Function *entry, const std::map<unsigned, Ctx::FragIn> &fragIn, uint32_t outputMask,
                                air2nvvm_info *info = nullptr, bool dualSource = false);
std::string patchReads(Module &M, const std::map<unsigned, unsigned> &sizes, air2nvvm_info *info);
void llvmErrorsRefuse();
// --tile WxH: a tile function as a compute kernel (Vulkan has no tile memory, so the frontal runs it between two segments
// of the render pass, one threadgroup per tile). Every implicit-imageblock access of colour attachment a becomes a read or
// write of a read_write texture at location kTileTextureBase + a, at threadgroup_position_in_grid * WxH + coordinate.
// What cannot be carried exactly is refused by name.
// Method from the driver of reference (translator/src/native/tile_imageblock.rs, commit 9b26f25, GPL-3.0-only),
// Copyright (C) NullMoth Systems; rewritten on LLVM IR.
inline constexpr unsigned kTileTextureBase = 120;
void lowerTileFunction(Module &M, const std::string &entry, unsigned tw, unsigned th, unsigned samples, bool optional = false);
int run(int argc, const char *const *argv, Io *io);

inline char *dupBytes(const std::string &s) {
  char *p = (char *)malloc(s.size() + 1);
  if (p) { memcpy(p, s.data(), s.size()); p[s.size()] = 0; }
  return p;
}
void dropDyldTables(Module &M);
std::string mdStr(const Metadata *m);
std::string mdAfter(const MDNode *n, StringRef tag);
std::string mdTypeName(const MDNode *n);

}  // namespace a2n
