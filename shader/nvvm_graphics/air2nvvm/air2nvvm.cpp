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
#include "llvm/IR/ReplaceConstant.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/Transforms/Utils/Cloning.h"
#include "llvm/Transforms/Utils/LowerSwitch.h"
#include "llvm/Passes/PassBuilder.h"
#include "air2nvvm_api.h"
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

#include "../../../metal/core/nvg_icb_gpu.h"  // the ICB record layout NVGMetal reads (M12 phase 2)
#include "mathlib/curve_rt_bc.inc"    // kCurveBC: mathlib/curve_rt.c as nvptx64 bitcode (build_bc.sh)
#include "mathlib/metal_math_bc.inc"  // kMetalMathBC: mathlib/metal_math.c as nvptx64 bitcode (build_bc.sh)

using namespace llvm;

static const char *kDataLayout =
    "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-"
    "i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8";
static const char *kTriple = "nvsass-nvidia-spirv";
static const unsigned kUserSlotBase = 19;  // location N -> attribute slot 19+N (measured)
static const unsigned kTableBinding = 640, kTableEntries = 31, kPushWords = 12;
static const unsigned kStencilPushWord = 7;   // the stencil export bit of the draw (nvg_render.h NVG_STENCIL_PUSH_WORD)
static const unsigned kTexBase = 32, kImgBase = 480, kSmpBase = 160, kStaticSmpBase = 176;
// [[color(n)]] inputs (framebuffer fetch): NVMTL's input attachment n at set 3, binding 192 + n
static const unsigned kFetchSet = 3, kFetchBase = 192;

struct Fail { std::string cat, msg; };
[[noreturn]] static void fail(const std::string &cat, const Twine &m) { throw Fail{cat, m.str()}; }
static void dropDyldTables(Module &M);   // air2nvvm_link

static std::string mdstr(const Metadata *m) {
  if (auto *s = dyn_cast_or_null<MDString>(m)) return s->getString().str();
  return "";
}
static bool isInt(const Metadata *m) {
  auto *c = dyn_cast_or_null<ConstantAsMetadata>(m);
  return c && isa<ConstantInt>(c->getValue());
}
static int64_t mdint(const Metadata *m) {
  if (isInt(m)) return cast<ConstantInt>(cast<ConstantAsMetadata>(m)->getValue())->getSExtValue();
  // an attribute given by an expression ([[color(fc & 15)]]): Metal names a global its static initializer fills,
  // constant once the initializers have run over the function constants
  if (auto *c = dyn_cast_or_null<ConstantAsMetadata>(m))
    if (auto *g = dyn_cast<GlobalVariable>(c->getValue()->stripPointerCasts())) {
      if (g->isConstant() && g->hasDefinitiveInitializer())
        if (auto *ci = dyn_cast<ConstantInt>(g->getInitializer())) return ci->getSExtValue();
      fail("metadata", "an attribute given by " + g->getName() + ", which no static initializer made constant (a function constant it needs without --fc?)");
    }
  fail("metadata", "expected integer metadata");
}
static bool has(const MDNode *n, StringRef s) {
  for (auto &op : n->operands()) if (mdstr(op) == s) return true;
  return false;
}
// an integer given by metadata: literal, or the global a static initializer filled (Metal writes an argument's
// location and array length that way when they depend on function constants)
static bool intValue(const Metadata *m, int64_t &v) {
  auto *c = dyn_cast_or_null<ConstantAsMetadata>(m);
  if (!c) return false;
  auto *ci = dyn_cast<ConstantInt>(c->getValue());
  if (!ci)
    if (auto *g = dyn_cast<GlobalVariable>(c->getValue()->stripPointerCasts()))
      if (g->isConstant() && g->hasDefinitiveInitializer()) ci = dyn_cast<ConstantInt>(g->getInitializer());
  if (!ci) return false;
  v = ci->getSExtValue();
  return true;
}
// the integer after a named key (air.location_index i32 N)
static int64_t after(const MDNode *n, StringRef key, int64_t dflt = -1) {
  int64_t v;
  for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i)
    if (mdstr(n->getOperand(i)) == key && intValue(n->getOperand(i + 1), v)) return v;
  return dflt;
}
static std::string afterStr(const MDNode *n, StringRef key) {
  for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i)
    if (mdstr(n->getOperand(i)) == key) return mdstr(n->getOperand(i + 1));
  return "";
}
static std::string jsonEsc(const std::string &s);
// "arguments" of the reflection: the entry's resource arguments as Apple's AIR declares them, for MTLFunction.arguments
// and newArgumentEncoderWithBufferIndex: (NVGMetal). Builtins and stage_in are left out. Types are AIR's own spellings
// (type_name); mapping them to MTLDataType / MTLTextureType is the runtime's, with the SDK's enums. An argument buffer
// (air.struct_type_info) lists its members: struct_type_info is (offset, element size, array length or 0, type, name)
// per member, then its attributes; a member with air.indirect_argument is a resource whose [[id(n)]] is that node's
// air.location_index, a plain data member has id -1.
// the members of an air.struct_type_info node: groups (offset, element size, array length or 0, type name, name) each
// followed by attribute pairs; a member that is itself a struct carries its own air.struct_type_info (nested members)
static std::string structMembers(const MDNode *st, int depth = 0) {
  std::string j = "[";
  bool f = true;
  for (unsigned i = 0; st && i + 4 < st->getNumOperands();) {
    if (!isInt(st->getOperand(i)) || !isInt(st->getOperand(i + 1)) || !isInt(st->getOperand(i + 2))) { ++i; continue; }
    int64_t off = mdint(st->getOperand(i)), esz = mdint(st->getOperand(i + 1)), alen = mdint(st->getOperand(i + 2));
    std::string ty = mdstr(st->getOperand(i + 3)), nm = mdstr(st->getOperand(i + 4)), nested;
    i += 5;
    while (i + 1 < st->getNumOperands() && !isInt(st->getOperand(i))) {
      if (mdstr(st->getOperand(i)) == "air.struct_type_info" && depth < 16)
        if (auto *sn = dyn_cast<MDNode>(st->getOperand(i + 1))) nested = structMembers(sn, depth + 1);
      i += 2;
    }
    j += std::string(f ? "" : ",") + "{\"name\":\"" + jsonEsc(nm) + "\",\"offset\":" + std::to_string(off) + ",\"type_name\":\"" +
         jsonEsc(ty) + "\",\"size\":" + std::to_string(esz) + ",\"count\":" + std::to_string(alen ? alen : 1) + ",\"array\":" +
         (alen ? "true" : "false") + (nested.empty() ? "" : ",\"members\":" + nested) + "}";
    f = false;
  }
  return j + "]";
}
static std::string argReflection(const MDNode *args) {
  std::string j = "[";
  bool first = true;
  for (const MDOperand &op : args->operands()) {
    auto *n = dyn_cast<MDNode>(op);
    if (!n || n->getNumOperands() < 2) continue;
    std::string k = mdstr(n->getOperand(1)), kind;
    int64_t as = after(n, "air.address_space", -1);
    if (k == "air.buffer" || k == "air.indirect_buffer") kind = as == 3 ? "threadgroup" : "buffer";
    else if (k == "air.threadgroup") kind = "threadgroup";
    else if (k == "air.texture") kind = "texture";
    else if (k == "air.sampler") kind = "sampler";
    else continue;
    int64_t loc = after(n, "air.location_index", -1), count = 1;
    for (unsigned i = 0; i + 2 < n->getNumOperands(); ++i)
      if (mdstr(n->getOperand(i)) == "air.location_index") intValue(n->getOperand(i + 2), count);
    std::string access = has(n, "air.read_write") ? "read_write" : has(n, "air.write") ? "write" : "read";
    j += std::string(first ? "" : ",") + "{\"name\":\"" + jsonEsc(afterStr(n, "air.arg_name")) + "\",\"kind\":\"" + kind +
         "\",\"index\":" + std::to_string(loc) + ",\"count\":" + std::to_string(count) + ",\"access\":\"" + access +
         "\",\"type_name\":\"" + jsonEsc(afterStr(n, "air.arg_type_name")) + "\",\"address_space\":" + std::to_string(as) +
         ",\"data_size\":" + std::to_string(after(n, "air.arg_type_size", 0)) +
         ",\"alignment\":" + std::to_string(after(n, "air.arg_type_align_size", 0)) +
         ",\"buffer_size\":" + std::to_string(after(n, "air.buffer_size", 0)) +
         ",\"indirect\":" + (k == "air.indirect_buffer" ? "true" : "false");
    first = false;
    const MDNode *st = nullptr;
    for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i)
      if (mdstr(n->getOperand(i)) == "air.struct_type_info") st = dyn_cast<MDNode>(n->getOperand(i + 1));
    if (st) j += ",\"members\":" + structMembers(st);   // any buffer's struct layout (MTLStructType)
    if (st && k == "air.indirect_buffer") {
      j += ",\"argbuf\":[";
      bool f2 = true;
      for (unsigned i = 0; i + 4 < st->getNumOperands();) {
        if (!isInt(st->getOperand(i)) || !isInt(st->getOperand(i + 1)) || !isInt(st->getOperand(i + 2))) { ++i; continue; }
        int64_t off = mdint(st->getOperand(i)), esz = mdint(st->getOperand(i + 1)), alen = mdint(st->getOperand(i + 2));
        std::string ty = mdstr(st->getOperand(i + 3)), nm = mdstr(st->getOperand(i + 4)), mk;
        int64_t id = -1; std::string macc;
        i += 5;
        while (i + 1 < st->getNumOperands() && !isInt(st->getOperand(i))) {   // this member's attributes
          std::string a = mdstr(st->getOperand(i));
          if (a == "air.indirect_argument")
            if (auto *ia = dyn_cast<MDNode>(st->getOperand(i + 1))) {
              id = after(ia, "air.location_index", -1);
              std::string ik = ia->getNumOperands() > 1 ? mdstr(ia->getOperand(1)) : "";
              // M36: an acceleration structure member is an 8-byte handle (its query address), as a buffer is
              mk = ik == "air.buffer" || ik == "air.intersection_function_table" || ik == "air.primitive_acceleration_structure" || ik == "air.instance_acceleration_structure" ? "buffer" : ik == "air.texture" ? "texture" : ik == "air.sampler" ? "sampler" : ik;
              if (ik != "air.sampler") macc = has(ia, "air.read_write") ? "read_write" : has(ia, "air.write") ? "write" : "read";
            }
          i += 2;
        }
        j += std::string(f2 ? "" : ",") + "{\"name\":\"" + jsonEsc(nm) + "\",\"id\":" + std::to_string(id) + ",\"kind\":\"" +
             (mk.empty() ? "data" : mk) + "\",\"access\":\"" + (macc.empty() ? "read" : macc) + "\",\"offset\":" + std::to_string(off) + ",\"type_name\":\"" + jsonEsc(ty) +
             "\",\"count\":" + std::to_string(alen ? alen : 1) + ",\"array\":" + (alen ? "true" : "false") +
             ",\"size\":" + std::to_string(esz) + "}";
        f2 = false;
      }
      j += "]";
    }
    j += "}";
  }
  return j + "]";
}
static std::string jsonEsc(const std::string &s) {
  std::string o;
  for (char c : s) { if (c == '"' || c == '\\') o += '\\'; if ((unsigned char)c >= 0x20) o += c; }
  return o;
}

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
    static const std::map<unsigned, F> fmts = {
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

// ---- texture type from air.arg_type_name ("texture2d<float, sample>", "depth2d_array<float>", ...) ----
static TexInfo parseTexType(const std::string &tn) {
  TexInfo t;
  std::string base = tn.substr(0, tn.find('<'));
  std::string args = tn.find('<') == std::string::npos ? "" : tn.substr(tn.find('<') + 1);
  if (StringRef(base).starts_with("depth")) { t.depth = true; base = "texture" + base.substr(5); }
  static const std::map<std::string, std::string> dims = {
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
static unsigned dimCode(const std::string &d) {  // NVIDIA's texture/surface dimension field (measured)
  static const std::map<std::string, unsigned> m = {{"1d", 0}, {"1darray", 1}, {"buffer", 2}, {"2d", 3}, {"2dms", 3},
                                                     {"2darray", 4}, {"2dmsarray", 4}, {"3d", 5}, {"cube", 7}, {"cubearray", 8}};
  return m.at(d);
}
static unsigned spatial(const std::string &d) {
  return d == "1d" || d == "1darray" || d == "buffer" ? 1 : d == "3d" || d == "cube" || d == "cubearray" ? 3 : 2;
}
static bool isArray(const std::string &d) { return StringRef(d).ends_with("array"); }

// ---- the module: metallib / wrapped bitcode / bitcode / text ----
// the library's input and outputs (air2nvvm_translate): AIR in memory, bitcode / GLVC / reflection out in memory. The
// input is copied (getMemBufferCopy): LLVM's text parser needs a NUL after the last byte, which the caller's buffer
// need not have (pb39k s3: a3.ll failed "expected top-level entity" past its end on the Mac)
struct Io { const char *data = nullptr; size_t len = 0; std::string bc, glvc, reflect, error, links; air2nvvm_info info{}; };
static std::unique_ptr<Module> loadModule(const std::string &path, const std::string &entry, LLVMContext &C, const Io *io = nullptr) {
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

// ---- math helpers (expansions written here; NVIDIA's own lowering expands GLSL ext-insts the same way) ----
static Value *mapScalar(IRBuilder<> &B, Value *v, const std::function<Value *(Value *)> &f) {
  auto *vt = dyn_cast<FixedVectorType>(v->getType());
  if (!vt) return f(v);
  Value *r = UndefValue::get(vt);
  for (unsigned i = 0; i < vt->getNumElements(); ++i) r = B.CreateInsertElement(r, f(B.CreateExtractElement(v, i)), i);
  return r;
}
static Value *mapScalar2(IRBuilder<> &B, Value *a, Value *b, const std::function<Value *(Value *, Value *)> &f) {
  auto *vt = dyn_cast<FixedVectorType>(a->getType());
  if (!vt) return f(a, b);
  Value *r = UndefValue::get(vt);
  for (unsigned i = 0; i < vt->getNumElements(); ++i)
    r = B.CreateInsertElement(r, f(B.CreateExtractElement(a, i), B.CreateExtractElement(b, i)), i);
  return r;
}
static Value *cf(IRBuilder<> &B, Type *t, double v) { return ConstantFP::get(t, v); }
// atan on [-inf, inf]: reduce to [0,1] by 1/x, minimax odd polynomial (|err| < 1e-5)
static Value *atanS(IRBuilder<> &B, Value *x) {
  Type *t = x->getType();
  Value *ax = B.CreateUnaryIntrinsic(Intrinsic::fabs, x);
  Value *inv = B.CreateFCmpOGT(ax, cf(B, t, 1.0));
  Value *z = B.CreateSelect(inv, B.CreateFDiv(cf(B, t, 1.0), ax), ax);
  Value *z2 = B.CreateFMul(z, z);
  static const double c[] = {-0.0117212, 0.05265332, -0.11643287, 0.19354346, -0.33262347, 0.99997726};
  Value *p = cf(B, t, c[0]);
  for (int i = 1; i < 6; ++i) p = B.CreateFAdd(B.CreateFMul(p, z2), cf(B, t, c[i]));
  Value *r = B.CreateFMul(p, z);
  r = B.CreateSelect(inv, B.CreateFSub(cf(B, t, M_PI_2), r), r);
  return B.CreateBinaryIntrinsic(Intrinsic::copysign, r, x);
}
static Value *atan2S(IRBuilder<> &B, Value *y, Value *x) {
  Type *t = y->getType();
  Value *r = atanS(B, B.CreateFDiv(y, x));
  Value *neg = B.CreateFCmpOLT(x, cf(B, t, 0.0));
  Value *adj = B.CreateBinaryIntrinsic(Intrinsic::copysign, cf(B, t, M_PI), y);
  r = B.CreateSelect(neg, B.CreateFAdd(r, adj), r);
  Value *x0 = B.CreateFCmpOEQ(x, cf(B, t, 0.0));
  return B.CreateSelect(x0, B.CreateBinaryIntrinsic(Intrinsic::copysign, cf(B, t, M_PI_2), y), r);
}
static Value *asinS(IRBuilder<> &B, Value *x) {  // atan2(x, sqrt(1 - x*x))
  Type *t = x->getType();
  return atan2S(B, x, B.CreateUnaryIntrinsic(Intrinsic::sqrt, B.CreateFSub(cf(B, t, 1.0), B.CreateFMul(x, x))));
}
static Value *acosS(IRBuilder<> &B, Value *x) {
  Type *t = x->getType();
  return atan2S(B, B.CreateUnaryIntrinsic(Intrinsic::sqrt, B.CreateFSub(cf(B, t, 1.0), B.CreateFMul(x, x))), x);
}

// ---- Metal precision: calls into mathlib/metal_math.c ----
// __mm_<fn>(float...) per scalar element; half operands are widened to float and the float result rounded to half
// (cvtHalf: cvt.rn.f16.f32). The library's float results are within ~2.5 float ulp of the true value, which rounds to
// the half nearest to it except within 2^-13 half ulp of a midpoint: <= 0.5001 half ulp, checked exhaustively by
// test_math half; sqrt and div round twice innocuously (24 >= 2*11 + 2); rsqrt and fma have their own half entries.
// Returns nullptr for other element types (double), which keep the generic lowering.
static Value *mmCall(Ctx &X, IRBuilder<> &B, const std::string &fn, ArrayRef<Value *> args) {
  Type *t = args[0]->getType(), *st = t->getScalarType();
  if (!st->isFloatTy() && !st->isHalfTy()) return nullptr;
  auto *vt = dyn_cast<FixedVectorType>(t);
  unsigned n = vt ? vt->getNumElements() : 1;
  std::vector<Type *> ft(args.size(), B.getFloatTy());
  FunctionCallee f = X.decl("__mm_" + fn, B.getFloatTy(), ft, true);
  Value *r = vt ? (Value *)UndefValue::get(t) : nullptr;
  for (unsigned i = 0; i < n; ++i) {
    std::vector<Value *> as;
    for (Value *a : args) {
      Value *e = a->getType()->isVectorTy() ? B.CreateExtractElement(a, i) : a;
      as.push_back(e->getType()->isHalfTy() ? B.CreateFPExt(e, B.getFloatTy()) : e);
    }
    Value *y = B.CreateCall(f, as);
    if (st->isHalfTy()) y = B.CreateFPTrunc(y, st);
    r = vt ? B.CreateInsertElement(r, y, i) : y;
  }
  return r;
}

// pow(x, n) for a constant integer n in [2, 16] (MetalTest: 3, 7): the binary powering chain, at most (n - 1)/2 ulp to
// first order against pow's 16 (table 8.1), with pow's IEEE results for 0, inf, NaN and negative x (n's parity
// gives the sign); a handful of FMULs instead of log2/exp2 in double-float. Float only (half has no pow bound).
static Value *powConstInt(IRBuilder<> &B, Value *x, Value *y) {
  if (!x->getType()->getScalarType()->isFloatTy()) return nullptr;
  auto *c = dyn_cast<Constant>(y);
  if (!c) return nullptr;
  auto *cf = dyn_cast_or_null<ConstantFP>(c->getType()->isVectorTy() ? c->getSplatValue() : c);
  if (!cf) return nullptr;
  APSInt iv(32, false);
  bool exact = false;
  if (cf->getValueAPF().convertToInteger(iv, APFloat::rmTowardZero, &exact) != APFloat::opOK || !exact) return nullptr;
  int64_t n = iv.getExtValue();
  if (n < 2 || n > 16) return nullptr;
  Value *r = nullptr, *p = x;
  for (; n; n >>= 1) {
    if (n & 1) r = r ? B.CreateFMul(r, p) : p;
    if (n > 1) p = B.CreateFMul(p, p);
  }
  return r;
}

// Metal's precise division is correctly rounded (8.4 table 8.1; half table 8.3); NVIDIA's compiler lowers fdiv to
// MUFU.RCP + FMUL and refuses llvm.nvvm.div.rn. A plain fdiv (AIR writes `fdiv fast` / arcp under fast math) becomes
// __mm_div_p, or __mm_recip_p for 1/x; a divisor that is a power of two becomes the exact multiplication. Runs on the
// shader's own divisions only, before the air.* lowering (whose helper formulas keep MUFU).
static void preciseDiv(Ctx &X, Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *d = dyn_cast<BinaryOperator>(&I);
    if (!d || d->getOpcode() != Instruction::FDiv) continue;
    if (d->hasAllowReciprocal() || d->hasApproxFunc()) continue;
    Type *st = d->getType()->getScalarType();
    if (!st->isFloatTy() && !st->isHalfTy()) continue;
    IRBuilder<> B(d);
    Value *num = d->getOperand(0), *den = d->getOperand(1), *r = nullptr;
    if (auto *c = dyn_cast_or_null<ConstantFP>(isa<Constant>(den) ? cast<Constant>(den)->getSplatValue() : nullptr)) {
      APFloat inv(1.0); bool lost = false;
      inv.convert(c->getValueAPF().getSemantics(), APFloat::rmNearestTiesToEven, &lost);
      if (c->getValueAPF().isFiniteNonZero() && inv.divide(c->getValueAPF(), APFloat::rmNearestTiesToEven) == APFloat::opOK &&
          inv.isNormal())  // exact reciprocal: a power of two
        r = B.CreateFMul(num, ConstantFP::get(d->getType(), inv));
    }
    if (!r) {
      auto *one = dyn_cast_or_null<ConstantFP>(isa<Constant>(num) ? cast<Constant>(num)->getSplatValue() : nullptr);
      r = one && one->isExactlyValue(1.0) ? mmCall(X, B, "recip_p", {den}) : mmCall(X, B, "div_p", {num, den});
    }
    d->replaceAllUsesWith(r);
    d->eraseFromParent();
  }
}

// ---- AIR call lowering ----
struct Lower {
  Ctx &X; IRBuilder<> &B;
  explicit Lower(Ctx &x) : X(x), B(x.B) {}

  std::map<Value *, TexInfo> dyn;      // handles loaded from an argument buffer
  std::vector<LoadInst *> dynLoads;    // erased once the calls that used them are lowered
  std::map<Value *, TexInfo> selInfo;  // samplers picked by a select
  // texture: the AIR function's name for a handle loaded from memory (air.sample_texture_2d.v4f32 ...): it gives the
  // image type an argument-buffer member has (the load itself is an opaque ptr); sampler: no name
  // a handle loaded from the same constant-memory address in each predecessor and merged by a phi (an if/else that
  // samples in one arm and after the join: No Man's Sky's materials, fixtures/metal-src/argbuf_phi.metal): the
  // address is an argument, a global or an entry-block value with constant indices, so one load of it at the join gives the same handle
  // and the heap path resolves it like any other load. nullptr: not that shape.
  static bool sameAddress(Value *a, Value *b) {
    a = a->stripPointerCasts(); b = b->stripPointerCasts();
    // the same base: one that dominates every block (an argument, a global, or what the entry block computes, as the
    // buffer addresses read from the table at the top of the function)
    if (a == b) {
      if (isa<Argument>(a) || isa<Constant>(a)) return true;
      auto *i = dyn_cast<Instruction>(a);
      return i && i->getParent() == &i->getFunction()->getEntryBlock();
    }
    auto *ga = dyn_cast<GEPOperator>(a), *gb = dyn_cast<GEPOperator>(b);
    if (!ga || !gb || ga->getSourceElementType() != gb->getSourceElementType() || ga->getNumIndices() != gb->getNumIndices() ||
        !sameAddress(ga->getPointerOperand(), gb->getPointerOperand()))
      return false;
    for (unsigned i = 1; i < ga->getNumOperands(); ++i) {
      auto *ca = dyn_cast<ConstantInt>(ga->getOperand(i)), *cb = dyn_cast<ConstantInt>(gb->getOperand(i));
      if (!ca || !cb || ca->getValue() != cb->getValue()) return false;
    }
    return true;
  }
  static Value *cloneAddress(Value *a, IRBuilder<> &b) {
    a = a->stripPointerCasts();
    auto *g = dyn_cast<GEPOperator>(a);
    if (!g) return a;
    Value *base = cloneAddress(g->getPointerOperand(), b);
    SmallVector<Value *, 4> idx(g->idx_begin(), g->idx_end());
    return b.CreateGEP(g->getSourceElementType(), base, idx, "", g->isInBounds());
  }
  LoadInst *mergedLoad(PHINode *phi) {
    if (phi->getNumIncomingValues() == 0) return nullptr;
    auto *first = dyn_cast<LoadInst>(phi->getIncomingValue(0)->stripPointerCasts());
    if (!first || first->getPointerAddressSpace() != 2 || first->isVolatile() || first->getType() != phi->getType()) return nullptr;
    for (unsigned i = 1; i < phi->getNumIncomingValues(); ++i) {
      auto *l = dyn_cast<LoadInst>(phi->getIncomingValue(i)->stripPointerCasts());
      if (!l || l->isVolatile() || l->getType() != first->getType() || !sameAddress(l->getPointerOperand(), first->getPointerOperand()))
        return nullptr;
    }
    IRBuilder<> b(&*phi->getParent()->getFirstInsertionPt());
    LoadInst *ld = b.CreateAlignedLoad(first->getType(), cloneAddress(first->getPointerOperand(), b), first->getAlign());
    phi->replaceAllUsesWith(ld);
    phi->eraseFromParent();
    return ld;
  }
  TexInfo &texOf(Value *v, const char *what, StringRef fn = "", bool sampler = false) {
    v = v->stripPointerCasts();
    if (auto *phi = dyn_cast<PHINode>(v))
      if (LoadInst *ld = mergedLoad(phi)) v = ld;
    if (auto *ci = dyn_cast<CallInst>(v))
      if (ci->getCalledFunction() && ci->getCalledFunction()->getName().starts_with("air2nvvm.res."))
        return X.resById.at((int)cast<ConstantInt>(ci->getArgOperand(0))->getZExtValue());
    // a sampler chosen by a condition between samplers this function resolves (constexpr ones, a table entry, its
    // arguments): each arm's handle, selected (S10: the reference driver accepts it)
    if (auto *si = dyn_cast<SelectInst>(v); si && sampler) {
      auto it = selInfo.find(si);
      if (it != selInfo.end()) return it->second;
      TexInfo t; t.dim = "sampler"; t.sel = si;
      t.selT = &texOf(si->getTrueValue(), what, fn, true); t.selF = &texOf(si->getFalseValue(), what, fn, true);
      return selInfo[si] = t;
    }
    // a texture picked by a condition or by an index into an array<texture, n> argument (C-112): each arm's handle,
    // selected; the arms must be the same kind of texture
    if (auto *si = dyn_cast<SelectInst>(v); si && !sampler) {
      auto it = selInfo.find(si);
      if (it != selInfo.end()) return it->second;
      TexInfo &a = texOf(si->getTrueValue(), what, fn), &b = texOf(si->getFalseValue(), what, fn);
      // one arm may be Metal's null texture (useTex ? tex : texture2d<float>()): the type is the other arm's (handle())
      const bool oneNull = a.null != b.null && X.heapRaw && !(a.null ? b : a).storage;
      if (!oneNull && (a.dim != b.dim || a.comp != b.comp || a.depth != b.depth || a.storage != b.storage || a.null || b.null))
        fail("resource", "a texture selected between textures of different types");
      TexInfo t = a.null && oneNull ? b : a; t.sel = si; t.selT = &a; t.selF = &b; t.dyn = nullptr; t.handleGlobal = nullptr; t.heap = false; t.null = false;
      return selInfo[si] = t;
    }
    // the heap path: MetalTest's ABI (--tex-heap) and NVGMetal's (--heap-index raw, nvg_args.h: set 2, binding 0 the
    // sampled images, binding 1 the samplers, index 0 no resource), whose direct textures keep their own bindings
    // (14th K1: probe_argbuf_tex). Only sample passes the AIR name, so a texture an argument buffer holds is sampled
    // here; a write or storage read of one goes to the heap's storage images (binding 2), never binding 0.
    // A write, a storage read or a size query passes no name: the handle's other uses give its type, and any write or
    // read with a storage access (2 or 3) makes it a storage texture, read from the heap's storage images (binding 2,
    // the same index: nvg_args_heap_texture puts both views of a texture there).
    // a load already resolved (its sample lowered first: a size query after it has no sample left to name its type)
    if (auto *ld = dyn_cast<LoadInst>(v); ld && (X.texHeap || X.heapRaw || X.reflectOnly))
      if (auto it = dyn.find(ld); it != dyn.end()) return it->second;
    bool storage = false;
    if (auto *ld = dyn_cast<LoadInst>(v); ld && !sampler && (X.heapRaw || X.reflectOnly)) {
      SmallVector<Value *, 8> work{ld};
      for (size_t i = 0; i < work.size(); ++i)
        for (User *u : work[i]->users()) {
          if (isa<CastInst>(u)) { work.push_back(u); continue; }
          auto *c = dyn_cast<CallInst>(u);
          if (!c || !c->getCalledFunction() || c->getArgOperand(0)->stripPointerCasts() != ld) continue;
          StringRef nm = c->getCalledFunction()->getName();
          bool wr = nm.starts_with("air.write_texture_"), rd = nm.starts_with("air.read_texture_");
          bool at = nm.starts_with("air.atomic_") && nm.contains("_texture_");   // read_write textures only: the storage heap
          auto *acc = (wr || rd) ? dyn_cast<ConstantInt>(c->getArgOperand(c->arg_size() - 1)) : nullptr;
          if (wr || at || (rd && acc && acc->getZExtValue() >= 2)) storage = true;
          if (fn.empty() && (wr || rd || at || nm.starts_with("air.sample_") || nm.starts_with("air.gather_"))) fn = nm;
          // a handle only sized (get_width/height/... of a texture_2d...): the query's name carries the texture type
          if (fn.empty() && nm.starts_with("air.get_") && (nm.contains("_texture") || nm.contains("_depth"))) fn = nm;
        }
    }
    if (auto *ld = dyn_cast<LoadInst>(v); ld && (sampler || !fn.empty()) && (X.texHeap || X.heapRaw || X.reflectOnly)) {
      auto it = dyn.find(ld);
      if (it != dyn.end()) return it->second;
      TexInfo t; t.dyn = ld; t.heap = !sampler; t.storage = storage;
      if (sampler) t.dim = "sampler";
      else {
        // air.<op>_<texture_2d|depth_2d|texture_cube_array...>.<v4f32|v4i32|v4u32|f32>
        // the op itself may hold underscores (sample_compare, gather_compare, get_num_mip_levels): the type starts at
        // the first _texture or _depth (No Man's Sky's PCF shadows, a heap depth2d read by sample_compare, K1 18-dic)
        StringRef n = fn.drop_front(4);
        size_t tp = std::min(n.find("_texture"), n.find("_depth"));
        n = tp == StringRef::npos ? n.substr(n.find('_') + 1) : n.substr(tp + 1);
        StringRef ty = n.take_until([](char c) { return c == '.'; }), sfx = ty.size() < n.size() ? n.substr(ty.size() + 1) : StringRef();
        std::string base = ty.str();
        base.erase(std::remove(base.begin(), base.begin() + std::min<size_t>(base.size(), ty.starts_with("depth") ? 6 : 8), '_'),
                   base.begin() + std::min<size_t>(base.size(), ty.starts_with("depth") ? 6 : 8));
        // the component type: .v4f32, .v4u32 / .v4i32 (sample), or read's .u.v4i32 / .s.v4i32 (unsigned / signed)
        bool u = sfx.starts_with("u.") || (!sfx.starts_with("s.") && sfx.contains("u32"));
        TexInfo p = parseTexType(base + (u ? "<uint>" : sfx.contains("i32") ? "<int>" : "<float>"));
        t.dim = p.dim; t.comp = p.comp; t.depth = p.depth;
      }
      dynLoads.push_back(ld);
      return dyn[ld] = t;
    }
    fail("resource", Twine(what) + " not bound to a [[texture]]/[[sampler]] argument or constexpr sampler (argument "
                     "buffers and dynamic selection of textures need the heap path)");
  }
  Value *handle(TexInfo &t) {
    // Metal's null texture (texture2d<T>()): what a null descriptor's handle is on NVIDIA has not been measured
    if (t.null) fail("resource", "a null texture (air.get_null_texture_*) used for more than is_null_texture: the null-descriptor handle is not measured yet");
    if (t.sel) {
      // one branch nil (useTex ? tex : texture2d<float>()): NVGMetal's heap entry 0 stands for it, as for a nil binding
      // (the reference binds a default texture there); sampled textures of the heap only
      auto side = [&](TexInfo &a, TexInfo &other) {
        if (a.null && X.heapRaw && !other.null && !other.storage && !other.sel && !other.dyn) return X.heapAt(X.heapGlobal(other), B.getInt32(0));
        return handle(a);
      };
      return B.CreateSelect(t.sel->getCondition(), side(*t.selT, *t.selF), side(*t.selF, *t.selT));
    }
    if (t.dyn) return X.dynHandle(t);
    if (t.heap) return X.heapHandle(t);
    auto *g = cast<GlobalVariable>(t.handleGlobal);
    return X.ldc(X.i32(), g);
  }
  Value *texHandle(TexInfo &t, TexInfo *s) {
    Value *h = handle(t);
    if (s) h = B.CreateOr(h, handle(*s));  // a separate texture and sampler: their handles OR'ed (measured)
    return B.CreateZExt(h, B.getInt64Ty());
  }
  // element type the NVVM intrinsic returns for this texture: v4f32 / v4i32
  Type *texelTy(TexInfo &t) { return FixedVectorType::get(t.comp == "f" ? X.f32() : X.i32(), 4); }
  // AIR returns { <4 x T>, i8 } (sparse residency status) or <4 x T> / T: adapt the 32-bit result
  Value *texResult(CallInst *ci, Value *v4) {
    Type *rt = ci->getType();
    auto adapt = [&](Type *want) -> Value * {
      Value *v = v4;
      if (want->isFloatingPointTy() || want->isIntegerTy()) v = B.CreateExtractElement(v4, uint64_t(0));
      Type *we = want->getScalarType(), *ve = v->getType()->getScalarType();
      if (we == ve) return v;
      if (we->isHalfTy()) return B.CreateFPTrunc(v, want);
      if (we->isIntegerTy() && ve->isIntegerTy()) return B.CreateTrunc(v, want);
      fail("legalization", "texel type");
    };
    if (auto *st = dyn_cast<StructType>(rt)) {
      Value *r = UndefValue::get(st);
      r = B.CreateInsertValue(r, adapt(st->getElementType(0)), 0);
      return B.CreateInsertValue(r, ConstantInt::get(st->getElementType(1), 1), 1);  // resident
    }
    return adapt(rt);
  }
  Value *toF32(Value *v) {
    if (v->getType()->getScalarType()->isFloatTy()) return v;
    auto *vt = dyn_cast<FixedVectorType>(v->getType());
    if (!vt || !vt->getScalarType()->isHalfTy()) fail("legalization", "texel of a texture write: not a float or half vector");
    return B.CreateFPExt(v, FixedVectorType::get(X.f32(), vt->getNumElements()));
  }
  Value *toI32(Value *v) {
    if (v->getType()->getScalarType()->isIntegerTy(32)) return v;
    Type *t = v->getType()->isVectorTy() ? (Type *)FixedVectorType::get(X.i32(), cast<FixedVectorType>(v->getType())->getNumElements()) : X.i32();
    return B.CreateZExtOrTrunc(v, t);
  }
  Value *comp(Value *v, unsigned i) { return v->getType()->isVectorTy() ? B.CreateExtractElement(v, i) : (i ? nullptr : v); }
  Value *fcomp(Value *v, unsigned i) {
    Value *c = comp(v, i);
    if (!c) return UndefValue::get(X.f32());
    return c->getType()->isFloatTy() ? c : B.CreateFPExt(c, X.f32());
  }
  Value *icomp(Value *v, unsigned i) { Value *c = comp(v, i); return c ? B.CreateZExtOrTrunc(c, X.i32()) : UndefValue::get(X.i32()); }

  Value *texture(CallInst *ci, StringRef name) {
    auto arg = [&](unsigned i) { return ci->getArgOperand(i); };
    unsigned n = ci->arg_size();
    Type *I32 = X.i32(), *F32 = X.f32(), *I64 = B.getInt64Ty();
    if (name.starts_with("air.get_null_texture_")) {
      TexInfo t; t.null = true; t.dim = name.drop_front(strlen("air.get_null_texture_")).str();
      int id = -1; while (X.resById.count(id)) --id;   // below the argument ids, which count up from 0
      X.resById[id] = t;
      return X.placeholderFor(id, ci->getType());
    }
    if (name.starts_with("air.is_null_texture_")) {
      TexInfo &t = texOf(arg(0), "is_null_texture");
      if (t.null) return B.getTrue();
      // NVGMetal's runtime writes the heap's index-0 descriptor (NVG_HEAP_NULL_INDEX, "no resource": a valid 1x1
      // placeholder view) into every sampled-texture binding with nothing bound (nvg_device.c args_null_writes), so a
      // nil [[texture(n)]] carries the same view, and its handle, as heap entry 0
      if (!X.heapRaw) fail("resource", "is_null_texture of a bound texture: only NVGMetal's heap (--heap-index raw) has index 0 as the null descriptor");
      if (t.storage || t.heap || t.dyn) fail("resource", "is_null_texture of a storage texture or of an argument buffer's texture: no null descriptor to compare with yet");
      return B.CreateICmpEQ(handle(t), X.heapAt(X.heapGlobal(t), B.getInt32(0)));
    }
    // An access through a texture known here to be Metal's null texture (texture2d<T>(), what QuartzCore's
    // [[function_constant(fc_has_*)]] textures fold to when the constant is false): no descriptor exists for it, so none
    // is read. Every result is zero and a write is dropped, as Vulkan's nullDescriptor (robustness2) defines for a null
    // descriptor; the code that does it is the one the constant turned off, which CoreAnimation does not reach.
    if (auto *c0 = dyn_cast<CallInst>(arg(0)->stripPointerCasts());
        c0 && c0->getCalledFunction() && c0->getCalledFunction()->getName().starts_with("air2nvvm.res.") &&
        X.resById.at((int)cast<ConstantInt>(c0->getArgOperand(0))->getSExtValue()).null) {
      if (ci->getType()->isVoidTy()) return nullptr;
      return Constant::getNullValue(ci->getType());
    }
    if (name.starts_with("air.get_width_") || name.starts_with("air.get_height_") || name.starts_with("air.get_depth_") ||
        name.starts_with("air.get_array_size_") || name.starts_with("air.get_num_mip_levels_") || name.starts_with("air.get_num_samples_")) {
      TexInfo &t = texOf(arg(0), "texture query");
      Value *h = B.CreateZExt(handle(t), I64);
      if (name.starts_with("air.get_num_mip_levels_"))
        return B.CreateCall(X.decl("llvm.nvvm.tex.query", I32, {I32, I64, I32}), {B.getInt32(48 | dimCode(t.dim)), h, B.getInt32(0)});
      if (name.starts_with("air.get_num_samples_"))
        return B.CreateCall(X.decl("llvm.nvvm.tex.query", I32, {I32, I64, I32}), {B.getInt32(64 | dimCode(t.dim)), h, B.getInt32(0)});
      unsigned c = name.starts_with("air.get_width_") ? 0 : name.starts_with("air.get_height_") ? 1 :
                   name.starts_with("air.get_depth_") ? 2 : spatial(t.dim) == 1 ? 1 : 2;  // array size after the spatial size
      // 14th K1 (out22, the right slot after PR #101): the image.size form below gave 1 for every write / read_write
      // texture (header words 0 at c[0x0][0x2d0] + handle * 32), so a storage texture's size takes TXQ on its own slot
      // again, as sampled textures do (right in every run); the old 0 was the slot of binding 482 (PR #101).
      if (false && t.storage && t.dim != "buffer") {
        // a write / read_write texture's size is the image's, as NVIDIA lowers GLSL imageSize: nv.glv.image.size on the
        // storage handle with 0x90000000 | array 0x40000 | multisample 0x100 | dimension (the driver's lowering of
        // unformatted images, CPU 05-dic). TXQ on a storage descriptor gave 0: nvgm-s3c/d (13th K1), every thread of
        // tex_store / tex_rw / sample left at the get_width guard and nothing was written. Levels other than 0 cannot be
        // written (write_texture refuses them), so the lod is not asked.
        unsigned k = (t.dim == "cube" || t.dim == "cubearray" ? 2 : spatial(t.dim)) + (isArray(t.dim) ? 1 : 0);
        Type *rt = k == 1 ? (Type *)I32 : FixedVectorType::get(I32, k);
        uint32_t code = 0x90000000u | (isArray(t.dim) ? 0x40000u : 0) | (StringRef(t.dim).starts_with("2dms") ? 0x100u : 0) | dimCode(t.dim);
        Value *q = B.CreateCall(X.decl(std::string("nv.glv.image.size_") + (k == 1 ? "i" : k == 2 ? "v2i" : "v3i"), rt, {I64, I32, I32, I32}),
                                {h, B.getInt32((int32_t)code), B.getInt32(0), B.getInt32(0)});
        if (c >= k) fail("resource", "texture query of a component the storage texture does not have");
        return B.CreateZExtOrTrunc(k == 1 ? q : B.CreateExtractElement(q, c), ci->getType());
      }
      Value *lod = n > 1 ? toI32(arg(1)) : B.getInt32(0);
      Value *q = B.CreateCall(X.decl("llvm.nvvm.tex.query.composite", FixedVectorType::get(I32, 4), {I32, I64, I32}), {B.getInt32(0), h, lod});
      return B.CreateZExtOrTrunc(B.CreateExtractElement(q, c), ci->getType());
    }
    // texture atomics (Metal 3.1, 32-bit int/uint textures) and texture fences. NVIDIA's lowering of imageAtomic* (CPU
    // oracle 15-dic): llvm.nvvm.surface.atomic.rmw.i32(i64 mode, i64 h, i32 c0..c3, i32 v) / .cas.i32(..., i32 cmp,
    // i32 v) with mode 0x1008000100 | op << 12 | dim, op exch 0, add 1, and 3, or 5, xor 6, max.s 7, min.s 8, max.u 9,
    // min.u 10, cas 14; the coordinates packed (an array's layer after the spatial ones); memoryBarrierImage: membar 0
    if (name.starts_with("air.fence_texture_")) {
      B.CreateCall(X.decl("llvm.nvvm.membar", B.getVoidTy(), {I32}), {B.getInt32(0)});
      return nullptr;
    }
    if (name.starts_with("air.atomic_") && name.contains("_texture_")) {
      TexInfo &t = texOf(arg(0), "texture atomic");
      if (!t.storage) fail("resource", "atomic on a texture not declared access::read_write");
      if (t.comp == "f") fail("resource", "atomics on a float texture");
      bool sgn = name.contains(".s.v4i32");
      StringRef op = name.drop_front(11);   // after "air.atomic_"
      bool store = op.starts_with("store_"), load = op.starts_with("load_"), cas = op.starts_with("compare_exchange_");
      unsigned at = 1;
      Value *val = nullptr;
      if (store) val = arg(at++);   // atomic_store(texture, value, coord, ...)
      Value *coord = arg(at++), *layer = isArray(t.dim) ? arg(at++) : nullptr;
      Value *expected = cas ? arg(at++) : nullptr;
      if (!store && !load) val = arg(at++);
      unsigned code;
      if (store || op.starts_with("exchange_")) code = 0;
      else if (load) code = 5;   // or 0: the value, atomically
      else if (cas) code = 14;
      else if (op.starts_with("fetch_add_")) code = 1;
      else if (op.starts_with("fetch_and_")) code = 3;
      else if (op.starts_with("fetch_or_")) code = 5;
      else if (op.starts_with("fetch_xor_")) code = 6;
      else if (op.starts_with("fetch_max_")) code = sgn ? 7 : 9;
      else if (op.starts_with("fetch_min_")) code = sgn ? 8 : 10;
      else fail("intrinsic", "texture atomic " + name);
      Value *c[4] = {UndefValue::get(I32), UndefValue::get(I32), UndefValue::get(I32), UndefValue::get(I32)};
      unsigned k = 0;
      for (unsigned i = 0; i < spatial(t.dim); ++i) c[k++] = icomp(coord, i);
      if (layer) c[k++] = B.CreateZExtOrTrunc(layer, I32);
      Value *h = B.CreateZExt(handle(t), I64), *mode = B.getInt64(0x1008000100ull | (uint64_t)code << 12 | dimCode(t.dim));
      auto lane0 = [&](Value *v) { return v->getType()->isVectorTy() ? B.CreateExtractElement(v, B.getInt32(0)) : v; };
      Value *r;
      if (cas) {
        Value *cmp = B.CreateLoad(FixedVectorType::get(I32, 4), expected);
        Value *old = B.CreateCall(X.decl("llvm.nvvm.surface.atomic.cas.i32", I32, {I64, I64, I32, I32, I32, I32, I32, I32}),
                                  {mode, h, c[0], c[1], c[2], c[3], lane0(cmp), lane0(val)});
        B.CreateStore(B.CreateVectorSplat(4, old), expected);
        return B.CreateICmpEQ(old, lane0(cmp));
      }
      r = B.CreateCall(X.decl("llvm.nvvm.surface.atomic.rmw.i32", I32, {I64, I64, I32, I32, I32, I32, I32}),
                       {mode, h, c[0], c[1], c[2], c[3], load ? (Value *)B.getInt32(0) : lane0(val)});
      if (store) return nullptr;
      return ci->getType()->isVectorTy() ? B.CreateVectorSplat(cast<FixedVectorType>(ci->getType())->getNumElements(), r) : r;
    }
    // a sample of a multisampled storage image is a texel of the 2D surface that holds all of them: NVIDIA's samples of a
    // pixel lie in a 1x1, 2x1, 2x2 or 4x2 block, sample i at (i & 1, i >> 1) up to four. NVIDIA's own lowering of
    // imageLoad(image2DMS) (nv.glv.multisample.image.coord_v2i, CPU oracle 22-dic) reads the block's shape from the
    // driver's per-binding table, which a heap handle has no entry in (MMU fault on K1 22-dic): the pipeline's count is
    // used instead (--samples, the tile kernel's)
    auto msCoord = [&](Value *sample, Value *&x0, Value *&x1) {
      if (X.samples < 2) fail("unsupported", "storage access to a multisampled texture without a known sample count");
      Value *s = B.CreateZExtOrTrunc(sample, I32);
      Value *dx = B.CreateOr(B.CreateAnd(s, 1), B.CreateAnd(B.CreateLShr(s, 1), 2)), *dy = B.CreateAnd(B.CreateLShr(s, 1), 1);
      if (X.samples >= 8) {   // 4x2, not in that order: read sample by sample with texture2d_ms on K1 22-dic
        dx = B.CreateAnd(B.CreateLShr(B.getInt32(0xE076), B.CreateShl(s, 1)), 3);
        dy = B.CreateAnd(B.CreateLShr(B.getInt32(0x56), s), 1);
      }
      x0 = B.CreateAdd(B.CreateShl(x0, X.samples >= 8 ? 2 : 1), dx);
      x1 = B.CreateAdd(B.CreateShl(x1, X.samples >= 4 ? 1 : 0), dy);
    };
    if (name.starts_with("air.write_texture_")) {
      TexInfo &t = texOf(arg(0), "texture write");
      if (!t.storage) fail("resource", "write to a texture not declared access::write/read_write");
      // (texture, coord, [layer,] texel, [lod,] access); a cube's: (texture, uint2 coord, face, texel, lod, access)
      // (Brave's ANGLE generateCubeMipmaps, ronda 57)
      // a texturecube_array's: (texture, uint2 coord, face, slice, texel, lod, access); its faces are layers
      // slice * 6 + face of a 2D array to the surface instructions, as a cube's
      const bool cubeArr = t.dim == "cubearray", cube = t.dim == "cube" || cubeArr;
      unsigned at = 1; Value *coord = arg(at++), *layer = isArray(t.dim) || cube ? arg(at++) : nullptr;
      Value *slice = cubeArr ? arg(at++) : nullptr;
      Value *sample = t.dim == "2dms" ? arg(at++) : nullptr;   // (texture, coord, sample, texel, lod, access)
      Value *texel = arg(at++);
      Value *lod = at + 1 < n ? arg(at) : nullptr;
      bool levelled = lod && !(isa<ConstantInt>(lod) && cast<ConstantInt>(lod)->isZero()) && !StringRef(t.dim).starts_with("2dms");
      Value *x0 = icomp(coord, 0), *x1 = spatial(t.dim) > 1 ? icomp(coord, 1) : UndefValue::get(I32);
      Value *x2 = spatial(t.dim) > 2 && !cube ? icomp(coord, 2) : UndefValue::get(I32);
      Value *l = layer ? B.CreateZExtOrTrunc(layer, I32) : UndefValue::get(I32);
      if (slice) l = B.CreateAdd(B.CreateMul(B.CreateZExtOrTrunc(slice, I32), B.getInt32(6)), l);
      if (sample) msCoord(sample, x0, x1);
      bool f = t.comp == "f";
      Value *v = f ? toF32(texel) : toI32(texel);
      Type *vt = v->getType();
      // a fragment with raster order groups: coherent storage-image access (mode 0x140, SUST/SULD .STRONG.SYS), as
      // NVIDIA's lowering of a GLSL `coherent` image inside the interlock (CPU oracle 19-dic, img_fsic: without it the
      // store stays in a non-coherent L1 and the next fragment of the pixel, on another SM, reads the old value; K1 fsic)
      B.CreateCall(X.decl(std::string("llvm.nvvm.surface.store.") + (f ? "v4f32" : "v4i32"), B.getVoidTy(), {I64, I64, I32, I32, I32, I32, vt}),
                   // a cube storage image is a 2D array of its faces to the surface instructions (NVIDIA's lowering of
                   // imageStore(imageCube, ivec3(xy, face)), CPU oracle 16-dic: mode 0xd44, x, y, undef, face)
                   {B.getInt64((X.rog ? 0x140 : 0xd40) | dimCode(cube ? "2darray" : t.dim)), B.CreateZExt(levelled ? X.storageLevelHandle(t, lod) : handle(t), I64), x0, x1, x2, l, v});
      return nullptr;
    }
    // depth2d[_array|_ms|_ms_array]::read is a texel read like a texture's (one component, {float, i8})
    if (name.starts_with("air.read_texture_") || name.starts_with("air.read_depth_")) {
      // a handle an argument buffer holds is read through the heap of sampled images when the call's access (its last
      // operand: 0 sample, 1 read, 2 write, 3 read_write) says the texture is not a storage one (probe_bindless)
      auto *acc = dyn_cast<ConstantInt>(arg(n - 1));
      bool sampledAccess = acc && acc->getZExtValue() <= 1;
      TexInfo &t = texOf(arg(0), "texture read", sampledAccess ? name : StringRef());
      // (texture, [read sampler,] coord, [layer,] [offset,] lod, access)
      unsigned at = arg(1)->getType()->isPointerTy() ? 2 : 1;
      // a cube's: uint2 coord, face; a cube array's: uint2 coord, face, slice. Both read a 2D array of their faces
      // (layer slice * 6 + face), storage or sampled alike
      const bool cubeArr = t.dim == "cubearray", cube = t.dim == "cube" || cubeArr;
      Value *coord = arg(at++), *layer = isArray(t.dim) || cube ? arg(at++) : nullptr;
      Value *slice = cubeArr ? arg(at++) : nullptr;
      Value *lod = nullptr;
      if (t.dim != "buffer") lod = (at + 2 < n) ? arg(at + 1) : (at + 1 < n ? arg(at) : nullptr);
      Value *x0 = icomp(coord, 0), *x1 = spatial(t.dim) > 1 ? icomp(coord, 1) : UndefValue::get(I32);
      Value *x2 = spatial(t.dim) > 2 && !cube ? icomp(coord, 2) : UndefValue::get(I32);
      Value *l = layer ? B.CreateZExtOrTrunc(layer, I32) : UndefValue::get(I32);
      if (slice) l = B.CreateAdd(B.CreateMul(B.CreateZExtOrTrunc(slice, I32), B.getInt32(6)), l);
      Value *lv = lod ? B.CreateZExtOrTrunc(lod, I32) : B.getInt32(0);
      Type *rt = texelTy(t);
      std::string sfx = t.comp == "f" ? "v4f32" : "v4i32";
      Value *r;
      if (!t.storage && cube) {
        // a sampled cube has no texel fetch on NVIDIA (tex.load on its faces as a 2D array reads 0, K1 21-dic
        // cubeval): the read samples the texel's centre, its direction on that face, at that level with a nearest
        // sampler, as the reference does
        GlobalVariable *sg = X.cubeReadSampler();
        if (!sg) fail("resource", "read of a sampled cube texture: no constexpr sampler slot left for its nearest sampler");
        Value *sz = B.CreateCall(X.decl("llvm.nvvm.tex.query.composite", FixedVectorType::get(I32, 4), {I32, I64, I32}),
                                 {B.getInt32(0), B.CreateZExt(handle(t), I64), lv});
        auto centre = [&](Value *p, Value *ext) {   // (2p + 1) / extent - 1
          Value *pf = B.CreateUIToFP(p, F32), *ef = B.CreateUIToFP(ext, F32);
          return B.CreateFSub(B.CreateFDiv(B.CreateFAdd(B.CreateFMul(pf, cf(B, F32, 2.0)), cf(B, F32, 1.0)), ef), cf(B, F32, 1.0));
        };
        Value *sc = centre(x0, B.CreateExtractElement(sz, (uint64_t)0)), *tc = centre(x1, B.CreateExtractElement(sz, (uint64_t)1));
        Value *one = cf(B, F32, 1.0), *mone = cf(B, F32, -1.0), *ns = B.CreateFNeg(sc), *nt = B.CreateFNeg(tc);
        Value *dirs[6][3] = {{one, nt, ns}, {mone, nt, sc}, {sc, one, tc}, {sc, mone, nt}, {sc, nt, one}, {ns, nt, mone}};
        Value *face = layer ? B.CreateZExtOrTrunc(layer, I32) : B.getInt32(0), *d3[3];
        for (unsigned c = 0; c < 3; ++c) {
          d3[c] = dirs[5][c];
          for (int f = 4; f >= 0; --f) d3[c] = B.CreateSelect(B.CreateICmpEQ(face, B.getInt32(f)), dirs[f][c], d3[c]);
        }
        Value *h = B.CreateZExt(B.CreateOr(handle(t), X.ldc(X.i32(), sg)), I64);
        Value *li = slice ? B.CreateZExtOrTrunc(slice, I32) : (Value *)UndefValue::get(I32);
        r = B.CreateCall(X.decl("llvm.nvvm.tex.fetch." + sfx, rt, {I32, I64, I64, F32, F32, F32, I32, F32}),
                         {B.getInt32(64 | 32 | dimCode(t.dim)), h, B.getInt64(0), d3[0], d3[1], d3[2], li, B.CreateUIToFP(lv, F32)});
      } else if (t.storage) {
        const bool ms = t.dim == "2dms";   // its "lod" operand is the sample
        if (ms) msCoord(lv, x0, x1);
        bool levelled = !ms && lod && !(isa<ConstantInt>(lod) && cast<ConstantInt>(lod)->isZero());
        r = B.CreateCall(X.decl("llvm.nvvm.surface.load." + sfx, rt, {I64, I64, I32, I32, I32, I32}),
                         {B.getInt64((X.rog ? 0x140 : 0x540) | dimCode(cube ? "2darray" : t.dim)), B.CreateZExt(levelled ? X.storageLevelHandle(t, lod) : handle(t), I64), x0, x1, x2, l});
      } else {
        bool ms = StringRef(t.dim).starts_with("2dms");
        unsigned mode = ms ? 256 | dimCode(t.dim) : t.dim == "buffer" ? dimCode(t.dim) : 32 | dimCode(cube ? "2darray" : t.dim);
        r = B.CreateCall(X.decl("llvm.nvvm.tex.load." + sfx, rt, {I32, I64, I64, I32, I32, I32, I32, I32, I32}),
                         {B.getInt32(mode), B.CreateZExt(handle(t), I64), B.getInt64(0), x0, x1, x2, l,
                          ms ? B.getInt32(0) : lv, ms ? lv : (Value *)UndefValue::get(I32)});
      }
      return texResult(ci, r);
    }
    // calculate_{clamped,unclamped}_lod_<dim>(texture, sampler, coord, i32): NVIDIA's lowering of textureQueryLod (CPU
    // oracle 15-dic): llvm.nvvm.tex.get.lod(64 | dim, h, 0, u, v, w, i1 clamped) -> float; implicit derivatives, so
    // fragment functions only (Metal's rule too)
    if (name.starts_with("air.calculate_clamped_lod_") || name.starts_with("air.calculate_unclamped_lod_")) {
      if (X.stage != "fragment") fail("intrinsic", name.str() + " outside a fragment function");
      TexInfo &t = texOf(arg(0), "sample", name); TexInfo &s = texOf(arg(1), "sampler", "", true);
      Value *coord = arg(2), *h = texHandle(t, &s);
      Value *u = fcomp(coord, 0), *v = spatial(t.dim) > 1 ? fcomp(coord, 1) : UndefValue::get(F32);
      Value *w = spatial(t.dim) > 2 ? fcomp(coord, 2) : UndefValue::get(F32);
      Value *r = B.CreateCall(X.decl("llvm.nvvm.tex.get.lod", F32, {I32, I64, I64, F32, F32, F32, B.getInt1Ty()}),
                              {B.getInt32(64 | dimCode(t.dim)), h, B.getInt64(0), u, v, w, B.getInt1(name.starts_with("air.calculate_clamped_lod_"))});
      return ci->getType()->isFloatTy() ? r : B.CreateFPCast(r, ci->getType());
    }
    // gather_compare_depth_*(texture, sampler, [i32,] coord, [layer,] reference, [offset,] ...): the four comparisons
    // of the footprint, NVIDIA's tex.gather.compare (as textureGather of a shadow sampler)
    bool compare = name.starts_with("air.sample_compare_") || name.starts_with("air.gather_compare_"), gather = name.starts_with("air.gather_");
    if (name.starts_with("air.sample_texture_") || name.starts_with("air.sample_depth_") || compare ||
        name.starts_with("air.gather_texture_") || name.starts_with("air.gather_depth_")) {
      TexInfo &t = texOf(arg(0), "sample", name); TexInfo &s = texOf(arg(1), "sampler", "", true);
      unsigned at = 2;
      if ((compare || name.starts_with("air.sample_depth_") || name.starts_with("air.gather_depth_")) &&
          arg(at)->getType()->isIntegerTy(32)) at++;  // the depth functions' leading i32
      Value *coord = arg(at++);
      Value *layer = isArray(t.dim) ? arg(at++) : nullptr;
      Value *ref = compare ? arg(at++) : nullptr;
      bool grad = name.contains("_grad");
      Value *ddx = nullptr, *ddy = nullptr;
      if (grad) { ddx = arg(at); ddy = arg(at + 1); at += 3; }
      Value *offset = nullptr, *lod = nullptr; bool isLod = false;
      int gatherComp = -1;
      for (unsigned i = at; i < n; ++i) {
        Value *v = arg(i);
        if (!offset && v->getType()->isVectorTy() && v->getType()->getScalarType()->isIntegerTy(32) && t.dim != "cube") { offset = v; continue; }
        if (!grad && !lod && v->getType()->isFloatingPointTy() && i > at && arg(i - 1)->getType()->isIntegerTy(1)) {
          auto *flag = dyn_cast<ConstantInt>(arg(i - 1));
          if (!flag) {
            // a run-time level/bias choice (a function constant Apple's compiler left as a value): both samples, unconditional
            // (an implicit-derivative one stays in uniform control flow), and the one the flag names (PB7)
            Value *c = arg(i - 1);
            auto *a = cast<CallInst>(ci->clone()), *b = cast<CallInst>(ci->clone());
            a->setArgOperand(i - 1, B.getTrue()); b->setArgOperand(i - 1, B.getFalse());
            a->insertBefore(ci); b->insertBefore(ci);
            Value *ra = texture(a, name), *rb = texture(b, name);
            a->eraseFromParent(); b->eraseFromParent();
            return B.CreateSelect(c, ra, rb);
          }
          isLod = flag->isOne(); lod = v; ++i;  // skip the min-LOD clamp that follows
          continue;
        }
        if (gather && v->getType()->isIntegerTy(32) && i + 1 == n - 0) gatherComp = 0;
      }
      if (gather) {
        // gather(texture, sampler, coord, [layer,] offset, component, access)
        auto *c = dyn_cast<ConstantInt>(arg(n - 2));
        gatherComp = c ? (int)c->getZExtValue() : 0;
      }
      if (offset && isa<Constant>(offset) && cast<Constant>(offset)->isZeroValue()) offset = nullptr;
      // a run-time offset (QuartzCore's simple_rim: from a uniform) takes the same intrinsic as a constant one: NVIDIA's
      // frontend lowers OpImageSampleImplicitLod with a non-constant Offset to tex.fetch.offset with the offset in
      // registers (CPU oracle, 2026-12-04; Vulkan's validation allows Offset only on gathers, the driver's lowering
      // does not care), and gathers likewise (textureGatherOffset with a uniform offset)
      unsigned mode = 64 | dimCode(t.dim);
      if (lod && !isLod && X.stage != "fragment") { isLod = true; lod = cf(B, X.f32(), 0.0); }  // no derivatives outside fragments
      if (lod && isLod) mode |= 32;
      else if (lod && !(isa<ConstantFP>(lod) && cast<ConstantFP>(lod)->isZero())) mode |= 16;
      else lod = nullptr;
      Value *h = texHandle(t, &s);
      Value *u = fcomp(coord, 0), *v = spatial(t.dim) > 1 ? fcomp(coord, 1) : UndefValue::get(F32);
      Value *w = spatial(t.dim) > 2 ? fcomp(coord, 2) : UndefValue::get(F32);
      Value *li = UndefValue::get(I32);
      if (layer) li = layer->getType()->isIntegerTy() ? B.CreateZExtOrTrunc(layer, I32)
                     : (Value *)B.CreateCall(X.decl("llvm.nvvm.cvt.i32.f32", I32, {I32, F32}, true), {B.getInt32(68), B.CreateFPExt(layer, F32)});
      Value *lf = lod ? (lod->getType()->isFloatTy() ? lod : B.CreateFPExt(lod, F32)) : UndefValue::get(F32);
      Type *rt = texelTy(t); std::string sfx = t.comp == "f" ? "v4f32" : "v4i32";
      Value *r;
      if (gather) {
        std::vector<Value *> a = {B.getInt32(64 | dimCode(t.dim)), h, B.getInt64(0), u, v, w, li, B.getInt32(gatherComp)};
        std::vector<Type *> ty = {I32, I64, I64, F32, F32, F32, I32, I32};
        std::string fn = "llvm.nvvm.tex.gather." + sfx;
        if (ref) { a.push_back(B.CreateFPExt(ref, F32)); ty.push_back(F32); fn = "llvm.nvvm.tex.gather.compare." + sfx; a[7] = B.getInt32(0); }
        if (offset) {
          // NVIDIA's own lowering of textureGatherOffset (CPU oracle, 2026-12-04: a constant and a run-time offset
          // alike): llvm.nvvm.tex.gather.offset.<ty>(mode, h, 0, u, v, w, layer, ox, oy, oz, component)
          // with a reference (textureGatherOffset of a shadow sampler, CPU oracle 14-dic): gather.compare.offset
          // (mode, h, 0, u, v, w, layer, ox, oy, oz, component 0, ref)
          Value *rf = ref ? a.back() : nullptr;
          if (ref) { a.pop_back(); ty.pop_back(); }
          a.pop_back(); ty.pop_back();
          for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? icomp(offset, c) : UndefValue::get(I32)); ty.push_back(I32); }
          a.push_back(B.getInt32(ref ? 0 : gatherComp)); ty.push_back(I32);
          fn = "llvm.nvvm.tex.gather.offset." + sfx;
          if (ref) { a.push_back(rf); ty.push_back(F32); fn = "llvm.nvvm.tex.gather.compare.offset." + sfx; }
        }
        r = B.CreateCall(X.decl(fn, rt, ty), a);
      } else if (grad) {
        std::vector<Value *> a = {B.getInt32(64 | dimCode(t.dim)), h, B.getInt64(0), u, v, w, li};
        std::vector<Type *> ty = {I32, I64, I64, F32, F32, F32, I32};
        for (Value *d : {ddx, ddy}) for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? fcomp(d, c) : UndefValue::get(F32)); ty.push_back(F32); }
        // NVIDIA's lowering of textureGrad{,Offset} on plain and shadow samplers (CPU oracle 14-dic): offsets after the
        // gradients, the reference last: tex.fetch[.compare].grad[.offset]
        if (offset) for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? icomp(offset, c) : UndefValue::get(I32)); ty.push_back(I32); }
        if (ref) { a.push_back(B.CreateFPExt(ref, F32)); ty.push_back(F32); }
        r = B.CreateCall(X.decl(std::string("llvm.nvvm.tex.fetch.") + (ref ? "compare." : "") + "grad" + (offset ? ".offset." : ".") + sfx, rt, ty), a);
      } else {
        std::vector<Value *> a = {B.getInt32(mode), h, B.getInt64(0), u, v, w, li, lf};
        std::vector<Type *> ty = {I32, I64, I64, F32, F32, F32, I32, F32};
        std::string fn = "llvm.nvvm.tex.fetch." + sfx;
        if (offset) {
          for (unsigned c = 0; c < 3; ++c) { a.push_back(c < spatial(t.dim) ? icomp(offset, c) : UndefValue::get(I32)); ty.push_back(I32); }
          fn = "llvm.nvvm.tex.fetch.offset." + sfx;
        }
        // the reference goes last, after the offsets when there are some (CPU oracle 14-dic: tex.fetch.compare.offset)
        if (ref) { a.push_back(B.CreateFPExt(ref, F32)); ty.push_back(F32); fn = std::string("llvm.nvvm.tex.fetch.compare.") + (offset ? "offset." : "") + sfx; }
        r = B.CreateCall(X.decl(fn, rt, ty), a);
      }
      return texResult(ci, r);
    }
    fail("intrinsic", "texture operation " + name);
  }

  Value *shfl(const char *kind, Value *v, Value *lane, unsigned c) {
    // llvm.nvvm.shfl.<kind>.i32p(i32 v, i32 lane, i32 c) -> {i32, i1}; 32-bit values only, wider ones by halves
    Type *t = v->getType(); unsigned bits = t->getPrimitiveSizeInBits();
    if (auto *vt = dyn_cast<FixedVectorType>(t)) {
      Value *r = UndefValue::get(vt);
      for (unsigned i = 0; i < vt->getNumElements(); ++i) r = B.CreateInsertElement(r, shfl(kind, B.CreateExtractElement(v, i), lane, c), i);
      return r;
    }
    auto f = X.decl(std::string("llvm.nvvm.shfl.") + kind + ".i32p", StructType::get(X.C, {X.i32(), B.getInt1Ty()}), {X.i32(), X.i32(), X.i32()});
    auto one = [&](Value *w) { return B.CreateExtractValue(B.CreateCall(f, {w, lane, B.getInt32(c)}), 0); };
    if (bits == 64) {
      Value *w = B.CreateBitCast(v, FixedVectorType::get(X.i32(), 2));
      Value *lo = one(B.CreateExtractElement(w, uint64_t(0))), *hi = one(B.CreateExtractElement(w, 1));
      Value *r = B.CreateInsertElement(B.CreateInsertElement(UndefValue::get(w->getType()), lo, uint64_t(0)), hi, 1);
      return B.CreateBitCast(r, t);
    }
    if (bits > 32) fail("intrinsic", "SIMD shuffle of a value wider than 64 bits");
    Value *w = t->isIntegerTy(32) ? v : t->isFloatTy() ? B.CreateBitCast(v, X.i32()) : t->isHalfTy() ? B.CreateZExt(B.CreateBitCast(v, B.getInt16Ty()), X.i32()) : B.CreateZExtOrTrunc(v, X.i32());
    Value *r = one(w);
    if (t->isIntegerTy(32)) return r;
    if (t->isFloatTy()) return B.CreateBitCast(r, t);
    if (t->isHalfTy()) return B.CreateBitCast(B.CreateTrunc(r, B.getInt16Ty()), t);
    return B.CreateTrunc(r, t);
  }
  // llvm.agx2.{f16,f32}matmad{4x4,8x8}(a, b, c): the simdgroup's 4x4 or 8x8 c + a * b, two elements per lane (MPS's A14
  // Winograd kernels, mediaanalysisd). Lane layout after metal2vulkan's translator (C) Anees Iqbal, LGPL-3.0-or-later:
  // for step k a lane takes element k & 1 of the a held by lane (l & maskA) | ak and both elements of the b held by lane
  // (l & maskB) | bk, inside its 32-lane group
  Value *agxMatmad(CallInst *ci, StringRef n) {
    unsigned dim = n == "llvm.agx2.f16matmad4x4.v2f16" || n == "llvm.agx2.f32matmad4x4.v2f32" ? 4 :
                   n == "llvm.agx2.f16matmad8x8.v2f16" || n == "llvm.agx2.f32matmad8x8.v2f32" ? 8 : 0;
    auto *vt = dyn_cast<FixedVectorType>(ci->getType());
    if (!dim || X.stage != "kernel" || ci->arg_size() != 3 || !vt || vt->getNumElements() != 2)
      fail("unsupported", "Apple GPU intrinsic " + n.str());
    X.usesSubgroup = true;
    Value *lane = X.sreg(12), *r = ci->getArgOperand(2);
    Value *keyA = B.CreateAnd(lane, B.getInt32(dim == 4 ? 0x1e : 0x16));
    Value *keyB = B.CreateAnd(lane, B.getInt32(dim == 4 ? 0x19 : 0x09));
    Type *et = vt->getElementType();
    auto fma = X.decl(std::string("llvm.fma.") + (et->isHalfTy() ? "f16" : "f32"), et, {et, et, et});
    for (unsigned k = 0; k < dim; k++) {
      const unsigned ak = dim == 4 ? (k >> 1) & 1 : ((k & 4) << 1) | ((k >> 1) & 1);
      const unsigned bk = dim == 4 ? k << 1 : ((k & 3) << 1) | ((k & 4) << 2);
      Value *a = shfl("idx", B.CreateExtractElement(ci->getArgOperand(0), uint64_t(k & 1)), B.CreateOr(keyA, B.getInt32(ak)), 31);
      Value *b = shfl("idx", ci->getArgOperand(1), B.CreateOr(keyB, B.getInt32(bk)), 31);
      for (unsigned c = 0; c < 2; c++)
        r = B.CreateInsertElement(r, B.CreateCall(fma, {a, B.CreateExtractElement(b, uint64_t(c)), B.CreateExtractElement(r, uint64_t(c))}), uint64_t(c));
    }
    return r;
  }
  Value *ballot(Value *p) {
    auto f = X.decl("llvm.nvvm.vote", StructType::get(X.C, {X.i32(), B.getInt1Ty()}), {X.i32(), B.getInt1Ty()});
    return B.CreateExtractValue(B.CreateCall(f, {B.getInt32(3), p}), 0);
  }
  Value *vote(unsigned mode, Value *p) {
    auto f = X.decl("llvm.nvvm.vote", StructType::get(X.C, {X.i32(), B.getInt1Ty()}), {X.i32(), B.getInt1Ty()});
    return B.CreateExtractValue(B.CreateCall(f, {B.getInt32(mode), p}), 1);
  }
  Value *combine(StringRef op, Value *a, Value *b, bool sgn) {
    bool fp = a->getType()->getScalarType()->isFloatingPointTy();
    if (op == "sum") return fp ? B.CreateFAdd(a, b) : B.CreateAdd(a, b);
    if (op == "product") return fp ? B.CreateFMul(a, b) : B.CreateMul(a, b);
    if (op == "min") return fp ? B.CreateBinaryIntrinsic(Intrinsic::minnum, a, b) : B.CreateBinaryIntrinsic(sgn ? Intrinsic::smin : Intrinsic::umin, a, b);
    if (op == "max") return fp ? B.CreateBinaryIntrinsic(Intrinsic::maxnum, a, b) : B.CreateBinaryIntrinsic(sgn ? Intrinsic::smax : Intrinsic::umax, a, b);
    if (op == "and") return B.CreateAnd(a, b);
    if (op == "or") return B.CreateOr(a, b);
    if (op == "xor") return B.CreateXor(a, b);
    fail("intrinsic", "SIMD reduction " + op);
  }
  // reduction / scan over the active lanes of the SIMD group (or of a quad when width is 4): a loop over the lanes of the
  // active mask, each value fetched with shfl.idx, so inactive lanes never contribute (Metal's semantics)
  Value *reduce(StringRef op, Value *x, bool sgn, unsigned width, int scan /*0 none, 1 inclusive, 2 exclusive*/) {
    Function *F = B.GetInsertBlock()->getParent();
    Value *mask = ballot(B.getTrue());
    Value *lane = X.sreg(12);
    if (width == 4) {
      Value *quad = B.CreateAnd(lane, B.getInt32(~3u));
      mask = B.CreateAnd(B.CreateLShr(mask, quad), B.getInt32(0xf));
      mask = B.CreateShl(mask, quad);
    }
    BasicBlock *pre = B.GetInsertBlock();
    BasicBlock *loop = BasicBlock::Create(X.C, "simd.loop", F), *body = BasicBlock::Create(X.C, "simd.body", F),
               *done = BasicBlock::Create(X.C, "simd.done", F);
    // move what followed the insertion point into done
    Instruction *ip = &*B.GetInsertPoint();
    done->splice(done->end(), pre, ip->getIterator(), pre->end());
    for (BasicBlock *succ : successors(done)) for (PHINode &phi : succ->phis()) phi.replaceIncomingBlockWith(pre, done);
    // a whole-warp reduction of a 32-bit integer is one REDUX, as NVIDIA's own lowering does it (vote.ballot == all
    // lanes -> syncwarp + llvm.nvvm.redux(op)); opcodes checked with nvdisasm: 0 SUM, 1 SUM.S32, 2 MIN, 3 MIN.S32,
    // 4 MAX, 5 MAX.S32, 8 OR, 10 XOR (6/7 print as a bare REDUX and are left to the loop until confirmed)
    int rop = -1;
    if (scan == 0 && width == 32 && x->getType()->isIntegerTy(32)) {
      if (op == "sum") rop = 0; else if (op == "min") rop = sgn ? 3 : 2; else if (op == "max") rop = sgn ? 5 : 4;
      else if (op == "or") rop = 8; else if (op == "xor") rop = 10;
    }
    BasicBlock *fast = nullptr; Value *rfast = nullptr;
    B.SetInsertPoint(pre);
    if (rop >= 0) {
      fast = BasicBlock::Create(X.C, "simd.redux", F);
      // its own ballot: compared with the loop's mask, the two tests on one value become a switch, which NVIDIA's
      // compiler lowers to a BRX through a constant-bank jump table (NVuc sections 16 and 0x1210), which the driver's own
      // NVuc of this kernel does not have (build_payload requires the same sections)
      B.CreateCondBr(B.CreateICmpEQ(ballot(B.getTrue()), B.getInt32(-1)), fast, loop);
      B.SetInsertPoint(fast);
      auto sw = X.decl("llvm.nvvm.syncwarp", B.getVoidTy(), {X.i32(), X.i32()});
      cast<Function>(sw.getCallee())->addFnAttr(Attribute::Convergent);
      B.CreateCall(sw, {B.getInt32(0), mask});
      rfast = B.CreateCall(X.decl("llvm.nvvm.redux", X.i32(), {X.i32(), X.i32()}), {B.getInt32(rop), x});
      B.CreateBr(done);
    } else {
      B.CreateBr(loop);
    }
    B.SetInsertPoint(loop);
    PHINode *m = B.CreatePHI(X.i32(), 2), *acc = B.CreatePHI(x->getType(), 2), *have = B.CreatePHI(B.getInt1Ty(), 2);
    m->addIncoming(mask, pre); acc->addIncoming(UndefValue::get(x->getType()), pre); have->addIncoming(B.getFalse(), pre);
    B.CreateCondBr(B.CreateICmpEQ(m, B.getInt32(0)), done, body);
    B.SetInsertPoint(body);
    Value *j = B.CreateBinaryIntrinsic(Intrinsic::cttz, m, B.getTrue());
    Value *vj = shfl("idx", x, j, 31);
    Value *take = scan == 0 ? (Value *)B.getTrue() : scan == 1 ? B.CreateICmpULE(j, lane) : B.CreateICmpULT(j, lane);
    Value *nacc = B.CreateSelect(have, combine(op, acc, vj, sgn), vj);
    Value *acc2 = B.CreateSelect(take, nacc, acc), *have2 = B.CreateOr(have, take);
    Value *m2 = B.CreateAnd(m, B.CreateSub(m, B.getInt32(1)));
    m->addIncoming(m2, body); acc->addIncoming(acc2, body); have->addIncoming(have2, body);
    B.CreateBr(loop);
    B.SetInsertPoint(done, done->begin());
    Value *r = acc;
    if (fast) {
      PHINode *j = B.CreatePHI(x->getType(), 2);
      j->addIncoming(rfast, fast); j->addIncoming(acc, loop);
      r = j;
    }
    if (scan == 2) {  // the first lane's exclusive scan is the identity
      bool fp = x->getType()->getScalarType()->isFloatingPointTy();
      Constant *id = op == "sum" || op == "or" || op == "xor" ? Constant::getNullValue(x->getType())
                     : op == "product" ? (fp ? ConstantFP::get(x->getType(), 1.0) : ConstantInt::get(x->getType(), 1)) : nullptr;
      if (!id) fail("intrinsic", "exclusive SIMD scan of " + op);
      r = B.CreateSelect(have, acc, id);
    }
    return r;
  }

  Value *simd(CallInst *ci, StringRef name) {
    X.usesSubgroup = true;
    auto arg = [&](unsigned i) { return ci->getArgOperand(i); };
    StringRef s = name.drop_front(4);  // simd_sum.u.i32 / quad_shuffle.u.i32
    bool quad = s.starts_with("quad_");
    StringRef op = s.drop_front(5).split('.').first;
    bool sgn = s.contains(".s.");
    unsigned c = quad ? 0x1c1f : 31, w = quad ? 4 : 32;
    auto lane16 = [&](Value *v) { return B.CreateZExtOrTrunc(v, X.i32()); };
    if (op == "shuffle") return quad ? shfl("idx", arg(0), lane16(arg(1)), c) : shfl("idx", arg(0), lane16(arg(1)), 31);
    if (op == "broadcast") return shfl("idx", arg(0), lane16(arg(1)), c);
    if (op == "shuffle_xor") return shfl("bfly", arg(0), lane16(arg(1)), c);
    if (op == "shuffle_up") return shfl("up", arg(0), lane16(arg(1)), quad ? 0x1c00 : 0);
    if (op == "shuffle_down") return shfl("down", arg(0), lane16(arg(1)), c);
    if (op == "shuffle_rotate_down" || op == "shuffle_rotate_up") {
      // the lane (i ± delta) mod w of this simdgroup (w = 32) or quad (w = 4)
      Value *lane = X.sreg(12), *d = B.CreateAnd(lane16(arg(1)), B.getInt32(w - 1));
      Value *in = B.CreateAnd(lane, B.getInt32(w - 1));
      Value *j = B.CreateAnd(op == "shuffle_rotate_down" ? B.CreateAdd(in, d) : B.CreateSub(in, d), B.getInt32(w - 1));
      return shfl("idx", arg(0), B.CreateOr(B.CreateAnd(lane, B.getInt32(~(w - 1))), j), 31);
    }
    if (op == "shuffle_and_fill_down" || op == "shuffle_and_fill_up") {
      // (data, filling, delta[, modulo]): the simdgroup (quad) in segments of `modulo` lanes (the whole group when
      // absent, 0 or wider); lane i of a segment takes data from lane i ± delta of its segment, or, past the segment's
      // end (down) or before its start (up), filling from the lane delta wraps to
      Value *lane = X.sreg(12), *d = lane16(arg(2));
      Value *m = ci->arg_size() > 3 ? lane16(arg(3)) : B.getInt32(w);
      m = B.CreateSelect(B.CreateOr(B.CreateICmpEQ(m, B.getInt32(0)), B.CreateICmpUGT(m, B.getInt32(w))), B.getInt32(w), m);
      Value *grp = B.CreateAnd(lane, B.getInt32(~(w - 1))), *in = B.CreateAnd(lane, B.getInt32(w - 1));
      Value *li = B.CreateURem(in, m), *seg = B.CreateAdd(grp, B.CreateSub(in, li));
      Value *own, *src;
      if (op == "shuffle_and_fill_down") {
        Value *j = B.CreateAdd(li, d);
        own = B.CreateICmpULT(j, m);
        src = B.CreateSelect(own, j, B.CreateSub(j, m));
      } else {
        own = B.CreateICmpUGE(li, d);
        src = B.CreateSelect(own, B.CreateSub(li, d), B.CreateSub(B.CreateAdd(li, m), d));
      }
      src = B.CreateAnd(B.CreateAdd(seg, src), B.getInt32(31));
      Value *a = shfl("idx", arg(0), src, 31), *f = shfl("idx", arg(1), src, 31);
      return B.CreateSelect(own, a, f);
    }
    if (op == "broadcast_first") {
      Value *first = B.CreateBinaryIntrinsic(Intrinsic::cttz, ballot(B.getTrue()), B.getTrue());
      return shfl("idx", arg(0), first, 31);
    }
    if (op == "ballot") {
      Value *b = ballot(arg(0));
      if (quad) b = B.CreateAnd(B.CreateLShr(b, B.CreateAnd(X.sreg(12), B.getInt32(~3u))), B.getInt32(0xf));
      return B.CreateZExt(b, ci->getType());
    }
    if ((op == "all" || op == "any") && quad) {
      // the lanes of this thread's quad in the warp ballot: any = some active lane of the quad has it, all = every
      // active lane of the quad has it (the active ones are the quad's lanes of ballot(true))
      auto q = [&](Value *p) { return B.CreateAnd(B.CreateLShr(ballot(p), B.CreateAnd(X.sreg(12), B.getInt32(~3u))), B.getInt32(0xf)); };
      Value *p = B.CreateICmpNE(B.CreateZExt(arg(0), X.i32()), B.getInt32(0));
      Value *r = op == "any" ? B.CreateICmpNE(q(p), B.getInt32(0)) : B.CreateICmpEQ(q(p), q(B.getTrue()));
      return B.CreateZExtOrTrunc(r, ci->getType());
    }
    if (op == "all") return vote(0, arg(0));
    if (op == "any") return vote(1, arg(0));
    if (op == "is_first") {
      Value *first = B.CreateBinaryIntrinsic(Intrinsic::cttz, ballot(B.getTrue()), B.getTrue());
      return B.CreateICmpEQ(X.sreg(12), first);
    }
    if (op == "active_threads_mask") return B.CreateZExt(ballot(B.getTrue()), ci->getType());
    if (op.starts_with("prefix_inclusive_")) return reduce(op.drop_front(17), arg(0), sgn, w, 1);
    if (op.starts_with("prefix_exclusive_")) return reduce(op.drop_front(17), arg(0), sgn, w, 2);
    if (op == "sum" || op == "product" || op == "min" || op == "max" || op == "and" || op == "or" || op == "xor")
      return reduce(op, arg(0), sgn, w, 0);
    fail("intrinsic", name);
  }

  // Metal ray tracing without intersection functions, as NVIDIA's own ray query (shader/nvvm_graphics/RQ-ABI.md,
  // measured from glvkspirv on GLSL rayQuery*). Apple's operands (metal 32023.883, fixtures/rt-src/rt_intersect.metal,
  // one option per kernel, compiled on the Mac 12-dic): after the ray and the structure ([mask] with instancing), the
  // options are nine i32 and the trailing i1s:
  //   c0 winding (1 counterclockwise)    c1 triangle cull (1 front, 2 back)   c2 geometry cull (1 triangle, 2 box)
  //   c3 opacity cull (1 opaque, 2 non-opaque)   c4 forced opacity (1 opaque, 2 non-opaque)
  //   c5 the geometry types assumed (1 triangle, 2 box, 3 both: a hint)   c6 c7 -1   c8 0   last i1 accept_any
  // As Vulkan ray flags (SPIR-V RayFlags). Winding: NVGMetal builds every instance with the facing flip set, so that
  // Metal's default clockwise winding is the front (metal/core/README-rt.md); counterclockwise swaps the culling and
  // inverts front_facing.
  struct RqOpts { Value *flags, *ccw; };
  std::map<Value *, Value *> rqCcw;   // query -> its winding, for front_facing reads
  RqOpts rqOpts(CallInst *ci, unsigned c0, unsigned anyIdx, bool inst) {
    for (unsigned k : {6u, 7u, 8u}) {
      auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(c0 + k));
      if (!c || c->getSExtValue() != (k == 8 ? 0 : -1))
        fail("unsupported", "ray tracing call with operand " + std::to_string(c0 + k) + " not at its measured value");
    }
    if (inst) {
      auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(c0 + 9));
      if (!c || !c->isZero()) fail("unsupported", "ray tracing call with operand " + std::to_string(c0 + 9) + " set (not measured)");
    }
    const int64_t top[6] = {1, 2, 2, 2, 2, 7};  // largest of c0..c5 (c5: assumed geometry types, triangle 1, box 2, curve 4; a hint)
    for (unsigned k = 0; k < 6; ++k)
      if (auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(c0 + k)); c && (c->getSExtValue() < 0 || c->getSExtValue() > top[k]))
        fail("unsupported", "ray tracing call with option operand " + std::to_string(c0 + k) + " = " + std::to_string(c->getSExtValue()) + " (not measured)");
    Type *i32 = B.getInt32Ty();
    auto op = [&](unsigned k) { return B.CreateZExtOrTrunc(ci->getArgOperand(c0 + k), i32); };
    auto eq = [&](Value *v, unsigned x) { return B.CreateICmpEQ(v, B.getInt32(x)); };
    auto bit = [&](Value *cond, unsigned f) { return B.CreateSelect(cond, B.getInt32(f), B.getInt32(0)); };
    Value *ccw = eq(op(0), 1), *tc = op(1), *gc = op(2), *oc = op(3), *fo = op(4);
    Value *front = B.CreateSelect(ccw, eq(tc, 2), eq(tc, 1)), *back = B.CreateSelect(ccw, eq(tc, 1), eq(tc, 2));
    Value *f = B.getInt32(0);
    f = B.CreateOr(f, bit(eq(fo, 1), 0x1));      // OpaqueKHR
    f = B.CreateOr(f, bit(eq(fo, 2), 0x2));      // NoOpaqueKHR
    f = B.CreateOr(f, bit(B.CreateICmpNE(B.CreateZExt(ci->getArgOperand(anyIdx), i32), B.getInt32(0)), 0x4));  // TerminateOnFirstHit
    f = B.CreateOr(f, bit(back, 0x10));          // CullBackFacingTriangles
    f = B.CreateOr(f, bit(front, 0x20));         // CullFrontFacingTriangles
    f = B.CreateOr(f, bit(eq(oc, 1), 0x40));     // CullOpaque
    f = B.CreateOr(f, bit(eq(oc, 2), 0x80));     // CullNoOpaque
    f = B.CreateOr(f, bit(eq(gc, 1), 0x100));    // SkipTriangles
    f = B.CreateOr(f, bit(eq(gc, 2), 0x200));    // SkipAABBs
    return {B.CreateTrunc(f, B.getInt16Ty()), ccw};
  }
  Value *rqQuery() {
    auto *st = StructType::getTypeByName(X.C, "struct.RTCRayQuery");
    if (!st) {
      Type *i8 = B.getInt8Ty(), *i16 = B.getInt16Ty(), *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy();
      Type *f3 = ArrayType::get(f, 3);
      // the layout NVIDIA's frontend gives the query (results/620.70.06-sm120/ir/rq_*.comp.ll)
      st = StructType::create(X.C, {i64, ArrayType::get(i32, 12), f3, f, f3, f, i16, i8, i8, i8, i8, i8, i8, f, i32, i32, i32,
                                    i32, i32, i32, i32, i32, f3, f3, f3, f3, f, f, f, f, i32, i64, ArrayType::get(i32, 2),
                                    ArrayType::get(i32, 2)}, "struct.RTCRayQuery");
    }
    auto *g = new GlobalVariable(X.M, st, false, GlobalValue::InternalLinkage, UndefValue::get(st), "nvmtl.rq", nullptr,
                                 GlobalValue::NotThreadLocal, 5);
    std::string cast = "nv.glv.globalvaraddrspacecast" + g->getName().str();
    return B.CreateCall(X.decl(cast, B.getPtrTy(), {g->getType()}), {g});
  }
  // tags of an intersect / intersection_query family: [instancing.][triangle_data] only
  void rqTags(StringRef tags, const std::string &what, bool &inst, bool &tri, bool &cd, bool *ws = nullptr) {
    inst = tri = cd = false; if (ws) *ws = false;
    if (tags.empty()) return;
    SmallVector<StringRef, 4> tok; tags.split(tok, '.');
    for (StringRef t : tok) {
      if (t == "instancing" && !inst) inst = true;
      else if (t == "triangle_data" && !tri) tri = true;
      else if (t == "curve_data" && !cd) cd = true;
      else if (t == "world_space_data" && ws && inst && !*ws) *ws = true;
      else fail("unsupported", what + " with " + t.str() + " (only [instancing,] triangle_data[, world_space_data] is lowered)");
    }
  }
  void rqTrace(Value *q, CallInst *ci, unsigned base, bool inst, Value *flags) {
    // base: origin, direction, tmin, tmax, structure, [mask]
    Value *as = B.CreatePtrToInt(ci->getArgOperand(base + 4), B.getInt64Ty());
    Value *mask = inst ? B.CreateTrunc(ci->getArgOperand(base + 5), B.getInt8Ty()) : (Value *)B.getInt8(0xff);
    Value *org = ci->getArgOperand(base), *dir = ci->getArgOperand(base + 1);
    auto e = [&](Value *v, unsigned i) { return B.CreateExtractElement(v, i); };
    Type *pt = B.getPtrTy(), *i16 = B.getInt16Ty(), *f = B.getFloatTy();
    B.CreateCall(X.decl("nv_rq_trace", B.getVoidTy(), {pt, i16, i16, B.getInt64Ty(), i16, B.getInt8Ty(), f, f, f, f, f, f, f, f}),
                 {q, B.getInt16(0), B.getInt16(2), as, flags, mask, e(org, 0), e(org, 1), e(org, 2), ci->getArgOperand(base + 2),
                  e(dir, 0), e(dir, 1), e(dir, 2), ci->getArgOperand(base + 3)});
  }
  Value *rqRead(Value *q, const std::string &fn, Type *t) {
    return B.CreateCall(X.decl("nv_rq_" + fn, t, {B.getPtrTy(), B.getInt16Ty()}), {q, B.getInt16(0)});
  }
  // M36 curves: a box candidate of a curve geometry is intersected by the linked __nvg_curve (mathlib/curve_rt.c, which
  // finds the segment through the structure's header) and committed like a box; the query never shows it to the shader.
  // st: allocas of the committed curve {u, instance, geometry, primitive} and of the query's {structure, flags}
  struct CurveState { Value *u, *inst, *geom, *prim, *as, *flags, *t; };
  CurveState curveState(Function *F) {
    IRBuilder<> A(&*F->getEntryBlock().getFirstInsertionPt());
    CurveState s = {A.CreateAlloca(A.getFloatTy()), A.CreateAlloca(A.getInt32Ty()), A.CreateAlloca(A.getInt32Ty()),
                    A.CreateAlloca(A.getInt32Ty()), A.CreateAlloca(A.getInt64Ty()), A.CreateAlloca(A.getInt32Ty()),
                    A.CreateAlloca(A.getFloatTy())};
    return s;
  }
  void curveReset(const CurveState &s, Value *structure, Value *flags) {
    B.CreateStore(B.CreatePtrToInt(structure, B.getInt64Ty()), s.as);
    B.CreateStore(B.CreateZExt(flags, B.getInt32Ty()), s.flags);
    B.CreateStore(ConstantFP::get(B.getFloatTy(), 0.0), s.u);
    B.CreateStore(B.getInt32(-1), s.prim);
  }
  // at a box candidate: branches to other (not a curve), or to head (the curve was committed or missed)
  void curveCandidate(Value *q, const CurveState &s, BasicBlock *head, BasicBlock *other) {
    Type *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy(), *pt = B.getPtrTy();
    Function *F = head->getParent();
    Value *inst = rqRead(q, "read_candidate_instance_idx", i32), *geom = rqRead(q, "read_candidate_geometry_idx", i32),
          *prim = rqRead(q, "read_candidate_primitive_idx", i32);
    std::vector<Value *> a = {B.CreateLoad(i64, s.as), B.CreateLoad(i32, s.flags), inst, geom, prim};
    for (const char *w : {"origin", "direction"})
      for (char c : {'x', 'y', 'z'}) a.push_back(rqRead(q, std::string("read_candidate_object_ray_") + w + "_" + c, f));
    a.push_back(rqRead(q, "read_ray_tmin", f));
    a.push_back(rqRead(q, "read_committed_ray_tmax", f));
    Value *u = B.CreateAlloca(f);   // moved to the entry block below
    cast<AllocaInst>(u)->moveBefore(&*F->getEntryBlock().getFirstInsertionPt());
    a.push_back(s.t); a.push_back(u);
    Value *r = B.CreateCall(X.decl("__nvg_curve", i32, {i64, i32, i32, i32, i32, f, f, f, f, f, f, f, f, pt, pt}), a);
    BasicBlock *hit = BasicBlock::Create(X.C, "curve.commit", F);
    SwitchInst *sw = B.CreateSwitch(r, head);
    sw->addCase(B.getInt32(0), other);
    sw->addCase(B.getInt32(1), hit);
    B.SetInsertPoint(hit);
    B.CreateStore(B.CreateLoad(f, u), s.u);
    B.CreateStore(inst, s.inst); B.CreateStore(geom, s.geom); B.CreateStore(prim, s.prim);
    B.CreateCall(X.decl("nv_rq_commit_procedural_primitive_hit", B.getVoidTy(), {pt, B.getInt16Ty(), f}),
                 {q, B.getInt16(0), B.CreateLoad(f, s.t)});
    B.CreateBr(head);
  }
  // Metal's committed intersection type: a committed box that is the curve committed above is a curve (3)
  Value *curveStatus(Value *q, const CurveState &s) {
    Type *i32 = B.getInt32Ty();
    Value *st = B.CreateZExt(rqRead(q, "read_committed_status", B.getInt8Ty()), i32);
    Value *is = B.CreateICmpEQ(st, B.getInt32(2));
    const std::pair<const char *, Value *> ids[] = {{"instance_idx", s.inst}, {"geometry_idx", s.geom}, {"primitive_idx", s.prim}};
    for (auto &k : ids)
      is = B.CreateAnd(is, B.CreateICmpEQ(rqRead(q, std::string("read_committed_") + k.first, i32), B.CreateLoad(i32, k.second)));
    return B.CreateSelect(is, B.getInt32(3), st);
  }
  std::map<Value *, CurveState> rqCurve;
  // M36: intersect() with a table. The table's buffer is 31 buffer addresses (the table's [[buffer(n)]] bindings), padding
  // to 256 bytes, then one 64-bit id per entry: 0 empty, ~0 the opaque triangle function, else 1 + the function's position
  // among the pipeline's linked functions (!nvg.isect, written by air2nvvm_link). Entry = the instance's offset (Vulkan's
  // instance shader binding table record offset); geometry offsets are 0 (NVGMetal refuses others). An empty entry
  // accepts a triangle and ignores a box. Each candidate is a switch over the linked functions; the call is expanded
  // before main_4 is built, so that the functions are inlined and lowered like the rest of the kernel (the reference driver
  // does the same with its translator).
  void intersectTable(CallInst *ci, StringRef name, Value *q, const RqOpts &o, unsigned ift, Value *ct,
                      BasicBlock *head, BasicBlock *conf) {
    Type *i8 = B.getInt8Ty(), *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy(), *pt = B.getPtrTy(), *i16 = B.getInt16Ty();
    Function *F = head->getParent();
    Value *tbl = ci->getArgOperand(ift), *payload = ci->getArgOperand(ift + 1);
    const unsigned as = tbl->getType()->getPointerAddressSpace();
    Value *base = B.CreatePtrToInt(tbl, i64);
    auto load64 = [&](Value *addr) { return B.CreateAlignedLoad(i64, B.CreateIntToPtr(addr, PointerType::get(X.C, as)), Align(8)); };
    // the instance's offset (low 23 bits) plus its structure's geometry offsets (bit 23: one entry per geometry)
    Value *sbt = rqRead(q, "read_candidate_instance_contribution_to_hit_group_index", i32);
    Value *off = B.CreateZExt(B.CreateAdd(B.CreateAnd(sbt, B.getInt32(0x7fffff)),
                                          B.CreateMul(B.CreateLShr(sbt, 23), rqRead(q, "read_candidate_geometry_idx", i32))), i64);
    Value *id = load64(B.CreateAdd(base, B.CreateAdd(B.getInt64(256), B.CreateShl(off, 3))));
    Value *isTri = B.CreateICmpEQ(ct, B.getInt8(0));
    BasicBlock *tri = BasicBlock::Create(X.C, "ift.tri", F, conf), *box = BasicBlock::Create(X.C, "ift.box", F, conf);
    B.CreateCondBr(isTri, tri, box);
    NamedMDNode *nm = X.M.getNamedMetadata("nvg.isect");
    for (int isBox = 0; isBox < 2; ++isBox) {
      B.SetInsertPoint(isBox ? box : tri);
      SwitchInst *sw = B.CreateSwitch(id, head);
      if (!isBox) { sw->addCase(B.getInt64(0), conf); sw->addCase(B.getInt64(~0ull), conf); }
      for (unsigned k = 0; nm && k < nm->getNumOperands(); ++k) {
        MDNode *e = nm->getOperand(k);
        auto *vm = dyn_cast_or_null<ValueAsMetadata>(e->getOperand(0).get());
        auto *fn = vm ? dyn_cast<Function>(vm->getValue()->stripPointerCasts()) : nullptr;
        if (!fn || fn->isDeclaration()) fail("metadata", "a linked intersection function has no definition");
        if ((mdstr(e->getOperand(2)) == "air.bounding_box") != (isBox != 0)) continue;
        int64_t fid = mdint(e->getOperand(1));
        auto *outs = dyn_cast<MDNode>(e->getOperand(3)), *ins = dyn_cast<MDNode>(e->getOperand(4));
        if (!outs || !ins || ins->getNumOperands() != fn->arg_size()) fail("metadata", "intersection function " + fn->getName().str() + ": arguments not described");
        BasicBlock *cb = BasicBlock::Create(X.C, "ift." + fn->getName(), F, conf);
        sw->addCase(B.getInt64(fid), cb);
        B.SetInsertPoint(cb);
        auto rd = [&](const std::string &what, Type *t) { return rqRead(q, "read_" + what, t); };
        auto vec3 = [&](const std::string &what) {
          Value *v = UndefValue::get(FixedVectorType::get(f, 3));
          const char *c = "xyz";
          for (unsigned i = 0; i < 3; ++i) v = B.CreateInsertElement(v, rd(what + "_" + c[i], f), (uint64_t)i);
          return v;
        };
        std::vector<Value *> args;
        for (unsigned a = 0; a < fn->arg_size(); ++a) {
          auto *an = dyn_cast<MDNode>(ins->getOperand(a));
          if (!an || an->getNumOperands() < 2) fail("metadata", "intersection function argument without a role");
          std::string role = mdstr(an->getOperand(1));
          Type *ty = fn->getArg(a)->getType();
          Value *v = nullptr;
          if (role == "air.primitive_id") v = rd("candidate_primitive_idx", i32);
          else if (role == "air.geometry_id") v = rd("candidate_geometry_idx", i32);
          else if (role == "air.instance_id") v = rd("candidate_instance_idx", i32);
          else if (role == "air.user_instance_id") v = rd("candidate_instance_id", i32);
          else if (role == "air.min_distance") v = rd("ray_tmin", f);
          else if (role == "air.max_distance") v = rd("committed_ray_tmax", f);
          else if (role == "air.distance" && !isBox) v = rd("candidate_ray_tmax", f);
          else if (role == "air.front_facing" && !isBox) v = B.CreateXor(rd("candidate_triangle_face", B.getInt1Ty()), o.ccw);
          else if (role == "air.barycentric_coord" && !isBox) {
            v = UndefValue::get(FixedVectorType::get(f, 2));
            v = B.CreateInsertElement(v, rd("candidate_triangle_u", f), (uint64_t)0);
            v = B.CreateInsertElement(v, rd("candidate_triangle_v", f), (uint64_t)1);
          } else if (role == "air.origin") v = vec3("candidate_object_ray_origin");
          else if (role == "air.direction") v = vec3("candidate_object_ray_direction");
          else if (role == "air.world_space_origin") v = vec3("world_ray_origin");
          else if (role == "air.world_space_direction") v = vec3("world_ray_direction");
          else if (role == "air.payload") {
            if (isa<ConstantPointerNull>(payload)) fail("unsupported", "an intersection function takes a payload but intersect() passes none");
            v = B.CreatePointerBitCastOrAddrSpaceCast(payload, ty);
          } else if (role == "air.buffer") {
            int64_t loc = after(an, "air.location_index", -1);
            if (loc < 0 || loc >= 31 || !ty->isPointerTy()) fail("unsupported", "intersection function buffer argument without a buffer slot");
            v = B.CreateIntToPtr(load64(B.CreateAdd(base, B.getInt64(8 * loc))), ty);
          }
          if (!v || v->getType() != ty) fail("unsupported", "intersection function argument " + role + " is not lowered");
          args.push_back(v);
        }
        CallInst *dc = B.CreateCall(fn, args);
        // the function's {accept, distance}: located by the outputs' roles
        int accept = -1, dist = -1;
        for (unsigned r = 0; r < outs->getNumOperands(); ++r) {
          auto *on = dyn_cast<MDNode>(outs->getOperand(r));
          std::string role = on && on->getNumOperands() ? mdstr(on->getOperand(0)) : "";
          if (role == "air.accept_intersection") accept = (int)r;
          else if (role == "air.distance") dist = (int)r;
          else fail("unsupported", "intersection function result " + role + " is not lowered");
        }
        if (accept < 0 || (isBox && dist < 0)) fail("unsupported", "intersection function without an accept (and, for a box, a distance) result");
        const bool st = fn->getReturnType()->isStructTy();
        Value *ok = st ? B.CreateExtractValue(dc, (unsigned)accept) : (Value *)dc;
        ok = B.CreateTrunc(ok, B.getInt1Ty());
        if (!isBox) {
          B.CreateCondBr(ok, conf, head);
        } else {
          Value *t = B.CreateExtractValue(dc, (unsigned)dist);
          ok = B.CreateAnd(ok, B.CreateAnd(B.CreateFCmpOGE(t, rd("ray_tmin", f)), B.CreateFCmpOLE(t, rd("committed_ray_tmax", f))));
          BasicBlock *hit = BasicBlock::Create(X.C, "ift.box.commit", F, conf);
          B.CreateCondBr(ok, hit, head);
          B.SetInsertPoint(hit);
          B.CreateCall(X.decl("nv_rq_commit_procedural_primitive_hit", B.getVoidTy(), {pt, i16, f}), {q, B.getInt16(0), t});
          B.CreateBr(head);
        }
      }
    }
    B.SetInsertPoint(ci);
  }
  // air.intersect[.instancing][.triangle_data]: intersector<>::intersect(), a whole query in one call
  Value *intersect(CallInst *ci, StringRef name) {
    bool inst, tri, cd, ws;
    StringRef tags = name == "air.intersect" ? StringRef() : name.drop_front(strlen("air.intersect."));
    rqTags(tags, "intersect()", inst, tri, cd, &ws);
    unsigned argc = ci->arg_size(), want = inst ? 20 : 18;
    if (argc != want) fail("legalization", name.str() + " with " + std::to_string(argc) + " operands");
    unsigned ift = inst ? 6 : 5;
    Value *ta = ci->getArgOperand(ift)->stripPointerCasts();
    auto *tg = dyn_cast<CallInst>(ta);
    const bool table = !isa<ConstantPointerNull>(ta) && !(tg && tg->getCalledFunction() && tg->getCalledFunction()->getName() == "air.get_null_intersection_function_table");
    RqOpts o = rqOpts(ci, ift + 3, argc - 1, inst);
    Value *q = rqQuery();
    CurveState cs = {};
    if (cd) { cs = curveState(ci->getFunction()); curveReset(cs, ci->getArgOperand(4), o.flags); }
    rqTrace(q, ci, 0, inst, o.flags);
    Type *pt = B.getPtrTy(), *i16 = B.getInt16Ty();
    Value *z = B.getInt16(0), *two = B.getInt16(2);
    // the traversal loop: a triangle candidate (non-opaque, since opaque ones commit themselves) is a hit, as Metal
    // accepts triangles when no intersection function is given; a bounding box without a function is no hit
    BasicBlock *pre = B.GetInsertBlock();
    BasicBlock *after = pre->splitBasicBlock(ci->getIterator(), "rq.done");
    pre->getTerminator()->eraseFromParent();
    Function *F = pre->getParent();
    BasicBlock *head = BasicBlock::Create(X.C, "rq.head", F, after), *body = BasicBlock::Create(X.C, "rq.body", F, after),
               *conf = BasicBlock::Create(X.C, "rq.commit", F, after);
    B.SetInsertPoint(pre); B.CreateBr(head);
    B.SetInsertPoint(head);
    Value *more = B.CreateCall(X.decl("nv_rq_proceed", B.getInt1Ty(), {pt, i16, i16}), {q, z, two});
    B.CreateCondBr(more, body, after);
    B.SetInsertPoint(body);
    Value *ct = rqRead(q, "read_candidate_type", B.getInt8Ty());
    if (cd) {
      BasicBlock *other = BasicBlock::Create(X.C, "rq.other", F, conf), *cur = BasicBlock::Create(X.C, "rq.curve", F, conf);
      B.CreateCondBr(B.CreateICmpEQ(ct, B.getInt8(0)), other, cur);
      B.SetInsertPoint(cur);
      curveCandidate(q, cs, head, other);
      B.SetInsertPoint(other);
    }
    if (table) intersectTable(ci, name, q, o, ift, ct, head, conf);
    else B.CreateCondBr(B.CreateICmpEQ(ct, B.getInt8(0)), conf, head);
    B.SetInsertPoint(conf);
    B.CreateCall(X.decl("nv_rq_commit_nonopaque_triangle_hit", B.getVoidTy(), {pt, i16}), {q, z});
    B.CreateBr(head);
    B.SetInsertPoint(ci);
    Type *f = B.getFloatTy(), *i32 = B.getInt32Ty();
    auto rd = [&](const char *fn, Type *t) { return rqRead(q, std::string("read_committed_") + fn, t); };
    auto *rt = dyn_cast<StructType>(ci->getType());
    if (!rt) fail("legalization", "intersect() result is not a struct");
    std::vector<Value *> fld;
    fld.push_back(cd ? curveStatus(q, cs) : B.CreateZExt(rd("status", B.getInt8Ty()), i32));  // 0 none, 1 triangle, 2 box, 3 curve
    fld.push_back(rd("ray_tmax", f));
    fld.push_back(rd("primitive_idx", i32));
    fld.push_back(rd("geometry_idx", i32));
    fld.push_back(nullptr);  // primitive data pointer: no primitive data without extended limits
    if (inst) { fld.push_back(rd("instance_idx", i32)); fld.push_back(rd("instance_id", i32)); }
    if (tri) {
      Value *uv = UndefValue::get(FixedVectorType::get(f, 2));
      uv = B.CreateInsertElement(uv, rd("triangle_u", f), (uint64_t)0);
      uv = B.CreateInsertElement(uv, rd("triangle_v", f), (uint64_t)1);
      fld.push_back(uv);
      fld.push_back(B.CreateXor(rd("triangle_face", B.getInt1Ty()), o.ccw));
    }
    if (ws) {
      // world_space_data: world_to_object then object_to_world, four float3 columns each (field 12 is world_to_object
      // column 3 in rt_intersect.air); NVIDIA gives the 3x4 matrix by rows (<4 x float> row r = component r of every column)
      for (const char *m : {"world_to_object", "object_to_world"}) {
        Value *row[3];
        for (unsigned r = 0; r < 3; ++r)
          row[r] = B.CreateCall(X.decl(std::string("nv_rq_load_committed_") + m + "_row_" + std::to_string(r), FixedVectorType::get(f, 4),
                                       {B.getPtrTy(), B.getInt16Ty()}), {q, B.getInt16(0)});
        for (unsigned c = 0; c < 4; ++c) {
          Value *col = UndefValue::get(FixedVectorType::get(f, 3));
          for (unsigned r = 0; r < 3; ++r) col = B.CreateInsertElement(col, B.CreateExtractElement(row[r], (uint64_t)c), (uint64_t)r);
          fld.push_back(col);
        }
      }
    }
    if (cd) fld.push_back(B.CreateLoad(f, cs.u));
    if (rt->getNumElements() != fld.size()) fail("unsupported", name.str() + " result with " + std::to_string(rt->getNumElements()) + " fields (world_space_data is not lowered)");
    for (User *u : ci->users()) {
      auto *ev = dyn_cast<ExtractValueInst>(u);
      if (!ev) fail("unsupported", "intersect() result used other than field by field");
      if (ev->getIndices()[0] == 4) fail("unsupported", "intersect() primitive data (needs primitive data in the acceleration structure)");
    }
    Value *r = UndefValue::get(rt);
    for (unsigned k = 0; k < fld.size(); ++k) {
      Value *v = fld[k] ? fld[k] : Constant::getNullValue(rt->getElementType(k));
      if (v->getType() != rt->getElementType(k)) fail("legalization", name.str() + " result field " + std::to_string(k));
      r = B.CreateInsertValue(r, v, k);
    }
    return r;
  }
  // air.<op>_intersection_query[.instancing][.triangle_data]: intersection_query<>, one NVIDIA query per allocation
  Value *query(CallInst *ci, StringRef name, bool &erased) {
    size_t at = name.find("_intersection_query");
    StringRef op = name.slice(4, at), tags = name.drop_front(at + strlen("_intersection_query"));
    tags.consume_front(".");
    bool inst, tri, cd;
    rqTags(tags, "intersection_query", inst, tri, cd);
    Type *pt = B.getPtrTy(), *i16 = B.getInt16Ty(), *f = B.getFloatTy(), *i32 = B.getInt32Ty();
    Value *z = B.getInt16(0);
    if (op == "allocate") { Value *q = rqQuery(); rqCcw[q] = B.getFalse(); if (cd) rqCurve[q] = curveState(ci->getFunction()); return q; }
    Value *q = ci->getArgOperand(0);
    if (!rqCcw.count(q)) fail("unsupported", "intersection_query through a value that is not its allocation (phi/select/memory)");
    if (op == "deallocate") { erased = true; return nullptr; }
    if (op == "reset") {
      unsigned argc = ci->arg_size(), want = inst ? 18 : 16;
      if (argc != want) fail("legalization", name.str() + " with " + std::to_string(argc) + " operands");
      RqOpts o = rqOpts(ci, inst ? 7 : 6, argc - 1, inst);
      rqCcw[q] = o.ccw;
      if (cd) curveReset(rqCurve[q], ci->getArgOperand(5), o.flags);
      rqTrace(q, ci, 1, inst, o.flags);
      return nullptr;
    }
    if (cd && !rqCurve.count(q)) fail("unsupported", "curve intersection_query through a value that is not its allocation");
    if (op == "next" && cd) {   // curve candidates are consumed here
      BasicBlock *pre = ci->getParent();
      Function *F = pre->getParent();
      BasicBlock *done = pre->splitBasicBlock(ci->getIterator(), "rq.next.done");
      pre->getTerminator()->eraseFromParent();
      BasicBlock *head = BasicBlock::Create(X.C, "rq.next", F, done), *body = BasicBlock::Create(X.C, "rq.cand", F, done),
                 *cur = BasicBlock::Create(X.C, "rq.curve", F, done), *yes = BasicBlock::Create(X.C, "rq.yes", F, done);
      B.SetInsertPoint(pre); B.CreateBr(head);
      B.SetInsertPoint(head);
      B.CreateCondBr(B.CreateCall(X.decl("nv_rq_proceed", B.getInt1Ty(), {pt, i16, i16}), {q, z, B.getInt16(2)}), body, done);
      B.SetInsertPoint(body);
      B.CreateCondBr(B.CreateICmpEQ(rqRead(q, "read_candidate_type", B.getInt8Ty()), B.getInt8(0)), yes, cur);
      B.SetInsertPoint(cur);
      curveCandidate(q, rqCurve[q], head, yes);
      B.SetInsertPoint(yes); B.CreateBr(done);
      B.SetInsertPoint(&done->front());
      PHINode *p = B.CreatePHI(B.getInt1Ty(), 2);
      p->addIncoming(B.getTrue(), yes); p->addIncoming(B.getFalse(), head);
      B.SetInsertPoint(ci);
      return p;
    }
    if (op == "next") return B.CreateCall(X.decl("nv_rq_proceed", B.getInt1Ty(), {pt, i16, i16}), {q, z, B.getInt16(2)});
    if (op == "abort") { B.CreateCall(X.decl("nv_rq_abort", B.getVoidTy(), {pt, i16}), {q, z}); return nullptr; }
    if (op == "commit_triangle_intersection") {
      B.CreateCall(X.decl("nv_rq_commit_nonopaque_triangle_hit", B.getVoidTy(), {pt, i16}), {q, z}); return nullptr;
    }
    if (op == "commit_bounding_box_intersection") {
      B.CreateCall(X.decl("nv_rq_commit_procedural_primitive_hit", B.getVoidTy(), {pt, i16, f}), {q, z, ci->getArgOperand(1)});
      return nullptr;
    }
    // getters: committed values as intersect(); the candidate's type (NVIDIA: 0 triangle, else box)
    Value *r = nullptr;
    if (op == "get_candidate_intersection_type")
      r = B.CreateSelect(B.CreateICmpEQ(rqRead(q, "read_candidate_type", B.getInt8Ty()), B.getInt8(0)), B.getInt32(1), B.getInt32(2));
    else if (op == "get_committed_intersection_type")
      r = cd ? curveStatus(q, rqCurve[q]) : B.CreateZExt(rqRead(q, "read_committed_status", B.getInt8Ty()), i32);
    else if (op == "get_committed_curve_parameter" && cd) r = B.CreateLoad(f, rqCurve[q].u);
    else if (op == "get_committed_distance") r = rqRead(q, "read_committed_ray_tmax", f);
    else if (op == "get_committed_primitive_id") r = rqRead(q, "read_committed_primitive_idx", i32);
    else if (op == "get_committed_geometry_id") r = rqRead(q, "read_committed_geometry_idx", i32);
    else if (op == "get_committed_instance_id") r = rqRead(q, "read_committed_instance_idx", i32);
    else if (op == "get_committed_user_instance_id") r = rqRead(q, "read_committed_instance_id", i32);
    else if (op == "is_committed_triangle_front_facing") r = B.CreateXor(rqRead(q, "read_committed_triangle_face", B.getInt1Ty()), rqCcw[q]);
    else if (op == "get_committed_triangle_barycentric_coord") {
      Value *uv = UndefValue::get(FixedVectorType::get(f, 2));
      uv = B.CreateInsertElement(uv, rqRead(q, "read_committed_triangle_u", f), (uint64_t)0);
      r = B.CreateInsertElement(uv, rqRead(q, "read_committed_triangle_v", f), (uint64_t)1);
    } else fail("unsupported", "intersection_query " + op.str() + " (not measured)");
    if (r->getType() != ci->getType()) fail("legalization", "result type of " + name.str());
    return r;
  }

  Value *atomic(CallInst *ci, StringRef name) {
    // air.atomic.{global,local}.<op>[.s|.u|.f].<ty>(ptr, [args,] order, scope, volatile)
    SmallVector<StringRef, 6> p; name.split(p, '.');
    if (p.size() < 5 || ci->arg_size() < 3) fail("intrinsic", name);   // a refusal, never an out-of-range read
    StringRef op = p[3];
    bool sgn = p.size() > 5 && p[4] == "s";
    Value *ptr = ci->getArgOperand(0);
    // Metal's memory scope (second-to-last argument): device (2, what MetalTest's kernels use) is NVVM's "device"
    // (RED/ATOM .STRONG.GPU, as the driver's own lowering; checked with nvdisasm). Any other value keeps LLVM's
    // default system scope, which is stronger and still correct.
    SyncScope::ID ss = SyncScope::System;
    if (auto *sc = dyn_cast<ConstantInt>(ci->getArgOperand(ci->arg_size() - 2)); sc && sc->getZExtValue() == 2)
      ss = X.C.getOrInsertSyncScopeID("device");
    if (op == "load") {
      auto *li = B.CreateLoad(ci->getType(), ptr); li->setAtomic(AtomicOrdering::Monotonic, ss); li->setAlignment(Align(ci->getType()->getPrimitiveSizeInBits() / 8));
      return li;
    }
    if (op == "store") {
      Value *v = ci->getArgOperand(1);
      auto *si = B.CreateStore(v, ptr); si->setAtomic(AtomicOrdering::Monotonic, ss); si->setAlignment(Align(v->getType()->getPrimitiveSizeInBits() / 8));
      return nullptr;
    }
    if (op == "cmpxchg") {
      // (ptr, ptr expected, desired, success order, failure order, scope, volatile) -> i1, *expected updated
      Value *expP = ci->getArgOperand(1), *des = ci->getArgOperand(2);
      Value *exp = B.CreateLoad(des->getType(), expP);
      auto *cx = B.CreateAtomicCmpXchg(ptr, exp, des, MaybeAlign(), AtomicOrdering::Monotonic, AtomicOrdering::Monotonic, ss);
      cx->setWeak(name.contains(".weak"));
      B.CreateStore(B.CreateExtractValue(cx, 0), expP);
      // Metal 3.2's AIR returns the value it read (i32, as the reference driver lowers it); older AIR the success (i1)
      return ci->getType() == des->getType() ? B.CreateExtractValue(cx, 0) : B.CreateExtractValue(cx, 1);
    }
    bool fp = ci->getArgOperand(1)->getType()->isFloatingPointTy();
    AtomicRMWInst::BinOp bo;
    if (op == "add") bo = fp ? AtomicRMWInst::FAdd : AtomicRMWInst::Add;
    else if (op == "sub") bo = fp ? AtomicRMWInst::FSub : AtomicRMWInst::Sub;
    else if (op == "and") bo = AtomicRMWInst::And;
    else if (op == "or") bo = AtomicRMWInst::Or;
    else if (op == "xor") bo = AtomicRMWInst::Xor;
    else if (op == "xchg") bo = AtomicRMWInst::Xchg;
    else if (op == "min") bo = fp ? AtomicRMWInst::FMin : sgn ? AtomicRMWInst::Min : AtomicRMWInst::UMin;
    else if (op == "max") bo = fp ? AtomicRMWInst::FMax : sgn ? AtomicRMWInst::Max : AtomicRMWInst::UMax;
    else fail("intrinsic", name);
    Value *rmw = B.CreateAtomicRMW(bo, ptr, ci->getArgOperand(1), MaybeAlign(), AtomicOrdering::Monotonic, ss);
    // Metal 3.1's 64-bit atomic_max/min on ulong (air.atomic.global.max.u.i64) return nothing: a RED
    return ci->getType()->isVoidTy() ? nullptr : rmw;
  }

  Value *convert(CallInst *ci, StringRef name) {
    // air.convert.<to kind>.<to ty>.<from kind>.<from ty>, kinds f / s / u ; .sat. variants saturate
    SmallVector<StringRef, 8> p; name.split(p, '.');
    bool sat = p.size() > 2 && p[2] == "sat";
    unsigned k = sat ? 3 : 2;
    if (p.size() < k + 4) fail("intrinsic", name);
    StringRef to = p[k], from = p[k + 2];
    Value *v = ci->getArgOperand(0); Type *T = ci->getType();
    // bfloat (MSL 3.1): the conversions as bit operations, rounding to nearest even (MSL's rounding for bfloat), so
    // no step depends on how NVIDIA's compiler converts to bf16. A bfloat is a float's high 16 bits.
    auto withTy = [&](Type *et, Type *like) -> Type * {
      if (auto *vt = dyn_cast<FixedVectorType>(like)) return FixedVectorType::get(et, vt->getNumElements());
      return et;
    };
    if (v->getType()->getScalarType()->isBFloatTy()) {
      // bfloat -> float is exact; then the conversion from float
      Value *b = B.CreateZExt(B.CreateBitCast(v, withTy(B.getInt16Ty(), v->getType())), withTy(X.i32(), v->getType()));
      v = B.CreateBitCast(B.CreateShl(b, 16), withTy(X.f32(), v->getType()));
      if (T->getScalarType()->isFloatTy() && to == "f") return v;
      from = "f";
    }
    if (T->getScalarType()->isBFloatTy()) {
      Type *I16 = withTy(B.getInt16Ty(), T), *I32 = withTy(X.i32(), T), *I64 = withTy(B.getInt64Ty(), T);
      Value *bits;
      if (from == "f") {
        Value *f = v->getType()->getScalarType()->isFloatTy() ? v : B.CreateFPCast(v, withTy(X.f32(), T));
        Value *b = B.CreateBitCast(f, I32);
        Value *rn = B.CreateLShr(B.CreateAdd(B.CreateAdd(b, ConstantInt::get(I32, 0x7fff)), B.CreateAnd(B.CreateLShr(b, 16), ConstantInt::get(I32, 1))), 16);
        Value *qnan = B.CreateOr(B.CreateLShr(b, 16), ConstantInt::get(I32, 0x40));
        bits = B.CreateTrunc(B.CreateSelect(B.CreateFCmpUNO(f, f), qnan, rn), I16);
      } else {
        // an integer: its magnitude m with top bit n, 8 significant bits (the top one implicit) rounded to nearest even
        bool sg = from == "s";
        Value *x = sg ? B.CreateSExtOrTrunc(v, I64) : B.CreateZExtOrTrunc(v, I64);
        Value *neg = sg ? B.CreateICmpSLT(x, ConstantInt::get(I64, 0)) : (Value *)ConstantInt::getFalse(withTy(B.getInt1Ty(), T));
        Value *m = B.CreateSelect(neg, B.CreateNeg(x), x);
        Value *n = B.CreateSub(ConstantInt::get(I64, 63), B.CreateBinaryIntrinsic(Intrinsic::ctlz, m, B.getFalse()));
        Value *big = B.CreateICmpSGT(n, ConstantInt::get(I64, 7));
        Value *sh = B.CreateSelect(big, B.CreateSub(n, ConstantInt::get(I64, 7)), ConstantInt::get(I64, 0));
        Value *ls = B.CreateSelect(big, ConstantInt::get(I64, 0), B.CreateSub(ConstantInt::get(I64, 7), n));
        Value *mant = B.CreateShl(B.CreateLShr(m, sh), ls);
        Value *one = ConstantInt::get(I64, 1);
        Value *rem = B.CreateAnd(m, B.CreateSub(B.CreateShl(one, sh), one));
        Value *half = B.CreateLShr(B.CreateShl(one, sh), one);   // 0 when nothing is shifted out
        Value *up = B.CreateAnd(big, B.CreateOr(B.CreateICmpUGT(rem, half),
                                                B.CreateAnd(B.CreateICmpEQ(rem, half), B.CreateICmpNE(B.CreateAnd(mant, one), ConstantInt::get(I64, 0)))));
        Value *r = B.CreateAdd(B.CreateAdd(B.CreateShl(B.CreateAdd(n, ConstantInt::get(I64, 127)), 7), B.CreateSub(mant, ConstantInt::get(I64, 128))),
                               B.CreateZExt(up, I64));
        r = B.CreateSelect(B.CreateICmpEQ(m, ConstantInt::get(I64, 0)), ConstantInt::get(I64, 0), r);
        r = B.CreateOr(r, B.CreateSelect(neg, ConstantInt::get(I64, 0x8000), ConstantInt::get(I64, 0)));
        bits = B.CreateTrunc(r, I16);
      }
      return B.CreateBitCast(bits, T);
    }
    if (to == "f" && from == "f") return T->getScalarSizeInBits() > v->getType()->getScalarSizeInBits() ? B.CreateFPExt(v, T) : B.CreateFPTrunc(v, T);
    if (to == "f") return from == "s" ? B.CreateSIToFP(v, T) : B.CreateUIToFP(v, T);
    // to bool: Metal follows C++, bool(x) is x != 0 (NaN is true), never the low bit; and NVIDIA's NVVM has no
    // llvm.fptoui.sat.i1 (its compiler aborts on one: CoreImage solverConstraints, 2026-12-04)
    if (T->getScalarSizeInBits() == 1)
      return from == "f" ? B.CreateFCmpUNE(v, Constant::getNullValue(v->getType())) : B.CreateICmpNE(v, Constant::getNullValue(v->getType()));
    if (from == "f") {
      if (X.stage != "vertex" && !X.rog) return B.CreateIntrinsic(to == "s" ? Intrinsic::fptosi_sat : Intrinsic::fptoui_sat, {T, v->getType()}, {v});
      // (also a fragment with raster order groups: with begin/end.psi the compiler gives no NVuc for llvm.fptoui.sat either,
      // a_rog 15-dic) vertex shaders: NVIDIA's compiler returns success without an NVuc for llvm.fpto[su]i.sat (any width: QuartzCore's
      // path_stroke_curve_vert, reduced to its one llvm.fptoui.sat.i16.f32; the same with i8, i16 and i32, unsigned or
      // signed), as for llvm.sin/cos there. The same saturation, spelled out: NaN gives 0, below the range its minimum,
      // at or above 2^N (2^(N-1) signed) its maximum; half is widened to float first so the bounds stay exact.
      bool sg = to == "s";
      unsigned n = T->getScalarSizeInBits();
      if (v->getType()->getScalarType()->isHalfTy()) {
        Type *ft = B.getFloatTy();
        if (auto *vt = dyn_cast<VectorType>(v->getType())) ft = VectorType::get(ft, vt->getElementCount());
        v = B.CreateFPExt(v, ft);
      }
      Type *F = v->getType();
      Constant *lo = ConstantFP::get(F, sg ? -std::ldexp(1.0, (int)n - 1) : 0.0), *hi = ConstantFP::get(F, std::ldexp(1.0, sg ? (int)n - 1 : (int)n));
      Value *c = B.CreateBinaryIntrinsic(Intrinsic::maxnum, v, lo);   // NaN -> lo
      Value *r = sg ? B.CreateFPToSI(B.CreateSelect(B.CreateFCmpOGE(c, hi), lo, c), T) : B.CreateFPToUI(B.CreateSelect(B.CreateFCmpOGE(c, hi), lo, c), T);
      r = B.CreateSelect(B.CreateFCmpOGE(v, hi), ConstantInt::get(T, sg ? APInt::getSignedMaxValue(n) : APInt::getMaxValue(n)), r);
      if (sg) r = B.CreateSelect(B.CreateFCmpUNO(v, v), Constant::getNullValue(T), r);
      return r;
    }
    if (sat) {
      unsigned tb = T->getScalarSizeInBits(), fb = v->getType()->getScalarSizeInBits();
      bool ss = from == "s", ts = to == "s";
      Value *x = v;
      if (fb > tb || (ss != ts)) {
        // clamp in the wider of the two, then truncate
        APInt lo = ts ? APInt::getSignedMinValue(tb) : APInt::getMinValue(tb), hi = ts ? APInt::getSignedMaxValue(tb) : APInt::getMaxValue(tb);
        unsigned wb = std::max(tb, fb) + 1;
        Type *W = T->isVectorTy() ? (Type *)VectorType::get(IntegerType::get(X.C, wb), cast<VectorType>(T)) : IntegerType::get(X.C, wb);
        x = ss ? B.CreateSExt(v, W) : B.CreateZExt(v, W);
        Constant *L = ConstantInt::get(W, ts ? lo.sext(wb) : lo.zext(wb)), *H = ConstantInt::get(W, ts ? hi.sext(wb) : hi.zext(wb));
        x = B.CreateBinaryIntrinsic(Intrinsic::smax, x, L); x = B.CreateBinaryIntrinsic(Intrinsic::smin, x, H);
        return B.CreateTrunc(x, T);
      }
      return from == "s" ? B.CreateSExtOrTrunc(v, T) : B.CreateZExtOrTrunc(v, T);
    }
    return from == "s" ? B.CreateSExtOrTrunc(v, T) : B.CreateZExtOrTrunc(v, T);
  }

  Value *math(CallInst *ci, StringRef base, bool fast) {
    auto a = [&](unsigned i) { return ci->getArgOperand(i); };
    Type *t = ci->getType();
    auto un = [&](Intrinsic::ID id) { return B.CreateUnaryIntrinsic(id, a(0)); };
    auto bin = [&](Intrinsic::ID id) { return B.CreateBinaryIntrinsic(id, a(0), a(1)); };
    auto map1 = [&](std::function<Value *(Value *)> f) { return mapScalar(B, a(0), f); };
    if (X.metalMath) {
      // precise: the library for everything NVIDIA lowers to bare MUFU approximations or our formulas do not bound
      // (table 8.1); half has no fast table (8.3), so it always takes the precise path. Fast float keeps the MUFU
      // lowering where it meets table 8.2 (measured by the ULP probe) and takes the library where it does not.
      bool half = t->getScalarType()->isHalfTy();
      static const std::set<std::string> precise1 = {"sqrt", "sin", "cos", "tan", "exp", "exp2", "exp10", "log", "log2", "log10",
                                                     "atan", "asin", "acos", "sinh", "cosh", "tanh",
                                                     "sinpi", "cospi", "tanpi", "asinh", "acosh", "atanh"};
      // 382-573 ulp formulas vs 5 ulp; the pi-scaled trigonometry and the inverse hyperbolics have no MUFU lowering
      // that meets even table 8.2, so their fast forms take the precise library too (shader precision always)
      static const std::set<std::string> fastLib = {"asin", "acos", "atan", "atan2", "sinpi", "cospi", "tanpi", "asinh", "acosh", "atanh"};
      // fmod (0 ulp): frem becomes |x| - floor(|x| * MUFU.RCP(|y|)) * |y| in NVIDIA's lowering; the library divides exactly
      std::string b = base.str();
      bool lib = (!fast || half || fastLib.count(b)) && !X.mathKeep.count(b);
      if (b == "pow" && !X.mathKeep.count(b)) { if (Value *r = powConstInt(B, a(0), a(1))) return r; }
      if (fast && !half && b == "log2" && !X.mathKeep.count(b)) { if (Value *r = mmCall(X, B, "log2_f", {a(0)})) return r; }  // MUFU.LG2: 2.2 ulp just outside [0.5, 2] (u1)
      if (b == "rsqrt" && !X.mathKeep.count(b)) { if (Value *r = mmCall(X, B, half ? "rsqrt_h" : fast ? "rsqrt_f" : "rsqrt_p", {a(0)})) return r; }
      else if (lib && precise1.count(b)) { if (Value *r = mmCall(X, B, b + "_p", {a(0)})) return r; }
      else if (lib && (b == "pow" || b == "powr" || b == "atan2" || b == "fmod")) { if (Value *r = mmCall(X, B, b + "_p", {a(0), a(1)})) return r; }
      else if (half && (b == "fma" || b == "mad")) { if (Value *r = mmCall(X, B, "fma_h", {a(0), a(1), a(2)})) return r; }
    }
    if (base == "sqrt") return un(Intrinsic::sqrt);
    if (base == "rsqrt") return B.CreateFDiv(ConstantFP::get(t, 1.0), un(Intrinsic::sqrt));
    if (base == "fabs") return un(Intrinsic::fabs);
    if (base == "floor") return un(Intrinsic::floor);
    if (base == "ceil") return un(Intrinsic::ceil);
    if (base == "trunc") return un(Intrinsic::trunc);
    if (base == "rint") return un(Intrinsic::rint);
    if (base == "round") return un(Intrinsic::round);
    // vertex shaders: NVIDIA's compiler returns success without an NVuc for llvm.sin/llvm.cos there (MetalTest's
    // geometry, reduced to one llvm.cos); in compute and fragment code it lowers them to MUFU.SIN/MUFU.COS, which is
    // what llvm.nvvm.{sin,cos}.approx.f32 give, and the driver's own vertex bitcode uses those.
    auto trig = [&](Intrinsic::ID id, const char *nv) -> Value * {
      if (X.stage != "vertex") return un(id);
      return map1([&](Value *s) -> Value * {
        Type *st = s->getType();
        Value *f = st->isFloatTy() ? s : B.CreateFPExt(s, B.getFloatTy());
        Value *r = B.CreateCall(X.decl(nv, B.getFloatTy(), {B.getFloatTy()}, true), {f});
        return st->isFloatTy() ? r : B.CreateFPTrunc(r, st);
      });
    };
    if (base == "sin") return trig(Intrinsic::sin, "llvm.nvvm.sin.approx.f32");
    if (base == "cos") return trig(Intrinsic::cos, "llvm.nvvm.cos.approx.f32");
    if (base == "tan") return B.CreateFDiv(trig(Intrinsic::sin, "llvm.nvvm.sin.approx.f32"), trig(Intrinsic::cos, "llvm.nvvm.cos.approx.f32"));
    // sincos(x, thread T &c) (air.sincos / air.fast_sincos, CoreImage's ci_stdlib): returns sin(x) and stores cos(x)
    // through the pointer. Precise (and half) take the library's one-reduction __mm_sincos_p per element; fast float
    // keeps what fast sin and cos get (table 8.2)
    if (base == "sincos") {
      Type *st = t->getScalarType();
      Value *sv, *cv;
      if (X.metalMath && (!fast || st->isHalfTy()) && (st->isFloatTy() || st->isHalfTy()) && !X.mathKeep.count("sin") && !X.mathKeep.count("cos")) {
        auto *vt = dyn_cast<FixedVectorType>(t);
        unsigned k = vt ? vt->getNumElements() : 1;
        auto *v2 = FixedVectorType::get(B.getFloatTy(), 2);
        FunctionCallee f = X.decl("__mm_sincos_p", v2, {B.getFloatTy()}, true);
        sv = vt ? (Value *)UndefValue::get(t) : nullptr; cv = sv;
        for (unsigned i = 0; i < k; ++i) {
          Value *e = vt ? B.CreateExtractElement(a(0), i) : a(0);
          if (st->isHalfTy()) e = B.CreateFPExt(e, B.getFloatTy());
          Value *both = B.CreateCall(f, {e});
          Value *si = B.CreateExtractElement(both, uint64_t(0)), *co = B.CreateExtractElement(both, 1);
          if (st->isHalfTy()) { si = B.CreateFPTrunc(si, st); co = B.CreateFPTrunc(co, st); }
          sv = vt ? B.CreateInsertElement(sv, si, i) : si; cv = vt ? B.CreateInsertElement(cv, co, i) : co;
        }
      } else {
        sv = trig(Intrinsic::sin, "llvm.nvvm.sin.approx.f32"); cv = trig(Intrinsic::cos, "llvm.nvvm.cos.approx.f32");
      }
      B.CreateStore(cv, a(1));
      return sv;
    }
    // half log2: NVIDIA's 620.70.06 compiler traps (SIGILL in _nv002nvvm) on llvm.log2.f16 in a fragment shader
    // (QuartzCore's variable_blur_frag_lph and glass_background*_lph; the same NVVM with llvm.log2.f32 between an
    // fpext and an fptrunc compiles). Its own GLSL lowering of a float16_t log2 is llvm.nvvm.lg2.approx.f16; the float
    // log2 rounded to half is at least as accurate as Metal's half log2, so that is what half gets.
    // vertex shaders: as with sin/cos above, NVIDIA's compiler returns success without an NVuc for llvm.exp2 there
    // (Angry Birds' Unity vertex shader with spherical-harmonics gamma, pow(x, 1/2.4) = exp2(log2(x) / 2.4), K1 14-dic:
    // every pipeline with it "nvg_s3_compile 4"); its own vertex lowering is MUFU.EX2 / MUFU.LG2, which
    // llvm.nvvm.{ex2,lg2}.approx.f32 give, per lane
    auto mufu = [&](Value *x, const char *nv) -> Value * {
      return mapScalar(B, x, [&](Value *s) -> Value * {
        Type *st = s->getType();
        Value *f = st->isFloatTy() ? s : B.CreateFPExt(s, B.getFloatTy());
        Value *r = B.CreateCall(X.decl(nv, B.getFloatTy(), {B.getFloatTy()}, true), {f});
        return st->isFloatTy() ? r : B.CreateFPTrunc(r, st);
      });
    };
    // compute too: 620.85.02 gives no NVuc for a kernel with llvm.exp2 inside a subgroup reduction (PolyStrata's
    // flash-attention MMA, reduced in the cloud); MUFU.EX2 is what it lowers to where it does compile
    auto ex2 = [&](Value *x) -> Value * {
      return X.stage != "fragment" ? mufu(x, "llvm.nvvm.ex2.approx.f32") : B.CreateUnaryIntrinsic(Intrinsic::exp2, x);
    };
    auto lg2 = [&](Value *x) -> Value * {
      Type *xt = x->getType();
      if (X.stage == "vertex") return mufu(x, "llvm.nvvm.lg2.approx.f32");
      if (!xt->getScalarType()->isHalfTy()) return B.CreateUnaryIntrinsic(Intrinsic::log2, x);
      Type *ft = xt->isVectorTy() ? (Type *)VectorType::get(B.getFloatTy(), cast<VectorType>(xt)->getElementCount()) : B.getFloatTy();
      return B.CreateFPTrunc(B.CreateUnaryIntrinsic(Intrinsic::log2, B.CreateFPExt(x, ft)), xt);
    };
    if (base == "exp2") return ex2(a(0));
    if (base == "log2") return lg2(a(0));
    if (base == "exp") return ex2(B.CreateFMul(a(0), ConstantFP::get(t, M_LOG2E)));
    if (base == "exp10") return ex2(B.CreateFMul(a(0), ConstantFP::get(t, M_LN10 / M_LN2)));
    if (base == "log") return B.CreateFMul(lg2(a(0)), ConstantFP::get(t, M_LN2));
    if (base == "log10") return B.CreateFMul(lg2(a(0)), ConstantFP::get(t, M_LN2 / M_LN10));
    if (base == "pow" || base == "powr") return ex2(B.CreateFMul(a(1), lg2(a(0))));
    if (base == "fmin") return bin(Intrinsic::minnum);
    if (base == "fmax") return bin(Intrinsic::maxnum);
    if (base == "fmin3") return B.CreateBinaryIntrinsic(Intrinsic::minnum, bin(Intrinsic::minnum), a(2));
    if (base == "fmax3") return B.CreateBinaryIntrinsic(Intrinsic::maxnum, bin(Intrinsic::maxnum), a(2));
    if (base == "fma" || base == "mad") return B.CreateIntrinsic(Intrinsic::fma, {t}, {a(0), a(1), a(2)});
    if (base == "copysign") return bin(Intrinsic::copysign);
    if (base == "fmod") return B.CreateFRem(a(0), a(1));
    if (base == "saturate") return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, a(0), ConstantFP::get(t, 0.0)), ConstantFP::get(t, 1.0));
    if (base == "fract") return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateFSub(a(0), un(Intrinsic::floor)), ConstantFP::get(t, t->getScalarType()->isHalfTy() ? 0x1.ffcp-1 : 0x1.fffffep-1));  // largest value below 1
    if (base == "clamp" && t->getScalarType()->isFloatingPointTy())
      return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, a(0), a(1)), a(2));
    if (base == "mix") return B.CreateIntrinsic(Intrinsic::fma, {t}, {B.CreateFSub(a(1), a(0)), a(2), a(0)});
    if (base == "step") return B.CreateSelect(B.CreateFCmpOLT(a(1), a(0)), ConstantFP::get(t, 0.0), ConstantFP::get(t, 1.0));
    if (base == "smoothstep") {
      Value *x = B.CreateFDiv(B.CreateFSub(a(2), a(0)), B.CreateFSub(a(1), a(0)));
      x = B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, x, ConstantFP::get(t, 0.0)), ConstantFP::get(t, 1.0));
      return B.CreateFMul(B.CreateFMul(x, x), B.CreateFSub(ConstantFP::get(t, 3.0), B.CreateFMul(x, ConstantFP::get(t, 2.0))));
    }
    if (base == "sign") {
      Value *s = B.CreateBinaryIntrinsic(Intrinsic::copysign, ConstantFP::get(t, 1.0), a(0));
      return B.CreateSelect(B.CreateFCmpOEQ(a(0), ConstantFP::get(t, 0.0)), ConstantFP::get(t, 0.0), s);
    }
    // --math approx (and double): sinpi/cospi/tanpi of the product with pi, the inverse hyperbolics as their logarithms
    // (Metal's table 8.2 formulas); the default goes through metal_math above
    if (base == "sinpi" || base == "cospi" || base == "tanpi") {
      Value *px = B.CreateFMul(a(0), ConstantFP::get(t, M_PI));
      auto sc = [&](bool sn) -> Value * {   // vertex shaders: MUFU.SIN/COS, as trig() above
        if (X.stage == "vertex") return mufu(px, sn ? "llvm.nvvm.sin.approx.f32" : "llvm.nvvm.cos.approx.f32");
        return B.CreateUnaryIntrinsic(sn ? Intrinsic::sin : Intrinsic::cos, px);
      };
      if (base == "sinpi") return sc(true);
      if (base == "cospi") return sc(false);
      return B.CreateFDiv(sc(true), sc(false));
    }
    if (base == "asinh" || base == "acosh") {   // log(x + sqrt(x*x +- 1))
      Value *q = B.CreateFAdd(B.CreateFMul(a(0), a(0)), ConstantFP::get(t, base == "asinh" ? 1.0 : -1.0));
      return B.CreateFMul(lg2(B.CreateFAdd(a(0), B.CreateUnaryIntrinsic(Intrinsic::sqrt, q))), ConstantFP::get(t, M_LN2));
    }
    if (base == "atanh")   // 0.5 * log((1 + x) / (1 - x))
      return B.CreateFMul(lg2(B.CreateFDiv(B.CreateFAdd(ConstantFP::get(t, 1.0), a(0)), B.CreateFSub(ConstantFP::get(t, 1.0), a(0)))), ConstantFP::get(t, 0.5 * M_LN2));
    if (base == "atan") return map1([&](Value *x) { return atanS(B, x); });
    if (base == "atan2") return mapScalar2(B, a(0), a(1), [&](Value *y, Value *x) { return atan2S(B, y, x); });
    if (base == "asin") return map1([&](Value *x) { return asinS(B, x); });
    if (base == "acos") return map1([&](Value *x) { return acosS(B, x); });
    if (base == "sinh" || base == "cosh" || base == "tanh") {
      Value *e = ex2(B.CreateFMul(a(0), ConstantFP::get(t, M_LOG2E))), *ie = B.CreateFDiv(ConstantFP::get(t, 1.0), e);
      if (base == "sinh") return B.CreateFMul(B.CreateFSub(e, ie), ConstantFP::get(t, 0.5));
      if (base == "cosh") return B.CreateFMul(B.CreateFAdd(e, ie), ConstantFP::get(t, 0.5));
      // tanh = 1 - 2 / (e^2x + 1), clamped so large |x| stays finite
      Value *x = B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, a(0), ConstantFP::get(t, -15.0)), ConstantFP::get(t, 15.0));
      Value *e2 = ex2(B.CreateFMul(x, ConstantFP::get(t, 2.0 * M_LOG2E)));
      return B.CreateFSub(ConstantFP::get(t, 1.0), B.CreateFDiv(ConstantFP::get(t, 2.0), B.CreateFAdd(e2, ConstantFP::get(t, 1.0))));
    }
    if (base == "dot") {
      Value *m = B.CreateFMul(a(0), a(1));
      unsigned k = cast<FixedVectorType>(a(0)->getType())->getNumElements();
      Value *r = B.CreateExtractElement(m, uint64_t(0));
      for (unsigned i = 1; i < k; ++i) r = B.CreateFAdd(r, B.CreateExtractElement(m, i));
      return r;
    }
    // distance(a, b) is length(a - b), the same lowering (MSL 6.9); a scalar's is |a - b|
    if (base == "length" || base == "distance") {
      Value *v = base == "distance" ? B.CreateFSub(a(0), a(1)) : a(0);
      if (!v->getType()->isVectorTy()) return B.CreateUnaryIntrinsic(Intrinsic::fabs, v);
      Value *m = B.CreateFMul(v, v); unsigned k = cast<FixedVectorType>(v->getType())->getNumElements();
      Value *r = B.CreateExtractElement(m, uint64_t(0));
      for (unsigned i = 1; i < k; ++i) r = B.CreateFAdd(r, B.CreateExtractElement(m, i));
      return B.CreateUnaryIntrinsic(Intrinsic::sqrt, r);
    }
    if (base == "normalize") {
      Value *m = B.CreateFMul(a(0), a(0)); unsigned k = cast<FixedVectorType>(a(0)->getType())->getNumElements();
      Value *r = B.CreateExtractElement(m, uint64_t(0));
      for (unsigned i = 1; i < k; ++i) r = B.CreateFAdd(r, B.CreateExtractElement(m, i));
      Value *inv = B.CreateFDiv(ConstantFP::get(r->getType(), 1.0), B.CreateUnaryIntrinsic(Intrinsic::sqrt, r));
      return B.CreateFMul(a(0), B.CreateVectorSplat(k, inv));
    }
    if (base == "cross") {
      auto e = [&](Value *v, unsigned i) { return B.CreateExtractElement(v, i); };
      Value *r = UndefValue::get(t);
      for (unsigned i = 0; i < 3; ++i) {
        unsigned j = (i + 1) % 3, k = (i + 2) % 3;
        r = B.CreateInsertElement(r, B.CreateFSub(B.CreateFMul(e(a(0), j), e(a(1), k)), B.CreateFMul(e(a(0), k), e(a(1), j))), i);
      }
      return r;
    }
    if (base == "fmedian3") {  // max(min(a, b), min(max(a, b), c))
      Value *lo = bin(Intrinsic::minnum), *hi = bin(Intrinsic::maxnum);
      return B.CreateBinaryIntrinsic(Intrinsic::maxnum, lo, B.CreateBinaryIntrinsic(Intrinsic::minnum, hi, a(2)));
    }
    if (base == "ldexp" && t->getScalarType()->isFloatTy()) {
      // x * 2^e as two exact power-of-two multiplies, e clamped to [-252, 254] so each half is a normal exponent
      Type *it = t->isVectorTy() ? (Type *)VectorType::get(X.i32(), cast<VectorType>(t)) : X.i32();
      Value *e = a(1);
      if (e->getType() != it) e = B.CreateVectorSplat(cast<FixedVectorType>(t)->getNumElements(), e);
      e = B.CreateBinaryIntrinsic(Intrinsic::smin, B.CreateBinaryIntrinsic(Intrinsic::smax, e, ConstantInt::get(it, -252)), ConstantInt::get(it, 254));
      Value *h = B.CreateAShr(e, ConstantInt::get(it, 1)), *k = B.CreateSub(e, h);
      auto p2 = [&](Value *n) { return B.CreateBitCast(B.CreateShl(B.CreateAdd(n, ConstantInt::get(it, 127)), ConstantInt::get(it, 23)), t); };
      return B.CreateFMul(B.CreateFMul(a(0), p2(h)), p2(k));
    }
    if (base == "isnan") return B.CreateFCmpUNO(a(0), a(0));
    if (base == "isinf") return B.CreateFCmpOEQ(un(Intrinsic::fabs), ConstantFP::getInfinity(a(0)->getType()));
    if (base == "isfinite") return B.CreateFCmpOLT(un(Intrinsic::fabs), ConstantFP::getInfinity(a(0)->getType()));
    if (base == "signbit") return B.CreateICmpSLT(B.CreateBitCast(a(0), IntegerType::get(X.C, a(0)->getType()->getScalarSizeInBits())), B.getIntN(a(0)->getType()->getScalarSizeInBits(), 0));
    (void)fast;
    return nullptr;
  }

  Value *integer(CallInst *ci, StringRef base, bool sgn) {
    auto a = [&](unsigned i) { return ci->getArgOperand(i); };
    Type *t = ci->getType();
    if (base == "abs") return B.CreateBinaryIntrinsic(Intrinsic::abs, a(0), B.getFalse());
    if (base == "min") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::smin : Intrinsic::umin, a(0), a(1));
    if (base == "max") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::smax : Intrinsic::umax, a(0), a(1));
    if (base == "clamp") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::smin : Intrinsic::umin,
                                                       B.CreateBinaryIntrinsic(sgn ? Intrinsic::smax : Intrinsic::umax, a(0), a(1)), a(2));
    if (base == "clz") return B.CreateBinaryIntrinsic(Intrinsic::ctlz, a(0), B.getFalse());
    if (base == "ctz") return B.CreateBinaryIntrinsic(Intrinsic::cttz, a(0), B.getFalse());
    if (base == "popcount") return B.CreateUnaryIntrinsic(Intrinsic::ctpop, a(0));
    if (base == "reverse_bits") return B.CreateUnaryIntrinsic(Intrinsic::bitreverse, a(0));
    if (base == "rotate") return B.CreateIntrinsic(Intrinsic::fshl, {t}, {a(0), a(0), a(1)});
    if (base == "add_sat") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::sadd_sat : Intrinsic::uadd_sat, a(0), a(1));
    if (base == "sub_sat") return B.CreateBinaryIntrinsic(sgn ? Intrinsic::ssub_sat : Intrinsic::usub_sat, a(0), a(1));
    // max3 / min3 / median3 of integers, and mad_hi = mul_hi(a, b) + c (MSL 6.4: the high half of a*b, plus c, wrapping)
    if (base == "max3" || base == "min3" || base == "median3") {
      Intrinsic::ID mn = sgn ? Intrinsic::smin : Intrinsic::umin, mx = sgn ? Intrinsic::smax : Intrinsic::umax;
      if (base == "max3") return B.CreateBinaryIntrinsic(mx, B.CreateBinaryIntrinsic(mx, a(0), a(1)), a(2));
      if (base == "min3") return B.CreateBinaryIntrinsic(mn, B.CreateBinaryIntrinsic(mn, a(0), a(1)), a(2));
      Value *lo = B.CreateBinaryIntrinsic(mn, a(0), a(1)), *hi = B.CreateBinaryIntrinsic(mx, a(0), a(1));
      return B.CreateBinaryIntrinsic(mx, lo, B.CreateBinaryIntrinsic(mn, hi, a(2)));
    }
    if (base == "mul_hi" || base == "mad_hi") {
      unsigned bits = t->getScalarSizeInBits();
      Type *W = t->isVectorTy() ? (Type *)VectorType::get(IntegerType::get(X.C, 2 * bits), cast<VectorType>(t)) : IntegerType::get(X.C, 2 * bits);
      Value *x = sgn ? B.CreateSExt(a(0), W) : B.CreateZExt(a(0), W), *y = sgn ? B.CreateSExt(a(1), W) : B.CreateZExt(a(1), W);
      Value *hi = B.CreateTrunc(B.CreateLShr(B.CreateMul(x, y), bits), t);
      return base == "mad_hi" ? B.CreateAdd(hi, a(2)) : hi;
    }
    if (base == "mad_sat") {
      // a * b + c clamped to the type, in twice the width (a legal integer type: NVIDIA's compiler stops on i66).
      // Signed: the product and the sum fit; unsigned: the product fits, the sum saturates.
      unsigned bits = t->getScalarSizeInBits(), wb = 2 * bits;
      Type *W = t->isVectorTy() ? (Type *)VectorType::get(IntegerType::get(X.C, wb), cast<VectorType>(t)) : IntegerType::get(X.C, wb);
      auto w = [&](unsigned i) { return sgn ? B.CreateSExt(a(i), W) : B.CreateZExt(a(i), W); };
      Value *p = B.CreateMul(w(0), w(1)), *r;
      if (sgn) {
        r = B.CreateAdd(p, w(2));
        r = B.CreateBinaryIntrinsic(Intrinsic::smax, r, ConstantInt::get(W, APInt::getSignedMinValue(bits).sext(wb)));
        r = B.CreateBinaryIntrinsic(Intrinsic::smin, r, ConstantInt::get(W, APInt::getSignedMaxValue(bits).sext(wb)));
      } else {
        r = B.CreateBinaryIntrinsic(Intrinsic::uadd_sat, p, w(2));
        r = B.CreateBinaryIntrinsic(Intrinsic::umin, r, ConstantInt::get(W, APInt::getMaxValue(bits).zext(wb)));
      }
      return B.CreateTrunc(r, t);
    }
    if (base == "mad24" || base == "mul24") {  // the low 24 bits of each factor, sign- or zero-extended
      Value *k8 = ConstantInt::get(t, 8), *m24 = ConstantInt::get(t, 0xffffff);
      auto n = [&](Value *v) { return sgn ? B.CreateAShr(B.CreateShl(v, k8), k8) : B.CreateAnd(v, m24); };
      Value *r = B.CreateMul(n(a(0)), n(a(1)));
      return base == "mad24" ? B.CreateAdd(r, a(2)) : r;
    }
    if (base == "abs_diff") {
      Value *gt = sgn ? B.CreateICmpSGT(a(0), a(1)) : B.CreateICmpUGT(a(0), a(1));
      return B.CreateSelect(gt, B.CreateSub(a(0), a(1)), B.CreateSub(a(1), a(0)));
    }
    if (base == "hadd" || base == "rhadd") {  // (x + y [+ 1]) >> 1 without overflow
      Value *r = B.CreateAdd(sgn ? B.CreateAShr(a(0), 1) : B.CreateLShr(a(0), 1), sgn ? B.CreateAShr(a(1), 1) : B.CreateLShr(a(1), 1));
      Value *lsb = base == "hadd" ? B.CreateAnd(B.CreateAnd(a(0), a(1)), ConstantInt::get(t, 1)) : B.CreateAnd(B.CreateOr(a(0), a(1)), ConstantInt::get(t, 1));
      return B.CreateAdd(r, lsb);
    }
    if (base == "extract_bits") {  // (x, offset, bits)
      unsigned bits = t->getScalarSizeInBits();
      Value *off = B.CreateZExtOrTrunc(a(1), t), *n = B.CreateZExtOrTrunc(a(2), t);
      Value *sh = B.CreateShl(a(0), B.CreateSub(ConstantInt::get(t, bits), B.CreateAdd(off, n)));
      Value *r = sgn ? B.CreateAShr(sh, B.CreateSub(ConstantInt::get(t, bits), n)) : B.CreateLShr(sh, B.CreateSub(ConstantInt::get(t, bits), n));
      return B.CreateSelect(B.CreateICmpEQ(n, ConstantInt::get(t, 0)), ConstantInt::get(t, 0), r);
    }
    if (base == "insert_bits") {  // (base, insert, offset, bits)
      Value *off = B.CreateZExtOrTrunc(a(2), t), *n = B.CreateZExtOrTrunc(a(3), t);
      unsigned bits = t->getScalarSizeInBits();
      Value *ones = B.CreateSelect(B.CreateICmpUGE(n, ConstantInt::get(t, bits)), Constant::getAllOnesValue(t),
                                   B.CreateSub(B.CreateShl(ConstantInt::get(t, 1), n), ConstantInt::get(t, 1)));
      Value *mask = B.CreateShl(ones, off);
      return B.CreateOr(B.CreateAnd(a(0), B.CreateNot(mask)), B.CreateAnd(B.CreateShl(a(1), off), mask));
    }
    return nullptr;
  }

  // air.pack.* / air.unpack.*: unorm/snorm 4x8 and 2x16 (x in the low bits, round to nearest even), half2x16, rgb565
  // (x in bits 0..4, y 5..10, z 11..15)

  // M12 phase 2: indirect command buffers encoded by a kernel. The command_buffer handle is the address of NVGMetal's
  // ICB memory (nvg_icb_gpu.h: a header, then one record per command); each encode intrinsic becomes loads and stores
  // at the record's offsets. Nothing else changes: the stores are ordinary device stores.
  Value *icbEncode(CallInst *ci, StringRef n) {
    auto i64 = B.getInt64Ty(); auto *i8 = B.getInt8Ty();
    auto addr = [&](Value *v) -> Value * {
      if (v->getType()->isPointerTy()) return B.CreatePtrToInt(v, i64);
      return B.CreateZExtOrTrunc(v, i64);
    };
    auto rec = [&](unsigned a) -> Value * {   // the record of command (arg a, arg a+1)
      Value *base = ci->getArgOperand(a), *idx = B.CreateZExtOrTrunc(ci->getArgOperand(a + 1), i64);
      Value *off = B.CreateAdd(B.getInt64(NVG_ICBG_HEADER), B.CreateMul(idx, B.getInt64(NVG_ICBG_REC)));
      return B.CreateGEP(i8, base, off);
    };
    auto at = [&](Value *r, unsigned off) -> Value * { return off ? B.CreateConstGEP1_32(i8, r, off) : r; };
    auto st32 = [&](Value *r, unsigned off, Value *v) { B.CreateAlignedStore(B.CreateZExtOrTrunc(v, X.i32()), at(r, off), Align(4)); };
    auto st64 = [&](Value *r, unsigned off, Value *v) { B.CreateAlignedStore(addr(v), at(r, off), Align(8)); };
    auto ld32 = [&](Value *r, unsigned off) -> Value * { return B.CreateAlignedLoad(X.i32(), at(r, off), Align(4)); };
    auto orFlags = [&](Value *r, unsigned keep, unsigned set) {   // flags = (flags & keep) | set
      Value *f = ld32(r, NVG_ICBG_FLAGS);
      st32(r, NVG_ICBG_FLAGS, B.CreateOr(B.CreateAnd(f, B.getInt32(keep)), B.getInt32(set)));
    };
    auto bit = [&](Value *r, unsigned off, Value *index) {   // a set mask's bit for buffer index (0..30)
      Value *m = ld32(r, off), *ix = B.CreateZExtOrTrunc(index, X.i32());
      st32(r, off, B.CreateOr(m, B.CreateShl(B.getInt32(1), B.CreateAnd(ix, B.getInt32(31)))));
    };
    auto slot = [&](Value *r, unsigned base, Value *index, unsigned bytes) -> Value * {
      Value *ix = B.CreateZExtOrTrunc(B.CreateAnd(B.CreateZExtOrTrunc(index, X.i32()), B.getInt32(31)), i64);
      return B.CreateGEP(i8, at(r, base), B.CreateMul(ix, B.getInt64(bytes)));
    };
    const unsigned keepState = NVG_ICBG_F_BARRIER | NVG_ICBG_F_PSO;
    if (n == "air.get_size_command_buffer") {
      return B.CreateZExtOrTrunc(B.CreateAlignedLoad(X.i32(), B.CreateConstGEP1_32(i8, ci->getArgOperand(0), NVG_ICBG_H_COUNT), Align(4)),
                                 ci->getType());
    }
    if (n == "air.reset_render_command" || n == "air.reset_compute_command") {
      Value *r = rec(0);
      st32(r, NVG_ICBG_FLAGS, B.getInt32(0)); st64(r, NVG_ICBG_PSO, B.getInt64(0));
      st32(r, NVG_ICBG_VSET, B.getInt32(0)); st32(r, NVG_ICBG_FSET, B.getInt32(0));
      for (unsigned k = 0; k < NVG_ICBG_TGLEN_N; k++) st32(r, NVG_ICBG_TGLEN + 4 * k, B.getInt32(0));
      return nullptr;
    }
    if (n == "air.copy_render_command" || n == "air.copy_compute_command") {   // (dst, i, src, j): the whole record
      Value *d = rec(0), *src = rec(2);
      for (unsigned o = 0; o < NVG_ICBG_REC; o += 8)
        B.CreateAlignedStore(B.CreateAlignedLoad(i64, at(src, o), Align(8)), at(d, o), Align(8));
      return nullptr;
    }
    if (n == "air.set_pipeline_state_render_command" || n == "air.set_pipeline_state_compute_command") {
      Value *r = rec(0); st64(r, NVG_ICBG_PSO, ci->getArgOperand(2)); orFlags(r, ~0u, NVG_ICBG_F_PSO); return nullptr;
    }
    if (n.starts_with("air.set_vertex_buffer_render_command") || n.starts_with("air.set_kernel_buffer_compute_command") ||
        n.starts_with("air.set_mesh_buffer_render_command") || n.starts_with("air.set_object_buffer_render_command")) {
      // (cmd, i, ptr, stride, index): the attribute stride is not carried (-1 when the shader gave none)
      Value *r = rec(0), *index = ci->getArgOperand(ci->arg_size() - 1);
      if (ci->arg_size() == 5) if (auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(3))) if (!c->isMinusOne())
        fail("intrinsic", n.str() + " with an attribute stride (supportDynamicAttributeStride in a GPU-encoded command)");
      B.CreateAlignedStore(addr(ci->getArgOperand(2)), slot(r, NVG_ICBG_VBUF, index, 8), Align(8));
      bit(r, NVG_ICBG_VSET, index); return nullptr;
    }
    if (n.starts_with("air.set_fragment_buffer_render_command")) {
      Value *r = rec(0), *index = ci->getArgOperand(3);
      B.CreateAlignedStore(addr(ci->getArgOperand(2)), slot(r, NVG_ICBG_FBUF, index, 8), Align(8));
      bit(r, NVG_ICBG_FSET, index); return nullptr;
    }
    if (n == "air.draw_primitives_render_command") {   // (cmd, i, primitive, start, count, instances, base instance)
      Value *r = rec(0);
      st32(r, NVG_ICBG_PRIM, ci->getArgOperand(2));
      st32(r, NVG_ICBG_DRAW + 0, ci->getArgOperand(4)); st32(r, NVG_ICBG_DRAW + 4, ci->getArgOperand(5));
      st32(r, NVG_ICBG_DRAW + 8, ci->getArgOperand(3)); st32(r, NVG_ICBG_DRAW + 12, ci->getArgOperand(6));
      st32(r, NVG_ICBG_DRAW + 16, B.getInt32(0));
      orFlags(r, keepState, NVG_ICBG_F_ARMED); return nullptr;
    }
    if (n.starts_with("air.draw_indexed_primitives_render_command")) {
      // (cmd, i, primitive, index count, index pointer, instances, base vertex, base instance); the pointer's type
      // (p1i16 / p1i32) is the index type
      Value *r = rec(0);
      const bool i32x = n.ends_with("i32");
      if (!i32x && !n.ends_with("i16")) fail("intrinsic", n.str() + ": index type");
      st32(r, NVG_ICBG_PRIM, ci->getArgOperand(2));
      st32(r, NVG_ICBG_DRAW + 0, ci->getArgOperand(3)); st32(r, NVG_ICBG_DRAW + 4, ci->getArgOperand(5));
      st32(r, NVG_ICBG_DRAW + 8, B.getInt32(0)); st32(r, NVG_ICBG_DRAW + 12, ci->getArgOperand(6));
      st32(r, NVG_ICBG_DRAW + 16, ci->getArgOperand(7));
      st64(r, NVG_ICBG_INDEX, ci->getArgOperand(4));
      orFlags(r, keepState, NVG_ICBG_F_ARMED | NVG_ICBG_F_INDEXED | (i32x ? NVG_ICBG_F_INDEX32 : 0)); return nullptr;
    }
    if (n == "air.concurrent_dispatch_threadgroups_compute_command" || n == "air.concurrent_dispatch_threads_compute_command") {
      Value *r = rec(0), *g = ci->getArgOperand(2), *t = ci->getArgOperand(3);
      for (unsigned k = 0; k < 3; k++) {
        st32(r, NVG_ICBG_GRID + 4 * k, B.CreateExtractElement(g, k)); st32(r, NVG_ICBG_TG + 4 * k, B.CreateExtractElement(t, k));
      }
      orFlags(r, keepState, NVG_ICBG_F_ARMED | (n.contains("_threads_") ? NVG_ICBG_F_THREADS : 0)); return nullptr;
    }
    if (n == "air.set_threadgroup_memory_length_compute_command") {   // (cmd, i, length, index)
      Value *r = rec(0); Value *ix = B.CreateZExtOrTrunc(ci->getArgOperand(3), X.i32());
      Value *ok = B.CreateICmpULT(ix, B.getInt32(NVG_ICBG_TGLEN_N));
      Value *p = B.CreateGEP(i8, at(r, NVG_ICBG_TGLEN), B.CreateZExt(B.CreateMul(B.CreateSelect(ok, ix, B.getInt32(0)), B.getInt32(4)), i64));
      Value *old = B.CreateAlignedLoad(X.i32(), p, Align(4));
      B.CreateAlignedStore(B.CreateSelect(ok, B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), old), p, Align(4));
      return nullptr;
    }
    if (n == "air.set_barrier_compute_command" || n == "air.set_barrier_render_command") { orFlags(rec(0), ~0u, NVG_ICBG_F_BARRIER); return nullptr; }
    if (n == "air.clear_barrier_compute_command" || n == "air.clear_barrier_render_command") { orFlags(rec(0), ~(unsigned)NVG_ICBG_F_BARRIER, 0); return nullptr; }
    fail("intrinsic", "AIR intrinsic not supported yet: " + n.str() + " (GPU-encoded indirect command buffers)");
    return nullptr;
  }
  Value *pack(CallInst *ci, StringRef name) {
    bool pk = name.starts_with("air.pack.");
    StringRef f = name.drop_front(pk ? 9 : 11);
    Value *x = ci->getArgOperand(0); Type *rt = ci->getType();
    auto fconst = [&](double d) { return ConstantFP::get(X.f32(), d); };
    auto clampf = [&](Value *v, double lo, double hi) {
      return B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, v, fconst(lo)), fconst(hi));
    };
    struct Fmt { const char *name; unsigned n, bits; bool snorm; } fmts[] = {
        {"unorm4x8.", 4, 8, false}, {"snorm4x8.", 4, 8, true}, {"unorm2x16.", 2, 16, false}, {"snorm2x16.", 2, 16, true}};
    if (f.starts_with("half2x16.")) {
      if (pk) {
        Value *v = x->getType()->getScalarType()->isHalfTy() ? x : B.CreateFPTrunc(x, FixedVectorType::get(B.getHalfTy(), 2));
        return B.CreateBitCast(v, X.i32());
      }
      Value *h = B.CreateBitCast(B.CreateZExtOrTrunc(x, X.i32()), FixedVectorType::get(B.getHalfTy(), 2));
      return rt->getScalarType()->isHalfTy() ? h : B.CreateFPExt(h, rt);
    }
    if (f.starts_with("unorm.rgb565.")) {
      static const unsigned shift[3] = {0, 5, 11}, mask[3] = {31, 63, 31};
      if (pk) {
        Value *acc = nullptr;
        for (unsigned k = 0; k < 3; ++k) {
          Value *c = B.CreateExtractElement(x, k);
          if (!c->getType()->isFloatTy()) c = B.CreateFPExt(c, X.f32());
          c = B.CreateUnaryIntrinsic(Intrinsic::rint, B.CreateFMul(clampf(c, 0, 1), fconst(mask[k])));
          Value *u = B.CreateShl(B.CreateFPToUI(c, X.i32()), shift[k]);
          acc = acc ? B.CreateOr(acc, u) : u;
        }
        return B.CreateTrunc(acc, rt);
      }
      Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 3));
      for (unsigned k = 0; k < 3; ++k) {
        Value *c = B.CreateUIToFP(B.CreateAnd(B.CreateLShr(w, shift[k]), mask[k]), X.f32());
        r = B.CreateInsertElement(r, B.CreateFDiv(c, fconst(mask[k])), k);
      }
      return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
    }
    // MTLPixelFormatRGB10A2Unorm's word: r bits 0..9, g 10..19, b 20..29, a 30..31
    if (f.starts_with("unorm.rgb10a2.") || f.starts_with("unorm10a2.")) {
      static const unsigned shift[4] = {0, 10, 20, 30}, mask[4] = {1023, 1023, 1023, 3};
      if (pk) {
        Value *acc = nullptr;
        for (unsigned k = 0; k < 4; ++k) {
          Value *c = B.CreateExtractElement(x, k);
          if (!c->getType()->isFloatTy()) c = B.CreateFPExt(c, X.f32());
          c = B.CreateUnaryIntrinsic(Intrinsic::rint, B.CreateFMul(clampf(c, 0, 1), fconst(mask[k])));
          Value *u = B.CreateShl(B.CreateFPToUI(c, X.i32()), shift[k]);
          acc = acc ? B.CreateOr(acc, u) : u;
        }
        return B.CreateZExtOrTrunc(acc, rt);
      }
      Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 4));
      for (unsigned k = 0; k < 4; ++k) {
        Value *c = B.CreateUIToFP(B.CreateAnd(B.CreateLShr(w, shift[k]), mask[k]), X.f32());
        r = B.CreateInsertElement(r, B.CreateFDiv(c, fconst(mask[k])), k);
      }
      return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
    }
    // MTLPixelFormatRG11B10Float: r bits 0..10 and g 11..21 (5-bit exponent, 6-bit mantissa), b 22..31 (5 / 5), no
    // sign: each is a half with its low mantissa bits zero, so the exact value is that half
    if (!pk && (f.starts_with("unorm.rg11b10f.") || f.starts_with("rg11b10f."))) {
      static const unsigned shift[3] = {0, 11, 22}, mask[3] = {0x7ff, 0x7ff, 0x3ff}, up[3] = {4, 4, 5};
      Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 3));
      for (unsigned k = 0; k < 3; ++k) {
        Value *h = B.CreateShl(B.CreateAnd(B.CreateLShr(w, shift[k]), mask[k]), up[k]);
        r = B.CreateInsertElement(r, B.CreateFPExt(B.CreateBitCast(B.CreateTrunc(h, B.getInt16Ty()), B.getHalfTy()), X.f32()), k);
      }
      return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
    }
    // MTLPixelFormatRGB9E5Float: mantissas r bits 0..8, g 9..17, b 18..26, shared exponent 27..31 (bias 15), no
    // implicit one: m * 2^(e - 24), exact in a float (2^(e - 24) is the normal float with exponent field e + 103)
    if (!pk && (f.starts_with("unorm.rgb9e5.") || f.starts_with("rgb9e5."))) {
      Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), 3));
      Value *e = B.CreateBitCast(B.CreateShl(B.CreateAdd(B.CreateLShr(w, 27), B.getInt32(103)), 23), X.f32());
      for (unsigned k = 0; k < 3; ++k)
        r = B.CreateInsertElement(r, B.CreateFMul(B.CreateUIToFP(B.CreateAnd(B.CreateLShr(w, 9 * k), 511), X.f32()), e), k);
      return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
    }
    for (auto &m : fmts) {
      if (!f.starts_with(m.name)) continue;
      double scale = m.snorm ? (1u << (m.bits - 1)) - 1 : (1u << m.bits) - 1;
      unsigned fieldMask = (1u << m.bits) - 1;
      if (pk) {
        Value *acc = nullptr;
        for (unsigned k = 0; k < m.n; ++k) {
          Value *c = B.CreateExtractElement(x, k);
          if (!c->getType()->isFloatTy()) c = B.CreateFPExt(c, X.f32());
          c = B.CreateUnaryIntrinsic(Intrinsic::rint, B.CreateFMul(clampf(c, m.snorm ? -1 : 0, 1), fconst(scale)));
          Value *u = B.CreateAnd(m.snorm ? B.CreateFPToSI(c, X.i32()) : B.CreateFPToUI(c, X.i32()), fieldMask);
          if (k) u = B.CreateShl(u, k * m.bits);
          acc = acc ? B.CreateOr(acc, u) : u;
        }
        return B.CreateZExtOrTrunc(acc, rt);
      }
      Value *w = B.CreateZExtOrTrunc(x, X.i32()), *r = UndefValue::get(FixedVectorType::get(X.f32(), m.n));
      for (unsigned k = 0; k < m.n; ++k) {
        Value *field = B.CreateTrunc(B.CreateLShr(w, k * m.bits), IntegerType::get(X.C, m.bits));
        Value *c = m.snorm ? B.CreateSIToFP(field, X.f32()) : B.CreateUIToFP(field, X.f32());
        c = B.CreateFDiv(c, fconst(scale));
        if (m.snorm) c = B.CreateBinaryIntrinsic(Intrinsic::maxnum, c, fconst(-1));
        r = B.CreateInsertElement(r, c, k);
      }
      return rt->getScalarType()->isFloatTy() ? r : B.CreateFPTrunc(r, rt);
    }
    fail("intrinsic", "AIR intrinsic not supported yet: " + name);
  }

  // Metal's mesh output calls (arguments: the mesh, then as below), as NVIDIA's lowering writes the same outputs:
  //   set_position_mesh(m, vertex, v)            write.attribute(0, slot 0, 0, vertex, 0, v)
  //   set_vertex_data_mesh(m, member, vertex, v) the member's slot (19 + location), per vertex
  //   set_primitive_data_mesh(m, member, prim, v) the member's slot, per primitive
  //   set_render_target_array_index_mesh(m, prim, v)  slot 4 (Layer), per primitive
  //   set_viewport_array_index_mesh(m, prim, v)  slot 5 (ViewportIndex), per primitive
  //   set_primitive_id_mesh(m, prim, v)          slot 2 (PrimitiveID), per primitive (pb35 cprim)
  //   set_clip_distance_mesh(m, i, vertex, v)    write.attribute.f32 at slot 8 + i, per vertex (pb35 cclip: clip
  //                                              distance i is slot 8 + i, component 0); i must be a constant
  //   set_index_mesh(m, i, v)                    write.mesh.index.i8(4 + i, v): Metal's flat index is NVIDIA's,
  //                                              k * primitive + corner for k = 1, 2, 3 (p/l/a.mesh)
  //   set_primitive_count_mesh(m, n)             write.mesh.index.i32(0, n), from the calling thread (NVIDIA's
  //                                              SetMeshOutputsEXT writes it from thread 0, as all threads call it;
  //                                              Metal lets any one thread call it)
  void mesh(CallInst *ci, StringRef n) {
    if (X.stage != "mesh") fail("intrinsic", n.str() + " outside a mesh function");
    auto to32 = [&](Value *v) -> Value * {
      Type *et = v->getType()->getScalarType();
      if (et->isFloatTy() || et->isIntegerTy(32)) return v;
      unsigned k = v->getType()->isVectorTy() ? cast<FixedVectorType>(v->getType())->getNumElements() : 1;
      Type *t = et->isFloatingPointTy() ? X.f32() : X.i32(); if (k > 1) t = FixedVectorType::get(t, k);
      return et->isFloatingPointTy() ? B.CreateFPExt(v, t) : B.CreateZExt(v, t);
    };
    auto member = [&](std::map<unsigned, unsigned> &m) {
      auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(1));
      if (!c || !m.count((unsigned)c->getZExtValue())) fail("intrinsic", n.str() + " of a member the mesh type does not declare");
      return m[(unsigned)c->getZExtValue()];
    };
    if (n == "air.set_position_mesh") X.writeAttrAt(ci->getArgOperand(2), 0, ci->getArgOperand(1));
    else if (n.starts_with("air.set_vertex_data_mesh.")) X.writeAttrAt(to32(ci->getArgOperand(3)), member(X.meshVtxSlot), ci->getArgOperand(2));
    else if (n.starts_with("air.set_primitive_data_mesh.")) X.writeAttrAt(to32(ci->getArgOperand(3)), member(X.meshPrimSlot), ci->getArgOperand(2));
    else if (n.starts_with("air.set_render_target_array_index_mesh."))
      X.writeAttrAt(B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), 4, ci->getArgOperand(1));
    else if (n.starts_with("air.set_viewport_array_index_mesh.")) {   // slot 5 (ViewportIndex), per primitive, as the Layer above
      X.viewportIndex = true;
      X.writeAttrAt(B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), 5, ci->getArgOperand(1));
    }
    else if (n == "air.set_primitive_id_mesh")
      X.writeAttrAt(B.CreateZExtOrTrunc(ci->getArgOperand(2), X.i32()), 2, ci->getArgOperand(1));
    else if (n == "air.set_clip_distance_mesh") {
      auto *i = dyn_cast<ConstantInt>(ci->getArgOperand(1));
      if (!i || i->getZExtValue() >= X.meshClip) fail("intrinsic", "set_clip_distance_mesh of an index that is not a constant below the declared array size");
      X.writeAttrAt(to32(ci->getArgOperand(3)), 8 + (unsigned)i->getZExtValue(), ci->getArgOperand(2));
    }
    else if (n == "air.set_index_mesh") {
      Value *v = ci->getArgOperand(2);
      if (!v->getType()->isIntegerTy(8)) fail("intrinsic", "set_index_mesh of a non-uchar index");
      B.CreateCall(X.decl("llvm.nvvm.write.mesh.index.i8", B.getVoidTy(), {X.i32(), B.getInt8Ty()}),
                   {B.CreateAdd(ci->getArgOperand(1), B.getInt32(4)), v});
    } else if (n == "air.set_primitive_count_mesh")
      B.CreateCall(X.decl("llvm.nvvm.write.mesh.index.i32", B.getVoidTy(), {X.i32(), X.i32()}), {B.getInt32(0), ci->getArgOperand(1)});
    else fail("intrinsic", "mesh call not translated yet: " + n.str());
  }

  // nullptr: lowered and erased (void); otherwise the replacement
  void call(CallInst *ci) {
    Function *f = ci->getCalledFunction();
    if (!f) {
      // an empty inline asm (ANGLE's optimization barrier, asm volatile("" ::: "memory") or asm("" : "+r"(x))): no
      // instruction to run; a value it returns is its tied operand, unchanged
      if (auto *ia = dyn_cast<InlineAsm>(ci->getCalledOperand()); ia && StringRef(ia->getAsmString()).trim().empty()) {
        Value *r = nullptr;
        if (!ci->getType()->isVoidTy()) {
          for (Value *op : ci->args()) if (op->getType() == ci->getType()) { r = op; break; }
          if (!r) fail("legalization", "an empty inline asm whose result is none of its operands");
          ci->replaceAllUsesWith(r);
        }
        ci->eraseFromParent();
        return;
      }
      fail("legalization", ci->isInlineAsm() ? "inline asm that is not empty" : "indirect call (visible functions need linking)");
    }
    StringRef n = f->getName();
    if (n.starts_with("llvm.agx")) {   // Apple GPU intrinsics: NVIDIA's compiler returns no code for one, without a word
      B.SetInsertPoint(ci);
      Value *m = agxMatmad(ci, n);
      ci->replaceAllUsesWith(m); ci->eraseFromParent();
      return;
    }
    if (!n.starts_with("air.")) return;
    B.SetInsertPoint(ci);
    Value *r = nullptr; bool handled = true;
    if (n.starts_with("air.convert.")) r = convert(ci, n);
    else if (n.starts_with("air.atomic.") && n != "air.atomic.fence") r = atomic(ci, n);   // the fence is a barrier (below)
    else if (n == "air.intersect" || n.starts_with("air.intersect.")) r = intersect(ci, n);
    else if (n.contains("_intersection_query")) { bool gone = false; r = query(ci, n, gone); }
    else if (n == "air.get_null_intersection_function_table") r = Constant::getNullValue(ci->getType());
    else if (n.starts_with("air.get_num_samples.") && ci->arg_size() <= 1 && ci->getType()->isIntegerTy())
      // the render target's sample count: fixed per pipeline (rasterSampleCount, given by --samples). ANGLE's
      // alpha-to-coverage emulation reads it on WebGL fragments (VSBM in Brave, K1 0652)
      r = ConstantInt::get(ci->getType(), X.samples);
    else if (n == "air.wg.barrier" || n == "air.simdgroup.barrier" || n.starts_with("air.mem.barrier") || n == "air.atomic.fence") {
      unsigned flags = 0;
      if (auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(0))) flags = c->getZExtValue();
      if (n == "air.wg.barrier") { B.CreateCall(X.decl("llvm.nvvm.barrier0", B.getVoidTy(), {})); X.usesBarrier = true; }
      auto membar = [&](unsigned m) { B.CreateCall(X.decl("llvm.nvvm.membar", B.getVoidTy(), {X.i32()}), {B.getInt32(m)}); };
      if (flags & 2) membar(n == "air.wg.barrier" ? 17 : 17);
      if (flags & (1 | 4)) membar(0);
      if (n == "air.simdgroup.barrier" && !flags) membar(17);
    } else if (n.starts_with("air.simd_") || n.starts_with("air.quad_")) r = simd(ci, n);
    else if (n == "air.set_threadgroups_per_grid_mesh_properties") {
      if (X.stage != "object" || !X.grid) fail("intrinsic", n.str() + " outside an object function");
      Value *v = ci->getArgOperand(1);
      if (v->getType() != FixedVectorType::get(X.i32(), 3)) fail("intrinsic", n.str() + " of a grid that is not a uint3");
      X.taskGrid(B.CreateExtractElement(v, uint64_t(0)), B.CreateExtractElement(v, 1), B.CreateExtractElement(v, 2));
    } else if (n == "air.discard_fragment") {
      B.CreateCall(X.decl("llvm.nvvm.discard.fragment", B.getVoidTy(), {B.getInt1Ty()}), {B.getTrue()});
      B.CreateCall(X.decl("llvm.nvvm.exit", B.getVoidTy(), {}));
      X.usesDiscard = true;
    } else if (n.starts_with("air.dfdx") || n.starts_with("air.dfdy") || n.starts_with("air.fwidth")) {
      bool coarse = n.contains("coarse");
      auto d = [&](const char *axis, Value *v) {
        return mapScalar(B, v, [&](Value *s) {
          Value *x = s->getType()->isFloatTy() ? s : B.CreateFPExt(s, X.f32());
          Value *r = B.CreateCall(X.decl(std::string("llvm.nvvm.") + axis + (coarse ? ".coarse.f32" : ".fine.f32"), X.f32(), {X.f32()}, true), {x});
          return s->getType()->isFloatTy() ? r : B.CreateFPTrunc(r, s->getType());
        });
      };
      Value *v = ci->getArgOperand(0);
      if (n.starts_with("air.dfdx")) r = d("dfdx", v);
      else if (n.starts_with("air.dfdy")) r = d("dfdy", v);
      else r = B.CreateFAdd(B.CreateUnaryIntrinsic(Intrinsic::fabs, d("dfdx", v)), B.CreateUnaryIntrinsic(Intrinsic::fabs, d("dfdy", v)));
    } else if (n.starts_with("air.simdgroup_async_copy_1d") || n.starts_with("air.simdgroup_async_copy_2d")) {
      // simdgroup_event::async_copy, done synchronously: the simdgroup's active lanes share the elements (lane rank r
      // of k takes r, r + k, ...), then the event is a non-null handle whose wait is the simdgroup barrier. Operands
      // (the MSL header's __metal_simdgroup_async_copy_*):
      //   1d: elem size, elem align, dst, src, n elements
      //   2d: elem size, elem align, dst, dst elements per row, dst elem stride, dst tile (w, h),
      //       src, src elements per row, src elem stride, src tile (w, h), src offset (x, y), clamp mode
      //   the dst tile is written whole; an element outside the src tile is 0 (clamp_to_zero, 0) or the nearest edge
      //   element (clamp_to_edge, 1)
      X.usesSubgroup = true;
      bool two = n.starts_with("air.simdgroup_async_copy_2d");
      auto a = [&](unsigned i) { return ci->getArgOperand(i); };
      auto *esz = dyn_cast<ConstantInt>(a(0)), *eal = dyn_cast<ConstantInt>(a(1));
      if (!esz || !eal || ci->arg_size() < (two ? 12u : 5u)) fail("intrinsic", n.str() + " with an element size that is not a constant");
      uint64_t size = esz->getZExtValue(), align = eal->getZExtValue();
      unsigned wb = size % 4 == 0 && align % 4 == 0 ? 4 : size % 2 == 0 && align % 2 == 0 ? 2 : 1;   // the word copied
      Type *W = IntegerType::get(X.C, wb * 8), *I64 = B.getInt64Ty();
      uint64_t words = size / wb;
      Value *mask = ballot(B.getTrue()), *lane = X.sreg(12);
      Value *rank = B.CreateZExt(B.CreateUnaryIntrinsic(Intrinsic::ctpop, B.CreateAnd(mask, B.CreateSub(B.CreateShl(B.getInt32(1), lane), B.getInt32(1)))), I64);
      Value *cnt = B.CreateZExt(B.CreateUnaryIntrinsic(Intrinsic::ctpop, mask), I64);
      auto i64 = [&](Value *v) { return B.CreateZExtOrTrunc(v, I64); };
      auto el = [&](Value *v, unsigned k) { return i64(B.CreateExtractElement(v, uint64_t(k))); };
      Value *dst = a(2), *src, *total, *dW = nullptr, *dEpr = nullptr, *dSt = nullptr, *sEpr = nullptr, *sSt = nullptr, *sW = nullptr,
            *sH = nullptr, *oX = nullptr, *oY = nullptr, *edge = nullptr;
      if (two) {
        dEpr = i64(a(3)); dSt = i64(a(4)); dW = el(a(5), 0); Value *dH = el(a(5), 1);
        src = a(6); sEpr = i64(a(7)); sSt = i64(a(8)); sW = el(a(9), 0); sH = el(a(9), 1);
        oX = el(a(10), 0); oY = el(a(10), 1);
        edge = B.CreateICmpNE(B.CreateZExtOrTrunc(a(11), X.i32()), B.getInt32(0));
        total = B.CreateMul(dW, dH);
      } else { src = a(3); total = i64(a(4)); }
      // for (e = rank; e < total; e += cnt)
      Function *fn = B.GetInsertBlock()->getParent();
      BasicBlock *pre = B.GetInsertBlock(), *body = BasicBlock::Create(X.C, "acopy.body", fn), *done = BasicBlock::Create(X.C, "acopy.done", fn);
      BasicBlock *rest = pre->splitBasicBlock(ci, "acopy.after");
      pre->getTerminator()->eraseFromParent();
      B.SetInsertPoint(pre);
      B.CreateCondBr(B.CreateICmpULT(rank, total), body, done);
      B.SetInsertPoint(body);
      PHINode *e = B.CreatePHI(I64, 2); e->addIncoming(rank, pre);
      Value *dOff, *sOff, *zero = B.getFalse();
      if (two) {
        Value *x = B.CreateURem(e, dW), *y = B.CreateUDiv(e, dW);
        Value *sx = B.CreateAdd(x, oX), *sy = B.CreateAdd(y, oY);   // signed offsets: wrap, then the unsigned test
        Value *in = B.CreateAnd(B.CreateICmpULT(sx, sW), B.CreateICmpULT(sy, sH));
        auto clampTo = [&](Value *v, Value *n) {   // [0, n - 1] of a signed coordinate
          Value *c = B.CreateSelect(B.CreateICmpSLT(v, B.getInt64(0)), B.getInt64(0), v);
          Value *top = B.CreateSub(n, B.getInt64(1));
          return B.CreateSelect(B.CreateICmpSGT(c, top), top, c);
        };
        sx = B.CreateSelect(in, sx, clampTo(sx, sW)); sy = B.CreateSelect(in, sy, clampTo(sy, sH));
        zero = B.CreateAnd(B.CreateNot(in), B.CreateOr(B.CreateNot(edge), B.CreateOr(B.CreateICmpEQ(sW, B.getInt64(0)), B.CreateICmpEQ(sH, B.getInt64(0)))));
        dOff = B.CreateAdd(B.CreateMul(y, dEpr), B.CreateMul(x, dSt));
        sOff = B.CreateAdd(B.CreateMul(sy, sEpr), B.CreateMul(sx, sSt));
      } else dOff = sOff = e;
      for (uint64_t k = 0; k < words; ++k) {
        Value *di = B.CreateAdd(B.CreateMul(dOff, B.getInt64(words)), B.getInt64(k)), *si = B.CreateAdd(B.CreateMul(sOff, B.getInt64(words)), B.getInt64(k));
        Value *sp = B.CreateGEP(W, src, si);
        Value *v = two ? B.CreateSelect(zero, ConstantInt::get(W, 0), B.CreateLoad(W, B.CreateSelect(zero, B.CreateGEP(W, src, B.getInt64(0)), sp)))
                       : (Value *)B.CreateLoad(W, sp);
        B.CreateStore(v, B.CreateGEP(W, dst, di));
      }
      Value *nx = B.CreateAdd(e, cnt); e->addIncoming(nx, B.GetInsertBlock());
      B.CreateCondBr(B.CreateICmpULT(nx, total), body, done);
      B.SetInsertPoint(done);
      B.CreateBr(rest);
      B.SetInsertPoint(ci);
      // the event: any non-null handle (the copy is complete)
      Type *rt = ci->getType();
      if (rt->isPointerTy()) r = B.CreateIntToPtr(B.getInt64(1), rt);
      else if (rt->isIntegerTy()) r = ConstantInt::get(rt, 1);
      else if (!rt->isVoidTy()) fail("intrinsic", n.str() + " returning an event that is neither a pointer nor an integer");
    } else if (n == "air.wait_simdgroup_events") {
      // every copy is complete when it returns; the wait orders the lanes' writes for the simdgroup (simdgroup barrier)
      B.CreateCall(X.decl("llvm.nvvm.membar", B.getVoidTy(), {X.i32()}), {B.getInt32(17)});
    } else if (n.starts_with("air.get_null_simdgroup_event")) {
      r = Constant::getNullValue(ci->getType());
    } else if (n.starts_with("air.is_null_simdgroup_event")) {
      Value *ev = ci->getArgOperand(0);
      r = B.CreateZExtOrTrunc(ev->getType()->isPointerTy() ? B.CreateIsNull(ev) : B.CreateICmpEQ(ev, Constant::getNullValue(ev->getType())), ci->getType());
    } else if (n.starts_with("air.simdgroup_matrix_8x8_")) {
      // simdgroup_matrix<T, 8, 8> (AIR: a <64 x T> value, row-major r * 8 + c). Correct first: every thread holds the
      // whole matrix (loads read all 64 elements, the product is the full 8x8x8 in the result's type), and a store writes
      // the two elements of the thread's lane (2l, 2l + 1), so the simdgroup writes each element once. The shapes of
      // NVIDIA's cooperative matrices (VK_KHR_cooperative_matrix) were not read on 620.70.06: this is the lowering until
      // a distributed one (or a cooperative matrix shape) is measured
      auto at = [&](Value *base, Value *stride, Value *origin, Value *tr, unsigned r, unsigned c) {
        Value *ox = B.CreateExtractElement(origin, uint64_t(0)), *oy = B.CreateExtractElement(origin, 1);
        Value *rr = B.CreateSelect(tr, B.getInt64(c), B.getInt64(r)), *cc = B.CreateSelect(tr, B.getInt64(r), B.getInt64(c));
        return B.CreateAdd(B.CreateMul(B.CreateAdd(oy, rr), stride), B.CreateAdd(ox, cc));
      };
      auto *vt = n.contains("_store.") ? cast<FixedVectorType>(ci->getArgOperand(0)->getType()) : dyn_cast<FixedVectorType>(ci->getType());
      if (!vt || vt->getNumElements() != 64) fail("intrinsic", n.str() + ": not a 64-element matrix");
      Type *et = vt->getElementType();
      if (n.starts_with("air.simdgroup_matrix_8x8_init_filled.")) {
        r = B.CreateVectorSplat(64, ci->getArgOperand(0));
      } else if (n.starts_with("air.simdgroup_matrix_8x8_init_diag.")) {
        Value *d = ci->getArgOperand(0), *z = Constant::getNullValue(et), *m = UndefValue::get(vt);
        for (unsigned i = 0; i < 64; i++) m = B.CreateInsertElement(m, i / 8 == i % 8 ? d : z, uint64_t(i));
        r = m;
      } else if (n.starts_with("air.simdgroup_matrix_8x8_load.")) {
        Value *p = ci->getArgOperand(0), *st = ci->getArgOperand(1), *o = ci->getArgOperand(2), *tr = ci->getArgOperand(3);
        Value *m = UndefValue::get(vt);
        for (unsigned i = 0; i < 64; i++)
          m = B.CreateInsertElement(m, B.CreateLoad(et, B.CreateGEP(et, p, at(p, st, o, tr, i / 8, i % 8))), uint64_t(i));
        r = m;
      } else if (n.starts_with("air.simdgroup_matrix_8x8_store.")) {
        Value *m = ci->getArgOperand(0), *p = ci->getArgOperand(1), *st = ci->getArgOperand(2), *o = ci->getArgOperand(3), *tr = ci->getArgOperand(4);
        Value *lane = B.CreateZExt(X.sreg(12), B.getInt64Ty());
        for (unsigned h = 0; h < 2; h++) {
          Value *i = B.CreateAdd(B.CreateMul(lane, B.getInt64(2)), B.getInt64(h));   // this lane's element 2l + h
          Value *rr = B.CreateUDiv(i, B.getInt64(8)), *cc = B.CreateURem(i, B.getInt64(8));
          Value *ox = B.CreateExtractElement(o, uint64_t(0)), *oy = B.CreateExtractElement(o, 1);
          Value *row = B.CreateSelect(tr, cc, rr), *col = B.CreateSelect(tr, rr, cc);
          Value *off = B.CreateAdd(B.CreateMul(B.CreateAdd(oy, row), st), B.CreateAdd(ox, col));
          B.CreateStore(B.CreateExtractElement(m, B.CreateTrunc(i, X.i32())), B.CreateGEP(et, p, off));
        }
      } else if (n.starts_with("air.simdgroup_matrix_8x8_multiply_accumulate.")) {
        Value *a = ci->getArgOperand(0), *b = ci->getArgOperand(1), *c = ci->getArgOperand(2);
        auto el = [&](Value *v, unsigned i) {
          Value *e = B.CreateExtractElement(v, uint64_t(i));
          return e->getType() == et ? e : (Value *)(et->getPrimitiveSizeInBits() > e->getType()->getPrimitiveSizeInBits() ? B.CreateFPExt(e, et) : B.CreateFPTrunc(e, et));
        };
        Value *m = UndefValue::get(vt);
        for (unsigned i = 0; i < 64; i++) {
          Value *acc = el(c, i);
          for (unsigned k = 0; k < 8; k++) acc = B.CreateFAdd(B.CreateFMul(el(a, (i / 8) * 8 + k), el(b, k * 8 + i % 8)), acc);
          m = B.CreateInsertElement(m, acc, uint64_t(i));
        }
        r = m;
      } else fail("intrinsic", "AIR intrinsic not supported yet: " + n.str());
    } else if (n.starts_with("air.get_sample_position.")) {
      // get_sample_position(sample, i32): NVIDIA's lowering of gl_SamplePosition (CPU oracle 15-dic): the driver's
      // sample-position byte (constant bank 0, offset = the sample) xor 0x88, its nibbles x (low) and y (high) / 16
      if (X.stage != "fragment") fail("intrinsic", n.str() + " outside a fragment function");
      Value *b = B.CreateZExt(B.CreateCall(X.decl("llvm.nvvm.load.constant.i8.i32", B.getInt8Ty(), {X.i32(), X.i32(), X.i32()}, true),
                                           {B.getInt32(0), B.getInt32(0), B.CreateZExtOrTrunc(ci->getArgOperand(0), X.i32())}), X.i32());
      b = B.CreateXor(b, B.getInt32(0x88));
      Value *x = B.CreateFMul(B.CreateUIToFP(B.CreateAnd(b, B.getInt32(15)), X.f32()), ConstantFP::get(X.f32(), 0.0625));
      Value *y = B.CreateFMul(B.CreateUIToFP(B.CreateLShr(b, B.getInt32(4)), X.f32()), ConstantFP::get(X.f32(), 0.0625));
      Value *v = B.CreateInsertElement(B.CreateInsertElement(UndefValue::get(FixedVectorType::get(X.f32(), 2)), x, B.getInt32(0)), y, B.getInt32(1));
      r = v->getType() == ci->getType() ? v : B.CreateFPTrunc(v, ci->getType());
    } else if (n.starts_with("air.interpolate_")) {
      // air.interpolate_{center,centroid,sample,offset}_{perspective,no_perspective}.<ty>(interpolant[, sample | offset]):
      // NVIDIA's lowering of interpolateAt* (CPU oracle 15-dic): read.attribute kind 0 (centre), 4 (centroid), 10 at a
      // packed 1/16-pixel offset (sample: the driver's sample-position byte; offset: the offset times 16, truncated)
      auto *g = dyn_cast<GlobalVariable>(ci->getArgOperand(0)->stripPointerCasts());
      auto it = g ? X.interpG.find(g) : X.interpG.end();
      if (it == X.interpG.end()) fail("intrinsic", n.str() + " of something that is not an interpolant input");
      const auto &in = it->second;
      Type *rt = in.k > 1 ? (Type *)FixedVectorType::get(X.f32(), in.k) : X.f32();
      Value *v;
      if (n.starts_with("air.interpolate_center_")) v = X.readAttr(rt, 0, in.slot);
      else if (n.starts_with("air.interpolate_centroid_")) v = X.readAttr(rt, 4, in.slot);
      else if (n.starts_with("air.interpolate_sample_")) v = X.readAttrAt(rt, 10, in.slot, X.sampleIpaOffset(B.CreateZExtOrTrunc(ci->getArgOperand(1), X.i32())));
      else if (n.starts_with("air.interpolate_offset_")) {
        Value *o = ci->getArgOperand(1);
        auto comp = [&](unsigned c) {
          Value *x = B.CreateExtractElement(o, B.getInt32(c));
          if (!x->getType()->isFloatTy()) x = B.CreateFPExt(x, X.f32());
          return B.CreateFPToSI(B.CreateFMul(x, ConstantFP::get(X.f32(), 16.0)), X.i32());
        };
        v = X.readAttrAt(rt, 10, in.slot, X.ipaOffset(comp(0), comp(1)));
      } else fail("intrinsic", "AIR intrinsic not supported yet: " + n.str());
      r = v->getType() == ci->getType() ? v : B.CreateFPTrunc(v, ci->getType());
    } else if (n.starts_with("air.sample_") || n.starts_with("air.read_") || n.starts_with("air.write_") || n.starts_with("air.gather_") ||
               n.starts_with("air.get_width_") || n.starts_with("air.get_height_") || n.starts_with("air.get_depth_") ||
               n.starts_with("air.get_array_size_") || n.starts_with("air.get_num_mip_levels_") || n.starts_with("air.get_num_samples_") ||
               n.starts_with("air.get_null_texture_") || n.starts_with("air.is_null_texture_") ||
               n.starts_with("air.calculate_clamped_lod_") || n.starts_with("air.calculate_unclamped_lod_") ||
               n.starts_with("air.fence_texture_") || (n.starts_with("air.atomic_") && n.contains("_texture_")))
      r = texture(ci, n);
    else if (n == "air.get_read_sampler") r = Constant::getNullValue(ci->getType());
    else if (n.starts_with("air.map_screen_to_physical_coordinates") || n.starts_with("air.map_physical_to_screen_coordinates")) {
      // rasterization rate maps: the device has none (newRasterizationRateMapWithDescriptor: returns nil), so a decoder
      // only ever sees the identity mapping: the coordinate operand (the one of the result's type), unchanged
      for (Value *op : ci->args()) if (op->getType() == ci->getType()) { r = op; break; }
      if (!r) fail("intrinsic", n.str() + " without a coordinate operand of its result's type");
    }
    else if (n.ends_with("_render_command") || n.contains("_render_command.") || n.ends_with("_compute_command") ||
             n.contains("_compute_command.") || n == "air.get_size_command_buffer") r = icbEncode(ci, n);
    else if (n.ends_with("_mesh") || n.contains("_mesh.")) mesh(ci, n);
    else if (n.starts_with("air.pack.") || n.starts_with("air.unpack.")) r = pack(ci, n);
    else if (n.starts_with("air.load.device_coherent.") || n.starts_with("air.load.system_coherent.")) {
      // a coherent load: relaxed atomic at device scope, so it is not served from a stale L1 line
      Type *rt = ci->getType();
      auto *li = B.CreateLoad(rt, ci->getArgOperand(0)); li->setAtomic(AtomicOrdering::Monotonic);
      li->setAlignment(Align(rt->getPrimitiveSizeInBits() / 8)); r = li;
    } else if (n.starts_with("air.store.device_coherent.") || n.starts_with("air.store.system_coherent.")) {
      Value *v = ci->getArgOperand(0);
      auto *si = B.CreateStore(v, ci->getArgOperand(1)); si->setAtomic(AtomicOrdering::Monotonic);
      si->setAlignment(Align(v->getType()->getPrimitiveSizeInBits() / 8));
    } else if (n.starts_with("air.is_uniform.")) {
      // the same value in every active lane: compare with the first active lane's value
      X.usesSubgroup = true;
      Value *v = ci->getArgOperand(0);
      if (v->getType()->isIntegerTy(1)) v = B.CreateZExt(v, X.i32());
      Value *first = B.CreateBinaryIntrinsic(Intrinsic::cttz, ballot(B.getTrue()), B.getTrue());
      Value *v0 = shfl("idx", v, first, 31);
      Value *eq = v->getType()->isVectorTy() ? B.CreateAndReduce(B.CreateICmpEQ(v, v0)) : B.CreateICmpEQ(v, v0);
      r = vote(0, eq);
    }
    else if (n.starts_with("air.any") || n.starts_with("air.all")) {
      Value *v = ci->getArgOperand(0);
      r = v->getType()->isVectorTy() ? (n.starts_with("air.any") ? B.CreateOrReduce(v) : B.CreateAndReduce(v)) : v;
      if (r->getType() != ci->getType()) r = B.CreateZExtOrTrunc(r, ci->getType());
    } else {
      StringRef rest = n.drop_front(4);
      StringRef base = rest.split('.').first;
      bool fast = base.consume_front("fast_");
      bool sgn = rest.contains(".s.");
      bool fpTy = ci->getType()->getScalarType()->isFloatingPointTy() ||
                  (ci->arg_size() && ci->getArgOperand(0)->getType()->getScalarType()->isFloatingPointTy());
      if (fpTy) r = math(ci, base, fast); else r = integer(ci, base, sgn);
      if (!r && !fpTy) r = math(ci, base, fast);
      if (!r) handled = false;
      else if (fast) if (auto *I = dyn_cast<Instruction>(r)) if (isa<FPMathOperator>(I)) I->setFast(true);
    }
    if (!handled) fail("intrinsic", "AIR intrinsic not supported yet: " + n);
    if (r) {
      if (r->getType() != ci->getType()) fail("legalization", "result type of " + n);
      ci->replaceAllUsesWith(r);
    }
    ci->eraseFromParent();
  }
};

// every air.* intrinsic the entry can reach, for the classifier's "pending intrinsic" list
static std::set<std::string> reachableAir(Function *root) {
  std::set<std::string> out; std::set<Function *> seen; std::vector<Function *> work{root};
  while (!work.empty()) {
    Function *f = work.back(); work.pop_back();
    if (!seen.insert(f).second) continue;
    for (Instruction &I : instructions(f))
      if (auto *cb = dyn_cast<CallBase>(&I))
        if (Function *g = cb->getCalledFunction()) {
          if (g->getName().starts_with("air.")) out.insert(g->getName().str());
          else if (!g->isDeclaration()) work.push_back(g);
        }
  }
  return out;
}

// Links the __mm_* functions the shader calls from the embedded library and inlines them into the entry. The library's
// approximation hooks become the intrinsics NVIDIA's graphics compiler lowers (MUFU.RCP/RSQ/EX2/LG2, .ftz) and its
// rounding-to-half hook fptrunc + fpext (cvtHalf then keeps the rounding); llvm.is.fpclass and llvm.fshl, which clang
// 18 writes and NVIDIA's NVVM reader predates, are expanded to integer code.
static void expandForNvvm(Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *ii = dyn_cast<IntrinsicInst>(&I);
    if (!ii) continue;
    IRBuilder<> B(ii);
    Value *r = nullptr;
    if (ii->getIntrinsicID() == Intrinsic::is_fpclass && ii->getArgOperand(0)->getType()->isFloatTy()) {
      unsigned m = cast<ConstantInt>(ii->getArgOperand(1))->getZExtValue();
      Value *b = B.CreateBitCast(ii->getArgOperand(0), B.getInt32Ty());
      Value *a = B.CreateAnd(b, 0x7fffffffu), *neg = B.CreateICmpSLT(b, B.getInt32(0));
      Value *cls[5] = {
        B.CreateICmpUGT(a, B.getInt32(0x7f800000)),                                          // nan
        B.CreateICmpEQ(a, B.getInt32(0x7f800000)),                                           // inf
        B.CreateICmpULT(B.CreateSub(a, B.getInt32(0x00800000)), B.getInt32(0x7f000000)),    // normal
        B.CreateICmpULT(B.CreateSub(a, B.getInt32(1)), B.getInt32(0x007fffff)),             // subnormal
        B.CreateICmpEQ(a, B.getInt32(0))};                                                   // zero
      Value *qn = B.CreateICmpUGE(a, B.getInt32(0x7fc00000));
      r = B.getFalse();
      if (m & 1) r = B.CreateOr(r, B.CreateAnd(cls[0], B.CreateNot(qn)));
      if (m & 2) r = B.CreateOr(r, B.CreateAnd(cls[0], qn));
      // fcNegInf 4, NegNormal 8, NegSubnormal 16, NegZero 32 / PosZero 64, PosSubnormal 128, PosNormal 256, PosInf 512
      const unsigned negBit[4] = {4, 8, 16, 32}, posBit[4] = {512, 256, 128, 64};
      for (int k = 0; k < 4; ++k) {
        bool n = m & negBit[k], p = m & posBit[k];
        if (n && p) r = B.CreateOr(r, cls[k + 1]);
        else if (n) r = B.CreateOr(r, B.CreateAnd(cls[k + 1], neg));
        else if (p) r = B.CreateOr(r, B.CreateAnd(cls[k + 1], B.CreateNot(neg)));
      }
    } else if (ii->getIntrinsicID() == Intrinsic::fshl && ii->getType()->isIntegerTy(32)) {
      Value *s = B.CreateAnd(ii->getArgOperand(2), 31u);
      Value *hi = B.CreateShl(ii->getArgOperand(0), s);
      Value *lo = B.CreateLShr(ii->getArgOperand(1), B.CreateAnd(B.CreateSub(B.getInt32(32), s), 31u));
      r = B.CreateSelect(B.CreateICmpEQ(s, B.getInt32(0)), ii->getArgOperand(0), B.CreateOr(hi, lo));
    } else if (ii->getIntrinsicID() == Intrinsic::is_fpclass || ii->getIntrinsicID() == Intrinsic::fshl ||
               ii->getIntrinsicID() == Intrinsic::fshr) {
      fail("legalization", "metal_math: unexpanded " + ii->getCalledFunction()->getName());
    }
    if (r) { ii->replaceAllUsesWith(r); ii->eraseFromParent(); }
  }
}

// Before the library is inlined: a call to __mm_<fn> whose operands equal those of a dominating call of the same
// function is that call (they are pure); sin_p and cos_p of the same operand, one dominating the other, become one
// sincos_p (one argument reduction, both polynomials). Operands compare through the per-element extractelement and
// half-to-float fpext that mmCall writes.
static void fuseMathCalls(Ctx &X, Function *F) {
  auto key = [](Value *v) -> std::pair<Value *, int64_t> {
    if (auto *e = dyn_cast<ExtractElementInst>(v))
      if (auto *ci = dyn_cast<ConstantInt>(e->getIndexOperand())) return {e->getVectorOperand(), ci->getSExtValue()};
    if (auto *x = dyn_cast<FPExtInst>(v)) return {x->getOperand(0), -2};
    return {v, -1};
  };
  DominatorTree DT(*F);
  std::vector<CallInst *> calls;
  for (Instruction &I : instructions(F))
    if (auto *ci = dyn_cast<CallInst>(&I))
      if (Function *f = ci->getCalledFunction(); f && f->getName().starts_with("__mm_")) calls.push_back(ci);
  std::set<CallInst *> gone;
  // the pairs compared: every pair (in program order, operands read as they are at that moment, so a duplicate found
  // makes its users' operands equal too); past 2048 calls (a large ML kernel: n^2 pairs, seconds) only the pairs of
  // one function with the same operands at the start, which finds the same duplicates but those such a replacement
  // makes. Below the bound the result is the one every validated shader was compiled with.
  bool big = calls.size() > 2048;
  using Key = std::pair<Function *, std::vector<std::pair<Value *, int64_t>>>;
  std::map<Key, std::vector<CallInst *>> groups;
  auto keyOf = [&](CallInst *c) {
    Key k{c->getCalledFunction(), {}};
    for (unsigned i = 0; i < c->arg_size(); ++i) k.second.push_back(key(c->getArgOperand(i)));
    return k;
  };
  if (big) for (CallInst *c : calls) groups[keyOf(c)].push_back(c);
  auto dups = [&](const std::vector<CallInst *> &cs) {
    for (size_t i = 0; i < cs.size(); ++i) {
      if (gone.count(cs[i])) continue;
      for (size_t j = 0; j < cs.size(); ++j) {
        CallInst *a = cs[i], *b = cs[j];
        if (i == j || gone.count(b) || a->getCalledFunction() != b->getCalledFunction() || !DT.dominates(a, b)) continue;
        bool same = true;
        for (unsigned k = 0; k < a->arg_size(); ++k) same &= key(a->getArgOperand(k)) == key(b->getArgOperand(k));
        if (!same) continue;
        b->replaceAllUsesWith(a); gone.insert(b);
      }
    }
  };
  // duplicates
  if (big) for (auto &kv : groups) dups(kv.second);
  else dups(calls);
  for (CallInst *c : gone) c->eraseFromParent();
  // sin/cos pairs
  std::vector<CallInst *> sins, coss;
  for (CallInst *c : calls) if (!gone.count(c)) {
    StringRef n = c->getCalledFunction()->getName();
    if (n == "__mm_sin_p") sins.push_back(c); else if (n == "__mm_cos_p") coss.push_back(c);
  }
  std::set<CallInst *> used;
  std::map<std::pair<Value *, int64_t>, std::vector<CallInst *>> cosOf;   // past the bound: the cos_p of each operand
  if (big) for (CallInst *cc : coss) cosOf[key(cc->getArgOperand(0))].push_back(cc);
  for (CallInst *sc : sins)
    for (CallInst *cc : big ? cosOf[key(sc->getArgOperand(0))] : coss) {
      if (used.count(cc) || key(sc->getArgOperand(0)) != key(cc->getArgOperand(0))) continue;
      CallInst *first = DT.dominates(sc, cc) ? sc : DT.dominates(cc, sc) ? cc : nullptr;
      if (!first) continue;
      IRBuilder<> B(first);
      auto *v2 = FixedVectorType::get(B.getFloatTy(), 2);
      Value *both = B.CreateCall(X.decl("__mm_sincos_p", v2, {B.getFloatTy()}, true), {first->getArgOperand(0)});
      Value *sv = B.CreateExtractElement(both, uint64_t(0)), *cv = B.CreateExtractElement(both, uint64_t(1));
      sc->replaceAllUsesWith(sv); cc->replaceAllUsesWith(cv);
      sc->eraseFromParent(); cc->eraseFromParent();
      used.insert(cc);
      break;
    }
}

static void linkCurveLib(Ctx &X) {
  Module &M = X.M;
  Function *d = M.getFunction("__nvg_curve");
  if (!d || !d->isDeclaration() || d->use_empty()) return;
  Expected<std::unique_ptr<Module>> lib = parseBitcodeFile(MemoryBufferRef(StringRef((const char *)kCurveBC, sizeof kCurveBC), "curve_rt"), X.C);
  if (!lib) fail("legalization", "curve bitcode: " + toString(lib.takeError()));
  Module &L = **lib;
  L.setDataLayout(M.getDataLayout()); L.setTargetTriple(M.getTargetTriple());
  for (Function &F : L) {
    for (const char *a : {"target-cpu", "target-features", "frame-pointer", "no-builtins", "stack-protector-buffer-size"}) F.removeFnAttr(a);
    F.removeFnAttr(Attribute::NoBuiltin);
  }
  if (Linker::linkModules(M, std::move(*lib), Linker::LinkOnlyNeeded)) fail("legalization", "curve: link failed");
  // inlined into its callers: NVIDIA's compiler gives no NVuc with this function left in the module
  Function *def = M.getFunction("__nvg_curve");
  SmallVector<CallInst *, 4> calls;
  for (User *u : def->users())
    if (auto *ci = dyn_cast<CallInst>(u)) calls.push_back(ci);
  for (CallInst *ci : calls) {
    InlineFunctionInfo ifi;
    if (!InlineFunction(*ci, ifi).isSuccess()) fail("legalization", "cannot inline __nvg_curve");
  }
  def->eraseFromParent();
}

static void linkMathLib(Ctx &X, Function *entry) {
  Module &M = X.M;
  fuseMathCalls(X, entry);
  std::string used;
  for (Function &F : M)
    if (F.isDeclaration() && F.getName().starts_with("__mm_") && !F.use_empty())
      used += (used.empty() ? "" : " ") + F.getName().drop_front(5).str() + "x" + std::to_string(F.getNumUses());
  if (used.empty()) return;
  X.notes.push_back("metal_math: " + used);
  // lazily (PA9, 19-dic): only the functions the link needs are read from the library's bitcode, not all of it for every
  // shader that calls one; kMetalMathBC is static, so the buffer outlives the module
  Expected<std::unique_ptr<Module>> lib =
      getLazyBitcodeModule(MemoryBufferRef(StringRef((const char *)kMetalMathBC, sizeof kMetalMathBC), "metal_math"), X.C);
  if (!lib) fail("legalization", "metal_math bitcode: " + toString(lib.takeError()));
  Module &L = **lib;
  if (GlobalVariable *u = L.getGlobalVariable("llvm.compiler.used")) u->eraseFromParent();
  L.setDataLayout(M.getDataLayout()); L.setTargetTriple(M.getTargetTriple());
  for (Function &F : L) {
    for (const char *a : {"target-cpu", "target-features", "frame-pointer", "no-builtins", "stack-protector-buffer-size"}) F.removeFnAttr(a);
    F.removeFnAttr(Attribute::NoBuiltin);
  }
  if (Linker::linkModules(M, std::move(*lib), Linker::LinkOnlyNeeded)) fail("legalization", "metal_math: link failed");
  // approximation hooks -> NVIDIA's intrinsics; mm_half -> fptrunc + fpext
  auto hook = [&](const char *n, const char *nv) {
    Function *f = M.getFunction(n);
    if (!f) return;
    FunctionCallee c = X.decl(nv, X.f32(), {X.f32()}, true);
    for (User *u : make_early_inc_range(f->users())) {
      auto *ci = cast<CallInst>(u);
      IRBuilder<> B(ci);
      ci->replaceAllUsesWith(B.CreateCall(c, {ci->getArgOperand(0)}));
      ci->eraseFromParent();
    }
    f->eraseFromParent();
  };
  hook("mm_rcp", "llvm.nvvm.rcp.approx.ftz.f32");
  hook("mm_rsq", "llvm.nvvm.rsqrt.approx.ftz.f32");
  hook("mm_ex2", "llvm.nvvm.ex2.approx.ftz.f32");
  hook("mm_lg2", "llvm.nvvm.lg2.approx.ftz.f32");
  if (Function *h = M.getFunction("mm_half"); h && h->isDeclaration()) {
    IRBuilder<> B(BasicBlock::Create(X.C, "", h));
    B.CreateRet(B.CreateFPExt(B.CreateFPTrunc(h->getArg(0), B.getHalfTy()), B.getFloatTy()));
    h->setLinkage(GlobalValue::InternalLinkage);
  }
  for (bool again = true; again;) {
    again = false;
    std::vector<CallInst *> calls;
    for (Instruction &I : instructions(entry))
      if (auto *ci = dyn_cast<CallInst>(&I)) if (Function *f = ci->getCalledFunction(); f && !f->isDeclaration()) calls.push_back(ci);
    // inlining splits the call's block and moves what follows the call into the new block: in program order, n calls
    // in one block move O(n^2) instructions (a large ML kernel: 8000 library calls, 8 s). Past 1024 calls the last is
    // inlined first, so each split moves only the few instructions up to the next call; below, the order (and so the
    // names of the copies, and the bitcode of every validated shader) stays as it was
    if (calls.size() > 1024) std::reverse(calls.begin(), calls.end());
    for (CallInst *ci : calls) {
      InlineFunctionInfo ifi;
      if (!InlineFunction(*ci, ifi).isSuccess()) fail("legalization", "cannot inline " + ci->getCalledFunction()->getName());
      again = true;
    }
  }
  for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration()) F.dropAllReferences();
  for (Function &F : make_early_inc_range(M)) if (&F != entry && !F.isDeclaration()) F.eraseFromParent();
  expandForNvvm(entry);
  for (Function &F : make_early_inc_range(M))
    if (F.isDeclaration() && F.use_empty() && (F.getName().starts_with("__mm_") || F.getName().starts_with("llvm.is.fpclass") || F.getName().starts_with("llvm.fshl")))
      F.eraseFromParent();
}

// float -> half: NVIDIA's NVVM optimizer folds fpext(fptrunc float to half) back to the float (MetalTest's
// half_conversion_math got -299.852753 for half(-299.852753) on the RTX 5050, window n8). The driver's own bitcode for
// the same SPIR-V converts with llvm.nvvm.cvt.f16.f32(i32 4, x) (n7g halfOracle), which keeps the rounding: use it.
static void cvtHalf(Ctx &X, Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *t = dyn_cast<FPTruncInst>(&I);
    if (!t || !t->getType()->getScalarType()->isHalfTy() || !t->getSrcTy()->getScalarType()->isFloatTy()) continue;
    IRBuilder<> B(t);
    auto f = X.decl("llvm.nvvm.cvt.f16.f32", B.getHalfTy(), {B.getInt32Ty(), B.getFloatTy()}, true);
    Value *v = t->getOperand(0), *r;
    if (auto *vt = dyn_cast<FixedVectorType>(v->getType())) {
      r = UndefValue::get(t->getType());
      for (unsigned i = 0; i < vt->getNumElements(); ++i)
        r = B.CreateInsertElement(r, B.CreateCall(f, {B.getInt32(4), B.CreateExtractElement(v, i)}), i);
    } else {
      r = B.CreateCall(f, {B.getInt32(4), v});
    }
    t->replaceAllUsesWith(r);
    t->eraseFromParent();
  }
}

// llvm.vector.reduce.* (integer) -> a left-to-right chain of extractelement + the scalar operation. NVIDIA's NVVM reader
// accepts the intrinsic, but its optimizer crashed (gpucomp+0x376ebf3 in r620) on MetalTest's geometry vertex shader,
// whose any() over a float3 test became llvm.vector.reduce.or.v3i1; with the same reduction written as scalar ors the
// shader compiles. NVIDIA's own SPIR-V path never hands it the intrinsic (OpAny/OpAll arrive as scalar code).
static void scalarizeReductions(Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *ii = dyn_cast<IntrinsicInst>(&I);
    if (!ii) continue;
    Instruction::BinaryOps op; int cmp = -1;
    switch (ii->getIntrinsicID()) {
    case Intrinsic::vector_reduce_or: op = Instruction::Or; break;
    case Intrinsic::vector_reduce_and: op = Instruction::And; break;
    case Intrinsic::vector_reduce_xor: op = Instruction::Xor; break;
    case Intrinsic::vector_reduce_add: op = Instruction::Add; break;
    case Intrinsic::vector_reduce_mul: op = Instruction::Mul; break;
    case Intrinsic::vector_reduce_smax: op = Instruction::Or; cmp = CmpInst::ICMP_SGT; break;
    case Intrinsic::vector_reduce_smin: op = Instruction::Or; cmp = CmpInst::ICMP_SLT; break;
    case Intrinsic::vector_reduce_umax: op = Instruction::Or; cmp = CmpInst::ICMP_UGT; break;
    case Intrinsic::vector_reduce_umin: op = Instruction::Or; cmp = CmpInst::ICMP_ULT; break;
    default: continue;
    }
    Value *v = ii->getArgOperand(0);
    auto *vt = dyn_cast<FixedVectorType>(v->getType());
    if (!vt) fail("intrinsic", "a vector reduction over a scalable vector");
    IRBuilder<> B(ii);
    Value *acc = B.CreateExtractElement(v, B.getInt64(0));
    for (unsigned k = 1; k < vt->getNumElements(); ++k) {
      Value *e = B.CreateExtractElement(v, B.getInt64(k));
      acc = cmp < 0 ? B.CreateBinOp(op, acc, e) : B.CreateSelect(B.CreateICmp((CmpInst::Predicate)cmp, acc, e), acc, e);
    }
    ii->replaceAllUsesWith(acc);
    ii->eraseFromParent();
  }
}

// NVIDIA's NVVM optimizer (opt level >= 1, gpucomp+0x1765059 in r620) dereferences a null use list when a scalar load or
// store addresses an aggregate alloca directly: with opaque pointers LLVM folds the zero GEP that typed-pointer IR always
// had (`getelementptr [4 x float], ptr %a, 0, 0`). Measured on the corpus (agg_ops, nvconv{3,4,5}_{s,t,k}) and reduced to
// `%a = alloca [4 x float]` + `store float 0.0, ptr %a`; the same store through a GEP compiles. So every scalar access to
// the start of an aggregate alloca goes through an explicit inbounds GEP down to the first scalar member (same address).
static void gepAggregateAllocas(Function *F) {
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *A = dyn_cast<AllocaInst>(&I);
    if (!A || !A->getAllocatedType()->isAggregateType()) continue;
    Value *leaf = nullptr;
    for (Use &U : make_early_inc_range(A->uses())) {
      auto *ld = dyn_cast<LoadInst>(U.getUser());
      auto *st = dyn_cast<StoreInst>(U.getUser());
      auto *rmw = dyn_cast<AtomicRMWInst>(U.getUser());
      auto *cx = dyn_cast<AtomicCmpXchgInst>(U.getUser());
      Type *acc = ld ? ld->getType() : st && U.getOperandNo() == StoreInst::getPointerOperandIndex() ? st->getValueOperand()->getType()
                : rmw ? rmw->getValOperand()->getType() : cx ? cx->getNewValOperand()->getType() : nullptr;
      if (!acc || acc->isAggregateType()) continue;
      if (!leaf) {
        IRBuilder<> B(A->getNextNode());
        std::vector<Value *> idx{B.getInt32(0)};
        for (Type *t = A->getAllocatedType(); t->isAggregateType();) {
          idx.push_back(B.getInt32(0));
          t = isa<StructType>(t) ? cast<StructType>(t)->getElementType(0) : t->isArrayTy() ? t->getArrayElementType() : nullptr;
          if (!t) break;
        }
        leaf = B.CreateInBoundsGEP(A->getAllocatedType(), A, idx, A->getName() + ".first");
      }
      U.set(leaf);
    }
  }
}

// agg with v written at byte offset off (a static initializer storing one field of a struct global); NULL when v does
// not land on one element exactly
static Constant *insertAt(Constant *agg, uint64_t off, Constant *v, const DataLayout &DL) {
  Type *t = agg->getType();
  if (t == v->getType()) return off == 0 ? v : nullptr;
  SmallVector<Constant *, 16> el; uint64_t at = 0; unsigned i = 0;
  if (auto *st = dyn_cast<StructType>(t)) {
    const StructLayout *sl = DL.getStructLayout(st);
    if (off >= sl->getSizeInBytes()) return nullptr;
    i = sl->getElementContainingOffset(off); at = sl->getElementOffset(i);
  } else if (isa<ArrayType>(t) || isa<FixedVectorType>(t)) {
    Type *e = isa<ArrayType>(t) ? t->getArrayElementType() : cast<FixedVectorType>(t)->getElementType();
    uint64_t es = DL.getTypeAllocSize(e);
    if (!es) return nullptr;
    i = (unsigned)(off / es); at = (uint64_t)i * es;
  } else return nullptr;
  unsigned n = isa<StructType>(t) ? t->getStructNumElements() : isa<ArrayType>(t) ? (unsigned)t->getArrayNumElements() : cast<FixedVectorType>(t)->getNumElements();
  if (i >= n) return nullptr;
  for (unsigned k = 0; k < n; ++k) el.push_back(agg->getAggregateElement(k));
  Constant *ne = insertAt(el[i], off - at, v, DL);
  if (!ne) return nullptr;
  el[i] = ne;
  if (auto *st = dyn_cast<StructType>(t)) return ConstantStruct::get(st, el);
  if (auto *at2 = dyn_cast<ArrayType>(t)) return ConstantArray::get(at2, el);
  return ConstantVector::get(el);
}

// move the uses of an as2 pointer to a private (as0) one, retyping the pointer arithmetic that follows it
static void retarget(Value *old, Value *nw) {
  auto *p0 = nw->getType();
  // the pointer arithmetic that follows, transitively (a select of two GEPs of two tables, a phi of a GEP of a GEP):
  // retyping only the direct users left a select in as2 over as0 operands, which normalizeAddressSpaces then made as1
  // ("Select values must have same type", No Man's Sky's BC1 kernel, 17-dic)
  std::vector<Instruction *> work, joins;
  std::set<Instruction *> done;
  for (Use &U : make_early_inc_range(old->uses())) {
    auto *I = dyn_cast<Instruction>(U.getUser());
    if (!I) {
      std::string u; raw_string_ostream os(u); U.getUser()->print(os);
      fail("legalization", "constant data " + old->getName() + " used by a constant expression: " + StringRef(u).trim().substr(0, 160));
    }
    U.set(nw);
    work.push_back(I);
  }
  while (!work.empty()) {
    Instruction *I = work.back(); work.pop_back();
    if (!(isa<GetElementPtrInst>(I) || isa<CastInst>(I) || isa<PHINode>(I) || isa<SelectInst>(I)) || !I->getType()->isPointerTy() ||
        I->getType()->getPointerAddressSpace() != 2 || !done.insert(I).second) continue;
    I->mutateType(p0);
    if (isa<PHINode>(I) || isa<SelectInst>(I)) joins.push_back(I);
    for (User *u : I->users()) if (auto *J = dyn_cast<Instruction>(u)) work.push_back(J);
  }
  // a join of a private table and a real as2 pointer (a buffer): the other one goes generic too, by a cast
  for (Instruction *I : joins)
    for (Use &U : I->operands()) {
      Value *v = U.get();
      if (!v->getType()->isPointerTy() || v->getType()->getPointerAddressSpace() == p0->getPointerAddressSpace()) continue;
      Instruction *at = isa<PHINode>(I) ? cast<PHINode>(I)->getIncomingBlock(U)->getTerminator() : I;
      U.set(new AddrSpaceCastInst(v, p0, "", at->getIterator()));
    }
}

// the [[payload]] argument (addrspace 6, a cast of the addrspace(3) payload global): its uses take the global itself,
// and the pointer arithmetic, phis and selects that follow are retyped to addrspace(3), where the threadgroup word
// lowering (lowerWordAccess) takes them
static void retypePayload(GlobalVariable *g) {
  convertUsersOfConstantsToInstructions({g});
  auto *p3 = g->getType();
  std::vector<Instruction *> casts;
  for (User *u : g->users()) if (auto *ac = dyn_cast<AddrSpaceCastInst>(u)) casts.push_back(ac);
  std::set<Instruction *> done;
  for (Instruction *ac : casts) {
    std::vector<Instruction *> work{ac};
    while (!work.empty()) {
      Instruction *I = work.back(); work.pop_back();
      for (User *u : I->users())
        if (auto *J = dyn_cast<Instruction>(u); J && (isa<GetElementPtrInst>(J) || isa<PHINode>(J) || isa<SelectInst>(J)) &&
                                                J->getType()->isPointerTy() && J->getType()->getPointerAddressSpace() != 3 && done.insert(J).second) {
          J->mutateType(p3); work.push_back(J);
        }
    }
    for (Use &U : make_early_inc_range(ac->uses())) U.set(g);
    ac->eraseFromParent();
  }
}

// as2 (Metal constant) values become as1 (global): NVVM has no as2; constant buffers are read through LDG
static void normalizeAddressSpaces(Ctx &X, Function *F) {
  auto *p1 = PointerType::get(X.C, 1);
  std::vector<Instruction *> fix;
  for (Instruction &I : instructions(F)) {
    for (Use &U : I.operands()) {
      Value *v = U.get();
      if (auto *pt = dyn_cast<PointerType>(v->getType()))
        if (pt->getAddressSpace() == 2 && isa<Constant>(v)) {
          auto *c = cast<Constant>(v);
          if (c->isNullValue()) U.set(ConstantPointerNull::get(p1));
          else if (isa<UndefValue>(c)) U.set(UndefValue::get(p1));
          else fail("legalization", "a constant pointer into the constant address space");
        }
    }
    if (auto *pt = dyn_cast<PointerType>(I.getType()); pt && pt->getAddressSpace() == 2) I.mutateType(p1);
    if (auto *ci = dyn_cast<CallInst>(&I))
      if (Function *g = ci->getCalledFunction(); g && g->isIntrinsic()) fix.push_back(ci);
  }
  // casts that the retyping made no-ops (a storage buffer's addrspace(1) base cast to the constant space)
  std::vector<Instruction *> noop;
  for (Instruction &I : instructions(F))
    if (auto *ac = dyn_cast<AddrSpaceCastInst>(&I); ac && ac->getSrcTy() == ac->getDestTy()) noop.push_back(ac);
  for (Instruction *I : noop) { I->replaceAllUsesWith(I->getOperand(0)); I->eraseFromParent(); }
  // overloaded intrinsics (memcpy/memset/lifetime ...) whose pointer operands changed space: re-declare
  for (Instruction *I : fix) {
    auto *ci = cast<CallInst>(I); Function *g = ci->getCalledFunction();
    SmallVector<Type *, 4> tys;
    if (!Intrinsic::getIntrinsicSignature(g, tys)) continue;
    bool changed = false;
    SmallVector<Type *, 4> nt;
    for (Type *t : tys) { if (auto *pt = dyn_cast<PointerType>(t); pt && pt->getAddressSpace() == 2) { nt.push_back(p1); changed = true; } else nt.push_back(t); }
    // the operand types already changed: derive the overload from the operands instead
    if (!changed) {
      bool opChanged = false;
      for (Value *a : ci->args()) if (auto *pt = dyn_cast<PointerType>(a->getType()); pt && pt->getAddressSpace() == 1) opChanged = true;
      if (!opChanged) continue;
    }
    Intrinsic::ID id = g->getIntrinsicID();
    if (id == Intrinsic::memcpy || id == Intrinsic::memmove) nt = {ci->getArgOperand(0)->getType(), ci->getArgOperand(1)->getType(), ci->getArgOperand(2)->getType()};
    else if (id == Intrinsic::memset) nt = {ci->getArgOperand(0)->getType(), ci->getArgOperand(2)->getType()};
    else if (id == Intrinsic::lifetime_start || id == Intrinsic::lifetime_end) nt = {ci->getArgOperand(1)->getType()};
    else continue;
    ci->setCalledFunction(Intrinsic::getOrInsertDeclaration(&X.M, id, nt));
  }
}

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
// roots: pointer values that point at byte 0 of a block (the storage-buffer base GEPs, the original threadgroup
// globals); every pointer derived from them through GEP/phi/select is tracked
static void lowerWordAccess(Ctx &X, Function *F, const std::map<Value *, WordBlock> &roots) {
  if (roots.empty()) return;
  const DataLayout &DL = F->getParent()->getDataLayout();
  IRBuilder<> &B = X.B;
  Type *i32 = B.getInt32Ty();
  std::map<Value *, const WordBlock *> buf;  // tracked pointer -> its block
  std::map<Value *, Value *> off;            // tracked pointer -> i32 byte offset into its block
  std::vector<Value *> work;
  std::vector<ICmpInst *> cmps;              // comparisons of tracked pointers
  for (auto &kv : roots) { buf[kv.first] = &kv.second; off[kv.first] = B.getInt32(0); work.push_back(kv.first); }
  auto bad = [](Instruction *I, const Twine &why) {
    std::string t; raw_string_ostream os(t); I->print(os);
    fail("resource", "storage-buffer or threadgroup pointer " + why + ": " + StringRef(os.str()).trim().substr(0, 160));
  };
  while (!work.empty()) {
    Value *p = work.back(); work.pop_back();
    for (User *u : p->users()) {
      auto *I = dyn_cast<Instruction>(u);
      if (!I) fail("resource", "storage-buffer or threadgroup pointer used by a constant");
      if (I->getFunction() != F) bad(I, "used outside the entry point");
      bool ptrResult = isa<GetElementPtrInst>(I) || isa<PHINode>(I) || isa<SelectInst>(I);
      if (auto *sel = dyn_cast<SelectInst>(I); sel && sel->getCondition() == p) bad(I, "used as a condition");
      if (auto *g = dyn_cast<GetElementPtrInst>(I); g && g->getPointerOperand() != p) bad(I, "used as a GEP index");
      if (ptrResult) {
        auto it = buf.find(I);
        if (it != buf.end()) { if (it->second != buf[p]) bad(I, "mixes two blocks"); continue; }
        buf[I] = buf[p]; work.push_back(I);
      } else if (auto *ld = dyn_cast<LoadInst>(I)) {
        if (ld->isAtomic() && buf[p]->as != 3) bad(I, "with an atomic load");
      } else if (auto *st = dyn_cast<StoreInst>(I)) {
        if (st->getValueOperand() == p) bad(I, "stored to memory");
        if (st->isAtomic() && buf[p]->as != 3) bad(I, "with an atomic store");
      } else if (auto *rmw = dyn_cast<AtomicRMWInst>(I); rmw && buf[p]->as == 3) {
        // threadgroup atomics on an aligned word (see below); an op without a measured form is refused where it is lowered
        if (rmw->getValOperand() == p) bad(I, "stored to memory");
      } else if (auto *cx = dyn_cast<AtomicCmpXchgInst>(I); cx && buf[p]->as == 3) {
        if (cx->getNewValOperand() == p || cx->getCompareOperand() == p) bad(I, "stored to memory");
      } else if (auto *cmp = dyn_cast<ICmpInst>(I)) {
        // a comparison of two pointers (a select of pointers compared with another, Apple's compiler keeps these):
        // their offsets, once every operand is known (below)
        if (std::find(cmps.begin(), cmps.end(), cmp) == cmps.end()) cmps.push_back(cmp);
      } else bad(I, "used by an unsupported instruction");
    }
  }
  // every incoming value of a tracked phi/select must itself be tracked (one buffer)
  for (auto &kv : buf) {
    if (auto *phi = dyn_cast<PHINode>(kv.first)) {
      for (Value *v : phi->incoming_values()) if (!buf.count(v) || buf[v] != kv.second) bad(phi, "merged with another pointer");
    } else if (auto *sel = dyn_cast<SelectInst>(kv.first)) {
      for (Value *v : {sel->getTrueValue(), sel->getFalseValue()}) if (!buf.count(v) || buf[v] != kv.second) bad(sel, "selected with another pointer");
    }
  }
  // byte offsets: phis first (empty), then GEPs/selects in reverse post-order, then the phis' incoming offsets
  for (auto &kv : buf)
    if (auto *phi = dyn_cast<PHINode>(kv.first)) {
      B.SetInsertPoint(phi);
      off[phi] = B.CreatePHI(i32, phi->getNumIncomingValues(), phi->getName() + ".off");
    }
  ReversePostOrderTraversal<Function *> rpo(F);
  for (BasicBlock *BB : rpo)
    for (Instruction &I : *BB) {
      if (!buf.count(&I) || isa<PHINode>(&I) || roots.count(&I)) continue;
      B.SetInsertPoint(&I);
      if (auto *g = dyn_cast<GetElementPtrInst>(&I)) {
        Value *base = off.at(g->getPointerOperand());
        Value *d = B.CreateTrunc(emitGEPOffset(&B, DL, g), i32);
        off[g] = B.CreateAdd(base, d, g->getName() + ".off");
      } else if (auto *sel = dyn_cast<SelectInst>(&I)) {
        off[sel] = B.CreateSelect(sel->getCondition(), off.at(sel->getTrueValue()), off.at(sel->getFalseValue()), sel->getName() + ".off");
      }
    }
  for (auto &kv : buf)
    if (auto *phi = dyn_cast<PHINode>(kv.first))
      for (unsigned i = 0; i < phi->getNumIncomingValues(); ++i)
        cast<PHINode>(off[phi])->addIncoming(off.at(phi->getIncomingValue(i)), phi->getIncomingBlock(i));
  // pointer comparisons: in one block, the same comparison of the byte offsets (pointer predicates are unsigned, and
  // so are offsets into one block); two distinct blocks, or a block and null, are different objects
  for (ICmpInst *cmp : cmps) {
    Value *l = cmp->getOperand(0), *r = cmp->getOperand(1), *v = nullptr;
    bool lt = buf.count(l), rt = buf.count(r);
    B.SetInsertPoint(cmp);
    if (lt && rt && buf[l] == buf[r]) v = B.CreateICmp(cmp->getPredicate(), off.at(l), off.at(r));
    else if (cmp->isEquality() && ((lt && rt) || (lt && isa<ConstantPointerNull>(r)) || (rt && isa<ConstantPointerNull>(l))))
      v = B.getInt1(cmp->getPredicate() == ICmpInst::ICMP_NE);
    else bad(cmp, "compared with a pointer outside its block");
    if (auto *vt = dyn_cast<VectorType>(cmp->getType())) v = B.CreateVectorSplat(vt->getElementCount(), v);
    cmp->replaceAllUsesWith(v); cmp->eraseFromParent();
  }
  // the typed accesses, in the forms NVIDIA's own lowering emits (seen in its GLSL/SPIR-V GLVCs):
  //   storage buffer: accesschain._p1_i._p1.<S>.3_i(@b, %S undef, 0, 0, i), load_i_p1_i, store_p1_i_i
  //   threadgroup:    accesschain._p3_i._p3._a<N>_i.2_i(@g, [N x i32] undef, 0, i), load_i_p3_i, store_p3_i_i
  auto word = [&](const WordBlock *w, Value *idx) -> Value * {
    GlobalVariable *g = w->g; Type *T = g->getValueType();
    if (w->as == 1) {
      auto *st = cast<StructType>(T);
      auto f = X.decl("nv.glv.accesschain._p1_i._p1." + st->getName().str() + ".3_i", g->getType(), {g->getType(), st, i32, i32, i32});
      return B.CreateCall(f, {g, UndefValue::get(st), B.getInt32(0), B.getInt32(0), w->half ? B.CreateShl(idx, 1) : idx});
    }
    std::string n = "nv.glv.accesschain._p3_i._p3._a" + std::to_string(cast<ArrayType>(T)->getNumElements()) + "_i.2_i";
    auto f = X.decl(n, g->getType(), {g->getType(), T, i32, i32});
    return B.CreateCall(f, {g, UndefValue::get(T), B.getInt32(0), idx});
  };
  auto loadWord = [&](const WordBlock *w, Value *idx) -> Value * {
    Value *p = word(w, idx);
    auto f = X.decl("nv.glv.load_i_p" + std::to_string(w->as) + "_i", i32, {p->getType(), i32, i32, i32, i32, i32});
    return B.CreateCall(f, {p, B.getInt32(0), B.getInt32(0x7fffffff), B.getInt32(0), B.getInt32(0), UndefValue::get(i32)});
  };
  auto storeWord = [&](const WordBlock *w, Value *idx, Value *v) {
    Value *p = word(w, idx);
    auto f = X.decl("nv.glv.store_p" + std::to_string(w->as) + "_i_i", B.getVoidTy(), {p->getType(), i32, i32, i32, i32, i32, i32});
    B.CreateCall(f, {p, v, B.getInt32(0), B.getInt32(0x7fffffff), B.getInt32(0), B.getInt32(0), UndefValue::get(i32)});
  };
  // an aligned halfword store (MetalTest's tessFactors: half tessellation factors) in the form NVIDIA's own lowering
  // gives 16-bit storage (n7 capture 078, the same shader through SPIR-V): an access chain to a half element, then
  //   store_p1_h_h_i(ptr, half v, 2, INT_MAX, 2, 0, undef)
  // The compiler places an element by the stride of the global's own type, not by the type operand of the chain (a
  // { [0 x half] } operand on the { [0 x i32] } block stored at 4 bytes per index), so a block with a halfword store
  // is retyped { [0 x half] } below and its word chains index 2 * word: same bytes, same 32-bit accesses.
  auto storeHalf = [&](const WordBlock *w, Value *hidx, Value *v) {
    GlobalVariable *g = w->g; auto *st = cast<StructType>(g->getValueType()); Type *h = B.getHalfTy();
    auto f = X.decl("nv.glv.accesschain._p1_h._p1." + st->getName().str() + ".3_i", g->getType(), {g->getType(), st, i32, i32, i32});
    Value *p = B.CreateCall(f, {g, UndefValue::get(st), B.getInt32(0), B.getInt32(0), hidx});
    Value *hv = v->getType()->isHalfTy() ? v : B.CreateBitCast(v->getType()->isIntegerTy(16) ? v : B.CreateBitCast(v, B.getInt16Ty()), h);
    auto fs = X.decl("nv.glv.store_p1_h_h_i", B.getVoidTy(), {p->getType(), h, i32, i32, i32, i32, i32});
    B.CreateCall(fs, {p, hv, B.getInt32(2), B.getInt32(0x7fffffff), B.getInt32(2), B.getInt32(0), UndefValue::get(i32)});
  };
  auto wordsType = [&](Type *t, Instruction *I) -> unsigned {
    if (t->isPointerTy() || t->isAggregateType() || (t->isVectorTy() && t->getScalarType()->isPointerTy())) bad(I, "loads or stores a pointer or aggregate");
    uint64_t n = DL.getTypeStoreSize(t);
    if (DL.getTypeSizeInBits(t) != n * 8) bad(I, "accesses a type with padding bits");
    return (unsigned)n;
  };
  auto fromWords = [&](std::vector<Value *> &w, Type *t) -> Value * {
    if (w.size() == 1) return t == i32 ? w[0] : B.CreateBitCast(w[0], t);
    Value *v = UndefValue::get(FixedVectorType::get(i32, w.size()));
    for (unsigned k = 0; k < w.size(); ++k) v = B.CreateInsertElement(v, w[k], k);
    return B.CreateBitCast(v, t);
  };
  // in program order (not the pointer-keyed map's), so that the output is the same on every run
  std::vector<Instruction *> mem;
  for (Instruction &I : instructions(F))
    if ((isa<LoadInst>(&I) && buf.count(cast<LoadInst>(&I)->getPointerOperand())) ||
        (isa<StoreInst>(&I) && buf.count(cast<StoreInst>(&I)->getPointerOperand())))
      mem.push_back(&I);
  // storage buffers with a halfword store: retype the block { [0 x half] } (see storeHalf)
  for (Instruction *I : mem) {
    auto *st = dyn_cast<StoreInst>(I);
    if (!st) continue;
    const WordBlock *w = buf[st->getPointerOperand()];
    if (DL.getTypeStoreSize(st->getValueOperand()->getType()) != 2 || st->getAlign().value() < 2 || w->half) continue;
    if (w->as != 1) continue;   // threadgroup: retyped to 16/8-bit units below
    GlobalVariable *old = w->g;
    auto *ht = StructType::create(X.C, {ArrayType::get(B.getHalfTy(), 0)}, cast<StructType>(old->getValueType())->getName().str() + "H");
    auto *ng = new GlobalVariable(*F->getParent(), ht, false, old->getLinkage(), UndefValue::get(ht), "", old, GlobalValue::NotThreadLocal, 1);
    ng->takeName(old); ng->setAlignment(old->getAlign());
    old->replaceAllUsesWith(ng);
    for (auto &kv : X.ssboG) if (kv.second == old) kv.second = ng;
    for (Res &r : X.res) if (r.glob == ng->getName()) r.comp = "f16";  // records: half elements, stride 2
    old->eraseFromParent();
    for (auto &kv : buf) if (kv.second->g == old) { kv.second->g = ng; kv.second->half = true; }
  }
  // threadgroup blocks with a store narrower than an aligned word (Metal threadgroup half/short/char data): NVIDIA's own
  // lowering of shared float16_t / uint16_t / uint8_t arrays (its GLSL GLVC, 2026-12-04) types them [N x half|i16|i8]
  // and reaches them by accesschain._p3_i8._p3._a<N>_i8.2_i + load_i8_p3_i / store_p3_i8_i (i16 likewise), and the
  // compiler strides a chain by the global's own element type: so such a block is retyped to the smallest unit any of
  // its accesses needs (the least of size and alignment) and every access becomes whole units of it: STS.U8/U16,
  // never a read-modify-write of a word another thread may be writing.
  std::map<const WordBlock *, unsigned> unit;
  auto accType = [](Instruction *I) { return isa<LoadInst>(I) ? I->getType() : cast<StoreInst>(I)->getValueOperand()->getType(); };
  auto accPtr = [](Instruction *I) { return isa<LoadInst>(I) ? cast<LoadInst>(I)->getPointerOperand() : cast<StoreInst>(I)->getPointerOperand(); };
  auto accAlign = [](Instruction *I) { return isa<LoadInst>(I) ? cast<LoadInst>(I)->getAlign().value() : cast<StoreInst>(I)->getAlign().value(); };
  auto unitOf = [&](Instruction *I) -> unsigned {
    uint64_t m = std::min<uint64_t>(DL.getTypeStoreSize(accType(I)), accAlign(I));
    return m >= 4 ? 4 : m >= 2 ? 2 : 1;
  };
  for (Instruction *I : mem)
    if (isa<StoreInst>(I) && buf[accPtr(I)]->as == 3 && unitOf(I) < 4) unit[buf[accPtr(I)]] = 4;
  for (Instruction *I : mem)
    if (auto it = unit.find(buf[accPtr(I)]); it != unit.end()) it->second = std::min(it->second, unitOf(I));
  for (auto &[w, u] : unit) {
    GlobalVariable *old = w->g;
    uint64_t bytes = DL.getTypeAllocSize(old->getValueType());
    auto *at = ArrayType::get(B.getIntNTy(8 * u), bytes / u);
    auto *ng = new GlobalVariable(*F->getParent(), at, false, old->getLinkage(), UndefValue::get(at), "", old,
                                  GlobalValue::NotThreadLocal, 3);
    ng->takeName(old); ng->setAlignment(old->getAlign());
    old->replaceAllUsesWith(ng); old->eraseFromParent();
    w->g = ng; w->unit = u;
  }
  auto unitPtr = [&](const WordBlock *w, Value *idx) -> Value * {
    GlobalVariable *g = w->g; auto *T = cast<ArrayType>(g->getValueType()); std::string e = "i" + std::to_string(8 * w->unit);
    auto f = X.decl("nv.glv.accesschain._p3_" + e + "._p3._a" + std::to_string(T->getNumElements()) + "_" + e + ".2_i", g->getType(),
                    {g->getType(), T, i32, i32});
    return B.CreateCall(f, {g, UndefValue::get(T), B.getInt32(0), idx});
  };
  // the accesses of a retyped threadgroup block, in units
  auto unitAccess = [&](Instruction *I, const WordBlock *w, Value *o) {
    Type *t = accType(I); unsigned n = wordsType(t, I), u = w->unit;
    if (n % u) bad(I, "accesses a size that is not whole units of its threadgroup block");
    Type *ut = B.getIntNTy(8 * u); std::string e = "i" + std::to_string(8 * u);
    Value *idx = u == 1 ? o : B.CreateLShr(o, 1);
    unsigned k = n / u;
    if (auto *ld = dyn_cast<LoadInst>(I)) {
      auto f = X.decl("nv.glv.load_" + e + "_p3_i", ut, {w->g->getType(), i32, i32, i32, i32, i32});
      std::vector<Value *> v;
      for (unsigned j = 0; j < k; ++j)
        v.push_back(B.CreateCall(f, {unitPtr(w, B.CreateAdd(idx, B.getInt32(j))), B.getInt32(0), B.getInt32(0x7fffffff),
                                     B.getInt32(0), B.getInt32(0), UndefValue::get(i32)}));
      Value *r = v[0];
      if (k > 1) { r = UndefValue::get(FixedVectorType::get(ut, k)); for (unsigned j = 0; j < k; ++j) r = B.CreateInsertElement(r, v[j], j); }
      r = B.CreateBitCast(r, t);
      ld->replaceAllUsesWith(r); ld->eraseFromParent();
    } else {
      auto *st = cast<StoreInst>(I);
      auto f = X.decl("nv.glv.store_p3_" + e + "_i", B.getVoidTy(), {w->g->getType(), ut, i32, i32, i32, i32, i32});
      Value *v = B.CreateBitCast(st->getValueOperand(), k > 1 ? (Type *)FixedVectorType::get(ut, k) : ut);
      for (unsigned j = 0; j < k; ++j)
        B.CreateCall(f, {unitPtr(w, B.CreateAdd(idx, B.getInt32(j))), k > 1 ? B.CreateExtractElement(v, j) : v, B.getInt32(0),
                         B.getInt32(0x7fffffff), B.getInt32(0), B.getInt32(0), UndefValue::get(i32)});
      st->eraseFromParent();
    }
  };
  // threadgroup atomics (Metal's atomic_uint / atomic_int in threadgroup memory): the form NVIDIA's own lowering gives a
  // GLSL atomic on shared (results/*/dialect/b_sh_atomic, and pb49 on 12-dic, K1 22:45: 52 shaders, buffer and shared give
  // the same words, a used and an ignored result give the same call): an access chain to the word and
  //   nv.glv.atomic_p3_i(ptr, value, (op << 16) | 1, undef)   -> the old value
  //   nv.glv.atomic_p3_i(ptr, new,   (14 << 16) | 1, compare) -> the old value                     (compare-and-swap)
  // op: xchg 0, add 1, and 3, or 5, xor 6, signed max 7, signed min 8, unsigned max 9, unsigned min 10, cas 14 (pb49).
  // Ops 2 and 4 were not seen and sub is an add of the negation; float and 64-bit forms are not measured for shared memory.
  // A relaxed atomic load or store of an aligned word is the word's plain load or store (a 32-bit shared access is
  // single-copy atomic). Only the forms measured are accepted.
  std::vector<AtomicRMWInst *> rmws;
  std::vector<AtomicCmpXchgInst *> cxs;
  for (Instruction &I : instructions(F)) {
    if (auto *r = dyn_cast<AtomicRMWInst>(&I); r && buf.count(r->getPointerOperand())) rmws.push_back(r);
    if (auto *c = dyn_cast<AtomicCmpXchgInst>(&I); c && buf.count(c->getPointerOperand())) cxs.push_back(c);
  }
  auto tgAtomic = [&](Instruction *r, Value *ptrOp, Value *v, unsigned op, Value *cmp) {
    const WordBlock *w = buf[ptrOp];
    B.SetInsertPoint(r);
    Value *pt = word(w, B.CreateLShr(off[ptrOp], 2));
    auto f = X.decl("nv.glv.atomic_p3_i", i32, {pt->getType(), i32, i32, i32});
    return B.CreateCall(f, {pt, v, B.getInt32(op << 16 | 1), cmp ? cmp : (Value *)UndefValue::get(i32)});
  };
  for (AtomicRMWInst *r : rmws) {
    const WordBlock *w = buf[r->getPointerOperand()];
    if (w->unit < 4) bad(r, "atomic on a threadgroup block that has sub-word accesses");
    if (!r->getType()->isIntegerTy(32) || r->getAlign().value() < 4) bad(r, "atomic that is not an aligned 32-bit integer");
    unsigned op;
    switch (r->getOperation()) {
      case AtomicRMWInst::Xchg: op = 0; break;
      case AtomicRMWInst::Add: case AtomicRMWInst::Sub: op = 1; break;
      case AtomicRMWInst::And: op = 3; break;
      case AtomicRMWInst::Or: op = 5; break;
      case AtomicRMWInst::Xor: op = 6; break;
      case AtomicRMWInst::Max: op = 7; break;
      case AtomicRMWInst::Min: op = 8; break;
      case AtomicRMWInst::UMax: op = 9; break;
      case AtomicRMWInst::UMin: op = 10; break;
      default: bad(r, "atomic op without a measured threadgroup form (add, sub, and, or, xor, xchg, min, max, cmpxchg on 32-bit integers)"); return;
    }
    B.SetInsertPoint(r);
    Value *v = r->getValOperand();
    if (r->getOperation() == AtomicRMWInst::Sub) v = B.CreateNeg(v);
    Value *old = tgAtomic(r, r->getPointerOperand(), v, op, nullptr);
    r->replaceAllUsesWith(old);
    r->eraseFromParent();
  }
  for (AtomicCmpXchgInst *c : cxs) {
    const WordBlock *w = buf[c->getPointerOperand()];
    if (w->unit < 4) bad(c, "atomic on a threadgroup block that has sub-word accesses");
    if (!c->getCompareOperand()->getType()->isIntegerTy(32) || c->getAlign().value() < 4) bad(c, "atomic that is not an aligned 32-bit integer");
    Value *old = tgAtomic(c, c->getPointerOperand(), c->getNewValOperand(), 14, c->getCompareOperand());
    Value *ok = B.CreateICmpEQ(old, c->getCompareOperand());
    Value *agg = B.CreateInsertValue(B.CreateInsertValue(UndefValue::get(c->getType()), old, 0), ok, 1);
    c->replaceAllUsesWith(agg);
    c->eraseFromParent();
  }
  for (Instruction *I : mem) {
    B.SetInsertPoint(I);
    if (const WordBlock *w = buf[accPtr(I)]; w->as == 3 && w->unit < 4) { unitAccess(I, w, off[accPtr(I)]); continue; }
    if (auto *ld = dyn_cast<LoadInst>(I)) {
      const WordBlock *g = buf[ld->getPointerOperand()]; Value *o = off[ld->getPointerOperand()];
      Type *t = ld->getType(); unsigned n = wordsType(t, I);
      Value *idx = B.CreateLShr(o, 2), *r;
      if (n < 4) {  // 1 or 2 bytes inside one word
        Value *w = loadWord(g, idx), *sh = B.CreateShl(B.CreateAnd(o, 3), 3);
        r = B.CreateTrunc(B.CreateLShr(w, sh), B.getIntNTy(n * 8));
        if (r->getType() != t) r = B.CreateBitCast(r, t);
      } else {
        if (n % 4) bad(I, "loads a size that is not a whole number of words");
        std::vector<Value *> w;
        bool aligned = ld->getAlign().value() >= 4;
        Value *sh = aligned ? nullptr : B.CreateShl(B.CreateAnd(o, 3), 3);
        Value *prev = aligned ? nullptr : loadWord(g, idx);
        for (unsigned k = 0; k < n / 4; ++k) {
          Value *ik = B.CreateAdd(idx, B.getInt32(k));
          if (aligned) { w.push_back(loadWord(g, ik)); continue; }
          Value *next = loadWord(g, B.CreateAdd(ik, B.getInt32(1)));
          w.push_back(B.CreateIntrinsic(Intrinsic::fshr, {i32}, {next, prev, sh}));  // bytes [o, o+4) of the pair
          prev = next;
        }
        r = fromWords(w, t);
      }
      ld->replaceAllUsesWith(r); ld->eraseFromParent();
    } else {
      auto *st = cast<StoreInst>(I);
      const WordBlock *g = buf[st->getPointerOperand()]; Value *o = off[st->getPointerOperand()];
      Value *v = st->getValueOperand(); unsigned n = wordsType(v->getType(), I);
      if (n == 2 && st->getAlign().value() >= 2) {  // one aligned halfword: the driver's 16-bit storage form
        storeHalf(g, B.CreateLShr(o, 1), v);
        st->eraseFromParent();
        continue;
      }
      if (n % 4 || st->getAlign().value() < 4) bad(I, "stores less than an aligned 32-bit word or halfword (needs 8-bit storage)");
      Value *idx = B.CreateLShr(o, 2);
      Value *wv = n == 4 ? (v->getType() == i32 ? v : B.CreateBitCast(v, i32)) : B.CreateBitCast(v, FixedVectorType::get(i32, n / 4));
      for (unsigned k = 0; k < n / 4; ++k)
        storeWord(g, B.CreateAdd(idx, B.getInt32(k)), n == 4 ? wv : B.CreateExtractElement(wv, k));
      st->eraseFromParent();
    }
  }
  // the pointer values are dead now (the roots that are globals are erased by the caller)
  std::vector<Instruction *> dead;
  for (auto &kv : buf) if (auto *I = dyn_cast<Instruction>(kv.first)) dead.push_back(I);
  for (Instruction *I : dead) I->replaceAllUsesWith(PoisonValue::get(I->getType()));
  for (Instruction *I : dead) I->eraseFromParent();
}

// ---- S3 graphics key twin (pb21-pb24) ----
// The driver takes a vertex binary's donated key only if it was made next to a fragment shader that reads, live, the
// very components this fragment reads. Which those are is read from an optimized clone of the module (the module that
// is written is not touched): each surviving llvm.nvvm.read.attribute call, and the components its users extract.
// elementwise: also follow lane-for-lane vector operations (the tessellation evaluation stage does its interpolation on whole
// control point vectors; a fragment shader's inputs are taken as before, where those operations count as reading everything)
static bool elementwiseCall(const CallInst *c) {
  switch (c->getIntrinsicID()) {
  case Intrinsic::fma: case Intrinsic::fmuladd: case Intrinsic::fabs: case Intrinsic::minnum: case Intrinsic::maxnum:
  case Intrinsic::minimum: case Intrinsic::maximum: case Intrinsic::copysign: case Intrinsic::sqrt: case Intrinsic::floor:
  case Intrinsic::ceil: case Intrinsic::trunc: case Intrinsic::rint: case Intrinsic::round: case Intrinsic::exp2:
  case Intrinsic::log2: case Intrinsic::sin: case Intrinsic::cos: case Intrinsic::pow: return true;
  default: return false;
  }
}
static unsigned usedComponents(Value *v, unsigned n, int depth = 0, bool elementwise = false) {
  unsigned m = 0, all = (1u << n) - 1;
  for (User *u : v->users()) {
    if (elementwise && depth < 12 && u->getType()->isVectorTy() && cast<FixedVectorType>(u->getType())->getNumElements() == n &&
        (isa<BinaryOperator>(u) || isa<UnaryOperator>(u) || isa<CastInst>(u) || isa<FCmpInst>(u) || isa<ICmpInst>(u) ||
         isa<SelectInst>(u) ||
         (isa<CallInst>(u) && elementwiseCall(cast<CallInst>(u))))) {
      if (cast<Instruction>(u)->use_empty()) continue;
      m |= usedComponents(u, n, depth + 1, true);
      continue;
    }
    if (auto *ie = dyn_cast<InsertElementInst>(u); ie && elementwise && depth < 12 && ie->getOperand(0) == v) {
      // float4(v.xy, a, b): the lane written over is not read from v (tf1, research/webgl/msl fix)
      if (ie->use_empty()) continue;
      unsigned sub = usedComponents(ie, n, depth + 1, true);
      if (auto *ci = dyn_cast<ConstantInt>(ie->getOperand(2))) sub &= ~(1u << ci->getZExtValue());
      m |= sub;
      continue;
    }
    if (auto *ee = dyn_cast<ExtractElementInst>(u)) {
      if (ee->use_empty()) continue;
      if (auto *ci = dyn_cast<ConstantInt>(ee->getIndexOperand())) m |= 1u << ci->getZExtValue(); else return all;
    } else if (auto *sv = dyn_cast<ShuffleVectorInst>(u)) {
      if (sv->use_empty()) continue;
      unsigned sub = depth < 8 ? usedComponents(sv, cast<FixedVectorType>(sv->getType())->getNumElements(), depth + 1, elementwise) : ~0u;
      ArrayRef<int> mask = sv->getShuffleMask();
      for (unsigned i = 0; i < mask.size(); ++i)
        if ((sub >> i & 1) && mask[i] >= 0) { if (sv->getOperand(0) == v && (unsigned)mask[i] < n) m |= 1u << mask[i];
                                             else if (sv->getOperand(1) == v && (unsigned)mask[i] >= n) m |= 1u << (mask[i] - n); }
    } else if (isa<CastInst>(u) && u->getType()->isVectorTy() && depth < 8) {
      m |= usedComponents(u, n, depth + 1, elementwise);
    } else if (!cast<Instruction>(u)->use_empty() || cast<Instruction>(u)->mayHaveSideEffects()) return all;
  }
  return m & all;
}
// outputMask: the pipeline's fragmentOutputMask (4 bits per render target, component c of target t at bit 4t + c; pb32:
// the color write mask of each attachment within its format's components). NVIDIA's compiler drops the writes it
// excludes and then whatever only fed them, and the vertex stage's dead outputs follow the inputs still read (pb32 c002:
// a red-green mask leaves the z and w of every varying dead), so the twin is computed the same way
static std::string fragmentTwin(Module &M, Function *entry, const std::map<unsigned, Ctx::FragIn> &fragIn, uint32_t outputMask,
                                air2nvvm_info *info = nullptr, bool dualSource = false) {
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
static std::string patchReads(Module &M, const std::map<unsigned, unsigned> &sizes, air2nvvm_info *info) {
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

// ---- GLVC writer (--glvc): the container NVIDIA's GLVDeserializeGLVC takes, written here instead of by
// tools/air2glvc.py + tools/dp_template.py apply, byte for byte what those two write (tools/check_glvc_writer.sh):
// the stage template lowered by NVIDIA's own compiler (templates/), the epi/glvlo fields of this module, the type
// records of its resources (tools/glvc_records.py), and dp/cgopts from the execution model's device template
// (interpose/dp-templates/model-<m>.yaml) with this shader's keys. The pipeline-state keys stay the template's: the
// pipeline puts its own in (metal/core nvg_glvc_with_state). No Python and no driver GLVC: what NVGMetal links.
namespace glvcw {
static const uint32_t FF = 0xffffffffu;
static const uint32_t USED = 0x400000, VAR = 0x100000, READONLY = 0x2000000;
static const uint32_t CLS_HANDLE = 0x1, CLS_UBO = 0x11, CLS_UBO_MEMBER = 0x201, CLS_SSBO = 0x18, CLS_SSBO_MEMBER = 0x208,
                      CLS_PUSH = 0x2010, CLS_PUSH_MEMBER = 0x2200, CLS_SHARED = 0x20000;
static const uint32_t TY_U32 = 0x19, TY_I64 = 0x21 /* u64, as glvc_records.TY_I64 */, TY_F16 = 0x25, TY_SAMPLER = 0x8b;
static const char *const kDims[] = {"1d", "2d", "3d", "cube", "rect", "2dms", "buffer", "1darray", "2darray", "cubearray", "2dmsarray"};
static const char *const kDepthDims[] = {"1d", "2d", "cube", "rect", "1darray", "2darray", "cubearray"};
typedef std::array<uint32_t, 66> Rec;

static uint32_t dimIndex(const std::string &d, const char *const *t, size_t n) {
  for (size_t i = 0; i < n; ++i) if (d == t[i]) return (uint32_t)i;
  fail("resource", "GLVC record: dimension " + d);
}
static uint32_t compBase(const std::string &c, uint32_t f, uint32_t i, uint32_t u) {
  if (c.empty() || c == "f") return f;
  if (c == "i") return i;
  if (c == "u") return u;
  fail("resource", "GLVC record: component type " + c);
}
static uint32_t textureType(const std::string &d, const std::string &c) { return compBase(c, 0xad, 0xb8, 0xc3) + dimIndex(d, kDims, 11); }
static uint32_t imageType(const std::string &d, const std::string &c) { return compBase(c, 0x8c, 0x97, 0xa2) + dimIndex(d, kDims, 11); }
static uint32_t depthType(const std::string &d) { return 0x6e + dimIndex(d, kDepthDims, 7); }

struct Records {
  std::vector<Rec> recs; std::vector<bool> bound;
  Rec blank() const {
    Rec w{}; for (int i : {14, 15, 17, 18, 19, 20, 24, 35, 36, 45, 51}) w[i] = FF;
    w[0] = (uint32_t)recs.size(); return w;
  }
  void add(const Rec &w, bool b) { recs.push_back(w); bound.push_back(b); }
  void u64Table(uint32_t set, uint32_t binding, uint32_t n) {
    Rec b = blank(); b[1] = 1; b[2] = VAR | USED | CLS_UBO; b[12] = binding; b[21] = set; b[22] = 8 * n; b[26] = 1; add(b, true);
    Rec m = blank(); m[1] = 2; m[2] = USED | CLS_UBO_MEMBER; m[12] = binding; m[21] = set; m[22] = 8 * n; m[26] = n; m[30] = n; m[19] = 0; add(m, false);
    Rec e = blank(); e[2] = USED | CLS_UBO_MEMBER; e[12] = binding; e[21] = set; e[22] = 8; e[23] = 8; e[34] = TY_I64; add(e, false);
  }
  void ssboWords(uint32_t set, uint32_t binding, bool readonly, bool half) {
    uint32_t ro = readonly ? READONLY : 0, size = half ? 2 : 4, ty = half ? TY_F16 : TY_U32;
    Rec b = blank(); b[1] = 1; b[2] = VAR | USED | ro | CLS_SSBO; b[12] = binding; b[21] = set; b[22] = size; b[26] = 1; add(b, true);
    Rec m = blank(); m[1] = 2; m[2] = USED | ro | 0x40 | CLS_SSBO_MEMBER; m[12] = binding; m[21] = set; m[22] = size; m[26] = 1; m[30] = 1; m[19] = 0; add(m, false);
    Rec e = blank(); e[2] = USED | ro | CLS_SSBO_MEMBER; e[12] = binding; e[21] = set; e[22] = size; e[23] = size; e[34] = ty; add(e, false);
  }
  void pushStruct(uint32_t n, uint32_t usedMask) {
    Rec b = blank(); b[1] = 1; b[2] = VAR | USED | CLS_PUSH; b[12] = 0; b[21] = FF; b[35] = 0; b[22] = 4 * n; b[26] = n; add(b, true);
    for (uint32_t i = 0; i < n; ++i) {
      Rec m = blank(); uint32_t mu = (!usedMask || (i < 32 && (usedMask >> i & 1))) ? USED : 0;
      m[2] = mu | CLS_PUSH_MEMBER; m[10] = i; m[13] = 4 * i; m[19] = 4 * i; m[21] = FF; m[22] = 4; m[23] = 4; m[26] = 1; m[34] = TY_U32; m[35] = 0;
      add(m, false);
    }
  }
  // task: the ICD's records of a task stage's shared block (ronda 55, otasksh: GLSL shared vec4[4] under the object
  // layout) add the array's stride (w31) and the element's placement class 4 (w26: the task's ISBE storage, after the
  // payload; the compiler places it, [0x80] there). Without them NVIDIA's compiler drops the block's stores and loads
  // (ronda 54's mesh-object-tg drew nothing)
  void sharedArray(uint32_t count, uint32_t elemTy, uint32_t elemSize, bool task = false) {
    Rec a = blank(); a[1] = 2; a[2] = VAR | USED | CLS_SHARED; a[12] = FF; a[21] = FF; a[22] = elemSize * count; a[26] = count; a[30] = count;
    if (task) a[31] = elemSize;
    add(a, true);
    Rec e = blank(); e[2] = USED | CLS_SHARED; e[12] = FF; e[21] = FF; e[22] = elemSize; e[23] = elemSize; e[34] = elemTy;
    if (task) e[26] = 4;
    add(e, false);
  }
  // a task payload (object/mesh [[payload]]): NVIDIA's records of a uint[N] taskPayloadSharedEXT (pb37, CPU lowerings
  // of task and mesh): the threadgroup array's two records with class 0 and word 3 = 0x80 (the payload storage). The
  // element carries the placement the ICD gives a payload member after Lower (pb35's ICD GLVCs, task and mesh: w26 = 5,
  // w29 = 0x20 + its offset; the task header holds 0x00-0x1f): the array at 0x20. Without it the compiler drops the
  // payload stores (CPU compile of the oracle's own GLVC); with it the array's words go to ISBEWR [0x20 + 4i], the
  // driver's own SASS for pb35's struct payload.
  void payloadArray(uint32_t count, uint32_t elemTy, uint32_t elemSize) {
    Rec a = blank(); a[1] = 2; a[2] = VAR | USED; a[3] = 0x80; a[12] = FF; a[21] = FF; a[22] = elemSize * count; a[26] = count; a[30] = count; add(a, true);
    Rec e = blank(); e[2] = USED; e[3] = 0x80; e[12] = FF; e[21] = FF; e[22] = elemSize; e[23] = elemSize; e[26] = 5; e[29] = 0x20; e[34] = elemTy; add(e, false);
  }
  void handle(uint32_t ty, uint32_t set, uint32_t binding) {
    Rec w = blank(); w[2] = VAR | USED | CLS_HANDLE; w[12] = binding; w[21] = set; w[22] = 4; w[23] = 4; w[34] = ty; add(w, true);
  }
  // the storage heap (set 2 binding 2) as the ICD's lowering of `uimage2D hi[]` writes it (pb41sto, GPU, 14-dic): the
  // sampled heap's records with word 30 = 0x82000 (the storage descriptors' offset, layout word 19) and no word 32
  void storageHeap(uint32_t ty, uint32_t set, uint32_t binding) {
    Rec a = blank(); a[1] = 2; a[2] = VAR | USED | 0x40 | CLS_HANDLE; a[12] = binding; a[21] = set; a[22] = 4; a[26] = 1; a[30] = 1; add(a, true);
    Rec e = blank(); e[2] = USED | CLS_HANDLE; e[12] = binding; e[21] = set; e[22] = 4; e[23] = 4; e[34] = ty;
    e[30] = 0x82000; e[37] = 0x100; add(e, false);
  }
  void heap(uint32_t ty, uint32_t set, uint32_t binding, bool image, bool compute) {
    Rec a = blank(); a[1] = 2; a[2] = VAR | USED | 0x40 | CLS_HANDLE; a[12] = binding; a[21] = set; a[22] = 4; a[26] = 1; a[30] = 1; add(a, true);
    Rec e = blank(); e[2] = USED | CLS_HANDLE; e[12] = binding; e[21] = set; e[22] = 4; e[23] = 4; e[34] = ty;
    if (image) { e[30] = 0x2000; e[32] = compute ? 1 : 0; }
    e[37] = 0x100; add(e, false);
  }
  std::string tables() const {
    std::vector<Rec> all = recs;
    Rec a = blank(), b = blank();
    for (Rec *w : {&a, &b}) { (*w)[0] = 0; (*w)[10] = FF; (*w)[12] = FF; (*w)[13] = FF; (*w)[16] = 0; (*w)[21] = FF; }
    a[1] = 2; a[2] = 0x40; a[26] = 1; b[22] = 1;
    all.push_back(a); all.push_back(b);
    std::string out(1, '\0');
    for (const Rec &w : all) for (uint32_t v : w) for (int k = 0; k < 4; ++k) out.push_back((char)(v >> (8 * k) & 0xff));
    return out;
  }
};

static Records records(const std::vector<Res> &res, const std::string &stage) {
  Records r;
  for (const Res &x : res) {
    const std::string &k = x.kind;
    if (k == "table") r.u64Table(x.set, x.binding, x.bytes / 8 ? x.bytes / 8 : 31);
    else if (k == "texheap") r.heap(x.depth ? depthType(x.dim) : textureType(x.dim, x.comp), x.set, x.binding, true, stage == "kernel");
    else if (k == "smpheap") r.heap(TY_SAMPLER, x.set, x.binding, false, false);
    else if (k == "imgheap") r.storageHeap(imageType(x.dim, x.comp), x.set, x.binding);
    else if (k == "ssbo") r.ssboWords(x.set, x.binding, x.readonly, x.comp == "f16");
    else if (k == "push") r.pushStruct(x.bytes / 4, x.slot);
    else if (k == "texture") r.handle(x.depth ? depthType(x.dim) : textureType(x.dim, x.comp), x.set, x.binding);
    else if (k == "image") r.handle(imageType(x.dim, x.comp), x.set, x.binding);
    else if (k == "sampler") r.handle(TY_SAMPLER, x.set, x.binding);
    else if (k == "input_attachment") r.handle(0, x.set, x.binding);
    else if (k == "shared" || k == "payload") {
      uint32_t unit = x.comp == "u8" ? 1 : x.comp == "u16" ? 2 : 4;
      if (x.bytes % unit) fail("resource", "GLVC record: threadgroup block " + x.glob + " is not whole units");
      uint32_t ty = unit == 1 ? 0x09 : unit == 2 ? 0x11 : TY_U32;
      if (k == "shared") r.sharedArray(x.bytes / unit, ty, unit, stage == "object");
      else r.payloadArray(x.bytes / unit, ty, unit);
    } else fail("resource", "GLVC record: resource kind " + k);
  }
  return r;
}

static std::string readFile(const std::string &p) {
  auto b = MemoryBuffer::getFile(p, /*IsText=*/false, /*RequiresNullTerminator=*/false);
  if (!b) fail("stage", "cannot read " + p);
  return (*b)->getBuffer().str();
}

// Python's str.splitlines() for text with only \n line ends, and its join
static std::vector<std::string> lines(const std::string &s) {
  std::vector<std::string> v; size_t i = 0;
  while (i < s.size()) { size_t e = s.find('\n', i); if (e == std::string::npos) { v.push_back(s.substr(i)); break; } v.push_back(s.substr(i, e - i)); i = e + 1; }
  return v;
}
static bool lineStart(const std::string &y, size_t p) { return p == 0 || y[p - 1] == '\n'; }
// re.search(r'^(\s*KEY:\s*).*$', y, re.M) -> [value start, line end)
static bool fieldAt(const std::string &y, const std::string &key, size_t &vs, size_t &ve, size_t &colon) {
  for (size_t p = 0; p < y.size(); p = y.find('\n', p) == std::string::npos ? y.size() : y.find('\n', p) + 1) {
    size_t q = p;
    while (q < y.size() && isspace((unsigned char)y[q])) ++q;   // \s* may run over blank lines, as in Python
    if (y.compare(q, key.size(), key) || q + key.size() >= y.size() || y[q + key.size()] != ':') continue;
    colon = q + key.size();
    size_t v = colon + 1;
    while (v < y.size() && isspace((unsigned char)y[v])) ++v;
    size_t e = y.find('\n', v); if (e == std::string::npos) e = y.size();   // `.*$`: the rest of the line \s* ended on
    vs = v; ve = e; return true;
  }
  return false;
}
static void setField(std::string &y, const std::string &key, const std::string &val) {
  size_t vs, ve, c;
  if (!fieldAt(y, key, vs, ve, c)) fail("stage", "GLVC template has no " + key);
  y.replace(vs, ve - vs, val);
}
// glvc_splice.section: ^KEY:.*\n then lines that are empty or start with a space, each with its \n
static bool section(const std::string &y, const std::string &key, size_t &a, size_t &z) {
  for (size_t p = 0; p < y.size();) {
    if (lineStart(y, p) && !y.compare(p, key.size() + 1, key + ":")) {
      size_t e = y.find('\n', p); if (e == std::string::npos) return false;
      size_t q = e + 1;
      for (;;) {
        if (q < y.size() && y[q] == '\n') { q += 1; continue; }
        if (q < y.size() && y[q] == ' ') { size_t n = y.find('\n', q); if (n == std::string::npos) break; q = n + 1; continue; }
        break;
      }
      a = p; z = q; return true;
    }
    size_t n = y.find('\n', p); if (n == std::string::npos) break; p = n + 1;
  }
  return false;
}
// dp_template.blocks: the section's top-level keys in order, each with its continuation lines, joined by \n
static std::vector<std::pair<std::string, std::string>> blocks(const std::string &sec) {
  std::vector<std::pair<std::string, std::string>> out;
  std::vector<std::string> ls = lines(sec);
  for (size_t i = 1; i < ls.size(); ++i) {
    const std::string &l = ls[i];
    size_t j = 2;
    bool key = l.size() > 3 && l[0] == ' ' && l[1] == ' ' && (isalpha((unsigned char)l[2]) || l[2] == '_');
    if (key) { while (j < l.size() && (isalnum((unsigned char)l[j]) || l[j] == '_')) ++j; key = j < l.size() && l[j] == ':'; }
    if (key) out.push_back({l.substr(2, j - 2), l});
    else if (!out.empty()) out.back().second += "\n" + l;
  }
  return out;
}
static std::string hex(uint64_t v, int w) { char b[32]; snprintf(b, sizeof b, "0x%0*llX", w, (unsigned long long)v); return b; }

// dp_template.cta_reg_targets
static std::vector<unsigned> ctaRegTargets(unsigned threads) {
  unsigned warps = threads ? (threads + 31) / 32 : 1; if (!warps) warps = 1;
  unsigned n = std::min(24u, 48 / warps);
  std::vector<unsigned> r;
  for (unsigned k = 1; k <= n; ++k) { unsigned part = (warps * k + 3) / 4; r.push_back(std::min(255u, (16384 / (32 * part)) / 8 * 8)); }
  return r;
}

struct Opts { std::string templates, dpTemplates, opt, tess; bool noSmemSpill = false; };

static std::string build(const Ctx &X, const std::string &bc, const Opts &o) {
  static const std::map<std::string, std::pair<const char *, int>> stage = {
      {"vertex", {"vert", 0}}, {"fragment", {"frag", 4}}, {"kernel", {"comp", 5}}, {"mesh", {"mesh", 5268}}, {"object", {"task", 5267}}};
  auto st = stage.find(X.stage);
  if (st == stage.end()) fail("stage", "GLVC writer: stage " + X.stage);
  std::string tname = X.patch.empty() ? st->second.first : "tese";
  int model = X.patch.empty() ? st->second.second : 2;
  std::string t = o.templates + "/" + tname;
  std::string hdr = readFile(t + ".hdr"), y = readFile(t + ".yaml");
  while (!y.empty() && y.back() == '\0') y.pop_back();
  if (hdr.size() != 24) fail("stage", "GLVC template header " + t + ".hdr");
  auto tf = [](bool b) { return std::string(b ? "true" : "false"); };
  if (X.stage == "kernel" || X.stage == "mesh" || X.stage == "object") {
    setField(y, "localSizeX", std::to_string(X.local[0])); setField(y, "localSizeY", std::to_string(X.local[1]));
    setField(y, "localSizeZ", std::to_string(X.local[2]));
    setField(y, "usesControlBarrier", tf(X.usesBarrier)); setField(y, "usesWorkgroupScopedMemory", tf(X.usesShared));
    setField(y, "usesNumWorkgroups", tf(X.usesNumGroups));
  }
  if (X.stage == "mesh") {
    static const std::map<std::string, int> mode = {{"point", 0}, {"line", 1}, {"triangle", 4}};
    auto m = mode.find(X.meshTopo); if (m == mode.end()) fail("stage", "GLVC writer: mesh topology " + X.meshTopo);
    setField(y, "outputVertices", std::to_string(X.meshNV)); setField(y, "outputPrimitives", std::to_string(X.meshNP));
    setField(y, "mode", std::to_string(m->second));
  }
  setField(y, "usesSubgroupInsts", tf(X.usesSubgroup)); setField(y, "usesFragmentDiscard", tf(X.usesDiscard));
  if (X.rog) setField(y, "fsiMode", "NVFSIPixelInterlockOrdered");
  if (X.stage == "vertex") setField(y, "usesInstanceIndex", tf(X.usesInstance));
  if (!X.patch.empty()) {
    if (X.patch != "quad" && X.patch != "triangle") fail("stage", "GLVC writer: " + X.patch + " patch");
    setField(y, "mode", X.patch == "quad" ? "7" : "4");
    if (!o.tess.empty()) {
      size_t c = o.tess.find(','); if (c == std::string::npos) fail("stage", "--tess spacing,order");
      setField(y, "tessSpacing", o.tess.substr(0, c)); setField(y, "vertexOrder", o.tess.substr(c + 1));
    }
  }
  if (!o.opt.empty()) setField(y, "glvOptLevel", "NVVM_OPT_LEVEL_" + o.opt);
  Records r = records(X.res, X.stage);
  {  // glvc_records.with_yaml_lists
    std::vector<std::string> ls, all = lines(y);
    if (!y.empty() && y.back() == '\n') all.push_back("");   // Python's split('\n') keeps the last empty piece
    for (auto &l : all) if (l.compare(0, 13, "valueBindings") && l.compare(0, 14, "TypeIdBindings")) ls.push_back(l);
    size_t dots = 0; while (dots < ls.size() && ls[dots] != "...") ++dots;
    if (dots == ls.size()) fail("stage", "GLVC template YAML has no document end");
    std::string vb;
    for (size_t i = 0; i < r.bound.size(); ++i) if (r.bound[i]) vb += (vb.empty() ? "" : ", ") + std::to_string(i);
    std::string ny;
    for (size_t i = 0; i < dots; ++i) ny += (i ? "\n" : "") + ls[i];
    ny += "\nvalueBindings:   [ " + vb + " ]\nTypeIdBindings:  [ ]\nTypeIdBindingsTIDs: [ ]\n";
    for (size_t i = dots; i < ls.size(); ++i) ny += (i > dots ? "\n" : "") + ls[i];
    y = ny;
  }
  // dp_template.own: dp and cgopts from the device template, with our shader keys
  std::string dt = readFile(o.dpTemplates + "/model-" + std::to_string(model) + ".yaml");
  SHA256 h; h.update(ArrayRef<uint8_t>((const uint8_t *)bc.data(), bc.size()));
  std::array<uint8_t, 32> d = h.final();
  uint64_t h0 = 0, h1 = 0; for (int i = 0; i < 8; ++i) { h0 = h0 << 8 | d[i]; h1 = h1 << 8 | d[8 + i]; }
  uint32_t shared = 0;
  for (const Rec &w : r.recs) if ((w[2] & 0xffff) == 0 && (w[2] & CLS_SHARED) && (w[2] & VAR) && w[1] == 2) shared += w[22];
  if (shared && model == 5267) {
    // a task stage's shared block lives in its ISBE storage after the payload (the compiler places it): the ICD's
    // totalSharedMemory (also the NVuc header's word at 0x32) is the block rounded up to 128 bytes, whatever the payload
    // (rondas 55-56, otasksh/2/3: 64 B with a 20 or 116-byte payload and 12 B, all 0x80)
    shared = (shared + 127) / 128 * 128;
  }
  for (const char *s : {"dp", "cgopts"}) {
    size_t ta, tz, oa, oz;
    if (!section(dt, s, ta, tz)) fail("stage", std::string("device template has no ") + s);
    std::map<std::string, std::string> ob;
    if (section(y, s, oa, oz)) for (auto &b : blocks(y.substr(oa, oz - oa))) ob.insert(b);
    std::string text = s; text += ":";
    for (auto &b : blocks(dt.substr(ta, tz - ta))) {
      std::string v = b.second; const std::string &k = b.first;
      if ((k == "glvSOLIDVersion" || k == "canReplaceConstantDepth") && ob.count(k)) v = ob[k];
      // ray query: the RT cores' generation of sm_120 (4, as the driver's compile on the GPU; the compute template was
      // derived without a GPU and says 0, which compiles a traversal that hits nothing)
      else if (!strcmp(s, "dp") && k == "ttuGeneration" && bc.find("nv_rq_trace") != std::string::npos) v = "  ttuGeneration:   4";
      else if (!strcmp(s, "dp") && (k == "shaderModuleHash" || k == "appHash")) v = "  " + k + ": " + hex(k == "shaderModuleHash" ? h0 : h1, 16);
      else if (!strcmp(s, "cgopts") && k == "totalSharedMemory") v = "  totalSharedMemory: " + hex(shared, 8);
      else if (!strcmp(s, "cgopts") && (k == "numCtaRegTargets" || k == "ctaRegTargets") && model == 5) {
        size_t vs, ve, c; unsigned ls[3] = {1, 1, 1}; const char *names[3] = {"localSizeX", "localSizeY", "localSizeZ"};
        for (int i = 0; i < 3; ++i) { if (!fieldAt(y, names[i], vs, ve, c)) fail("stage", "no localSize"); ls[i] = (unsigned)std::stoul(y.substr(c + 1, ve - c - 1), nullptr, 0); }
        std::vector<unsigned> regs = ctaRegTargets(ls[0] * ls[1] * ls[2]);
        // one target (the most registers a thread of one CTA per SM may have): NVIDIA's compiler then has no occupancy
        // to gain by spilling registers to shared memory (NVuc section 0x3c, which no S3 export has shown)
        if (o.noSmemSpill) regs.resize(1);
        if (k == "numCtaRegTargets") v = "  numCtaRegTargets: " + hex(regs.size(), 8);
        else { v = "  ctaRegTargets:"; for (unsigned x : regs) v += "\n    - " + std::to_string(x); }
      }
      text += "\n" + v;
    }
    text += "\n";
    size_t a, z;
    if (section(y, s, a, z)) y.replace(a, z - a, text); else y += text;
  }
  // level 2 is the driver's; --opt overrides it (nvg_shader.c's retry without optimization depends on that)
  const std::string level = "NVVM_OPT_LEVEL_" + (o.opt.empty() ? std::string("2") : o.opt);
  for (auto kv : {std::make_pair("glvOptLevel", level.c_str()), std::make_pair("glvDebugInfoLevel", "NVVM_DEBUG_INFO_NONE")}) {
    size_t vs, ve, c;
    if (fieldAt(y, kv.first, vs, ve, c)) y.replace(c + 1, ve - c - 1, std::string(" ") + kv.second);
  }
  std::string tb = r.tables();
  auto put32 = [&](size_t off, uint32_t v) { for (int k = 0; k < 4; ++k) hdr[off + k] = (char)(v >> (8 * k) & 0xff); };
  put32(4, (uint32_t)r.recs.size()); put32(8, 2); put32(12, (uint32_t)bc.size());
  return hdr + y + tb + bc;
}
}  // namespace glvcw

// The translation, for the command (io NULL: files) and the library (io: the AIR in memory, every output in memory;
// argv[1..] the command's options without the input, -o, --glvc or --reflect paths). Each call has its own context.
// C-024: corrupt AIR must come back as a refusal (NVGMetal: nil + NSError), never end the process. LLVM's bitcode reader
// reports some malformed records through report_bad_alloc_error (a SmallVector grown to an absurd index: a flipped
// attribute-group id, test_corrupt) or report_fatal_error, which abort / exit by default; both handlers throw the
// translation's refusal instead. LLVM is built with unwind tables, so the exception crosses its frames; what they
// held is released with the call's own LLVMContext.
static void llvmErrorsRefuse() {
  static std::once_flag once;
  std::call_once(once, [] {
    install_bad_alloc_error_handler([](void *, const char *why, bool) { fail("stage", std::string("corrupt AIR (LLVM: ") + (why ? why : "allocation failed") + ")"); });
    install_fatal_error_handler([](void *, const char *why, bool) { fail("stage", std::string("corrupt AIR (LLVM: ") + (why ? why : "fatal error") + ")"); });
  });
}
// --tile WxH: a tile function as a compute kernel (Vulkan has no tile memory, so the frontal runs it between two segments
// of the render pass, one threadgroup per tile). Every implicit-imageblock access of colour attachment a becomes a read or
// write of a read_write texture at location kTileTextureBase + a, at threadgroup_position_in_grid * WxH + coordinate.
// What cannot be carried exactly is refused by name.
// Method from the driver of reference (translator/src/native/tile_imageblock.rs, commit 9b26f25, GPL-3.0-only),
// Copyright (C) NullMoth Systems; rewritten on LLVM IR.
static constexpr unsigned kTileTextureBase = 120;
static void lowerTileFunction(Module &M, const std::string &entry, unsigned tw, unsigned th, unsigned samples, bool optional = false) {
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
    if (!has(n, "implicit")) fail("unsupported", "tile function: explicit-layout imageblocks are not carried");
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

static int run(int argc, const char *const *argv, Io *io) {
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

#ifndef AIR2NVVM_NO_MAIN
int main(int argc, char **argv) { return run(argc, argv, nullptr); }
#endif

static char *dupBytes(const std::string &s) {
  char *p = (char *)malloc(s.size() + 1);
  if (p) { memcpy(p, s.data(), s.size()); p[s.size()] = 0; }
  return p;
}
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
// ---- linked functions (air2nvvm_link): MTLLinkedFunctions' functions / privateFunctions resolved into the entry's module ----
// Apple's dynamic-library tables (a module compiled against MTLDynamicLibrary: air.dyld_lib_table, air.dyld_str_table
// with the libraries' install names, air.dyld_flat_table with the imported functions). Only Apple's loader reads them:
// here the imports are linked in statically (air2nvvm_link with the libraries' functions), so the tables go. An import
// still undeclared is named with its library's install name (the caller forgot preloadedLibraries).
static void dropDyldTables(Module &M) {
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
extern "C" int air2nvvm_link(const void *air, size_t air_len, const char *entry, const void *const *mods, const size_t *lens,
                             int n, uint8_t **out, size_t *out_len, char **error) {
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
// ---- visible function reflection (air2nvvm_visible_reflection) ----
static std::string mdStr(const Metadata *m) { auto *s = dyn_cast_or_null<MDString>(m); return s ? s->getString().str() : ""; }
// "air.arg_type_name" style: the string after a tag in a node's operands
static std::string mdAfter(const MDNode *n, StringRef tag) {
  for (unsigned i = 0; n && i + 1 < n->getNumOperands(); ++i)
    if (mdStr(n->getOperand(i)) == tag) return mdStr(n->getOperand(i + 1));
  return "";
}
// an AIR type node (air.float_type / air.integer_type / air.vector_type ...) as Metal names it: float, half2, int4 ...
static std::string mdTypeName(const MDNode *n) {
  if (!n || !n->getNumOperands()) return "";
  std::string k = mdStr(n->getOperand(0));
  auto num = [&](unsigned i) -> int64_t {
    if (i >= n->getNumOperands()) return 0;
    auto *c = mdconst::dyn_extract_or_null<ConstantInt>(n->getOperand(i));
    return c ? c->getSExtValue() : 0;
  };
  if (k == "air.float_type") return num(1) == 2 ? "half" : num(1) == 8 ? "double" : "float";
  if (k == "air.integer_type" || k == "air.signed_integer_type" || k == "air.unsigned_integer_type") {
    int64_t sz = num(1); bool u = k == "air.unsigned_integer_type";
    const char *b = sz == 1 ? "char" : sz == 2 ? "short" : sz == 8 ? "long" : "int";
    return (u ? "u" : "") + std::string(b);
  }
  if (k == "air.bool_type") return "bool";
  if (k == "air.vector_type" && n->getNumOperands() >= 6) {
    std::string e = mdTypeName(dyn_cast_or_null<MDNode>(n->getOperand(4)));
    return e.empty() ? "" : e + std::to_string(num(5));
  }
  if (k == "air.struct_type" && n->getNumOperands() >= 5) return mdStr(n->getOperand(4));
  return "";
}
extern "C" char *air2nvvm_visible_reflection(const void *air, size_t air_len, const char *name) {
  llvmErrorsRefuse();
  if (!air || !air_len || !name) return nullptr;
  try {
    LLVMContext C;
    Io io; io.data = (const char *)air; io.len = air_len;
    std::unique_ptr<Module> M = loadModule("air", name, C, &io);
    NamedMDNode *vis = M->getNamedMetadata("air.visible");
    Function *F = M->getFunction(name);
    if (!vis || !F) return nullptr;
    for (MDNode *e : vis->operands()) {
      if (!e || e->getNumOperands() < 3 || mdconst::dyn_extract_or_null<Function>(e->getOperand(0)) != F) continue;
      auto *outs = dyn_cast_or_null<MDNode>(e->getOperand(1)), *ins = dyn_cast_or_null<MDNode>(e->getOperand(2));
      auto *si = e->getNumOperands() > 3 ? dyn_cast_or_null<MDNode>(e->getOperand(3)) : nullptr;
      std::string ret;
      if (outs && outs->getNumOperands()) ret = mdAfter(dyn_cast_or_null<MDNode>(outs->getOperand(0)), "air.arg_type_name");
      std::vector<std::string> inType, inName;
      for (unsigned i = 0; ins && i < ins->getNumOperands(); ++i) {
        auto *a = dyn_cast_or_null<MDNode>(ins->getOperand(i));
        inType.push_back(mdAfter(a, "air.arg_type_name")); inName.push_back(mdAfter(a, "air.arg_name"));
      }
      std::string j = "{\"ret\":\"" + jsonEsc(ret) + "\",\"args\":[";
      unsigned n = 0;
      auto value = [&](const std::string &nm, const std::string &ty) {
        j += std::string(n++ ? "," : "") + "{\"name\":\"" + jsonEsc(nm) + "\",\"struct\":0,\"type\":\"" + jsonEsc(ty) + "\"}";
      };
      if (si && mdStr(si->getOperand(0)) == "air.stitching_info") {
        for (unsigned i = 1; i < si->getNumOperands(); ++i) {
          auto *sa = dyn_cast_or_null<MDNode>(si->getOperand(i));
          if (!sa || sa->getNumOperands() < 3 || mdStr(sa->getOperand(0)) != "air.stitching_argument") continue;
          std::string nm = mdStr(sa->getOperand(2));
          auto *st = dyn_cast_or_null<MDNode>(sa->getOperand(1));
          auto *ty = st && st->getNumOperands() > 1 ? dyn_cast_or_null<MDNode>(st->getOperand(1)) : nullptr;
          if (ty && mdStr(ty->getOperand(0)) == "air.struct_type" && ty->getNumOperands() >= 6) {
            j += std::string(n++ ? "," : "") + "{\"name\":\"" + jsonEsc(nm) + "\",\"struct\":1,\"type_name\":\"" +
                 jsonEsc(mdStr(ty->getOperand(4))) + "\",\"fields\":[";
            auto *fl = dyn_cast_or_null<MDNode>(ty->getOperand(5));
            unsigned k = 0;
            for (unsigned f = 0; fl && f < fl->getNumOperands(); ++f) {
              auto *rf = dyn_cast_or_null<MDNode>(fl->getOperand(f));
              if (!rf || rf->getNumOperands() < 5 || mdStr(rf->getOperand(0)) != "air.record_field") continue;
              auto *off = mdconst::dyn_extract_or_null<ConstantInt>(rf->getOperand(1));
              j += std::string(k++ ? "," : "") + "{\"name\":\"" + jsonEsc(mdStr(rf->getOperand(4))) + "\",\"offset\":" +
                   std::to_string(off ? off->getZExtValue() : 0) + ",\"type\":\"" +
                   jsonEsc(mdTypeName(dyn_cast_or_null<MDNode>(rf->getOperand(3)))) + "\"}";
            }
            j += "]}";
          } else {
            // a value: the input of the same position names its type (the stitching argument's own type node too)
            unsigned pos = n;
            value(nm, pos < inType.size() && !inType[pos].empty() ? inType[pos] : mdTypeName(ty));
          }
        }
      } else {
        for (unsigned i = 0; i < inType.size(); ++i) value(inName[i], inType[i]);
      }
      j += "]}";
      return dupBytes(j);
    }
    return nullptr;
  } catch (Fail &) {
    return nullptr;
  }
}

// MTLFunction vertexAttributes / stageInputAttributes (air2nvvm_api.h): the [[attribute(n)]] inputs of the function's
// entry in !air.vertex / !air.kernel, in declaration order
extern "C" char *air2nvvm_vertex_attributes(const void *air, size_t air_len, const char *name) {
  if (!air || !air_len || !name) return nullptr;
  try {
    LLVMContext C;
    Io io; io.data = (const char *)air; io.len = air_len;
    std::unique_ptr<Module> M = loadModule("air", name, C, &io);
    Function *F = M->getFunction(name);
    if (!F || F->isDeclaration()) return nullptr;
    std::string j = "[";
    unsigned n = 0;
    auto add = [&](const MDNode *a, bool used, int patch, int cp) {
      int64_t loc = after(a, "air.location_index");
      if (loc < 0) return;
      j += std::string(n++ ? "," : "") + "{\"name\":\"" + jsonEsc(afterStr(a, "air.arg_name")) + "\",\"index\":" +
           std::to_string(loc) + ",\"type\":\"" + jsonEsc(afterStr(a, "air.arg_type_name")) + "\",\"active\":" +
           (used ? "1" : "0") + ",\"patch\":" + std::to_string(patch) + ",\"cp\":" + std::to_string(cp) + "}";
    };
    for (const char *st : {"air.vertex", "air.kernel"}) {
      NamedMDNode *nm = M->getNamedMetadata(st);
      for (unsigned e = 0; nm && e < nm->getNumOperands(); ++e) {
        MDNode *en = nm->getOperand(e);
        if (!en || en->getNumOperands() < 3) continue;
        auto *vm = dyn_cast_or_null<ValueAsMetadata>(en->getOperand(0));
        if (!vm || vm->getValue()->stripPointerCasts() != F) continue;
        auto *ins = dyn_cast_or_null<MDNode>(en->getOperand(2));
        for (unsigned i = 0; ins && i < ins->getNumOperands(); ++i) {
          auto *a = dyn_cast_or_null<MDNode>(ins->getOperand(i));
          if (!a || a->getNumOperands() < 2) continue;
          int64_t ai = -1;
          intValue(a->getOperand(0), ai);
          bool used = ai >= 0 && (unsigned)ai < F->arg_size() && !F->getArg((unsigned)ai)->use_empty();
          std::string kind = mdstr(a->getOperand(1));
          bool vs = !strcmp(st, "air.vertex");
          if ((vs && kind == "air.vertex_input") || (!vs && kind == "air.stage_in")) add(a, used, 0, 0);
          else if (vs && kind == "air.patch_input") add(a, used, 1, 0);
          else if (vs && kind == "air.patch_control_point_input")
            for (unsigned f = 3; f < a->getNumOperands(); ++f)
              if (auto *fm = dyn_cast_or_null<MDNode>(a->getOperand(f))) add(fm, used, 0, 1);
        }
        return dupBytes(j + "]");
      }
    }
    return dupBytes("[]");
  } catch (Fail &) {
    return nullptr;
  }
}

extern "C" void air2nvvm_out_free(struct air2nvvm_out *out) {
  free(out->bitcode); free(out->glvc); free(out->reflect); free(out->error); free(out->links);
  memset(out, 0, sizeof *out);
}
