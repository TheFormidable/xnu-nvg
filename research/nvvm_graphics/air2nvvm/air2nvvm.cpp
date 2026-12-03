// air2nvvm: Metal AIR -> NVVM SOLID graphics IR, as an LLVM-to-LLVM transformation.
// Prototype v0 (research branch). No Mesa, no NIR, no SPIR-V, no NAK.
//
// Input : an AIR module (LLVM bitcode or text) with !air.vertex or !air.fragment.
// Output: an NVVM SOLID module in the direct-intrinsic form documented in ../CONTRACT.md §4b,
//         ready to be wrapped in a GLVC (tools/glvc.py) and compiled by NVIDIA's own
//         GLVDeserializeGLVC -> GLVCompileNVVMIRToUCode.
//
// Supported in v0: stage I/O (vertex_input, vertex_id, instance_id, position, vertex_output,
// fragment_input [perspective|flat], render_target float4/float), AIR math intrinsics in the
// table below. Everything else is rejected with a precise error: buffers, textures, samplers,
// argument buffers and threadgroup memory need GLV resource records (next round).
//
// Inter-stage linking: Metal matches vertex outputs and fragment inputs by user(name).
// The caller (NVMTL) owns the link map; pass it as --link name=location,... so both stages
// agree. Location N maps to attribute slot 19+N.
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Cloning.h"
#include <map>
#include <string>
#include <vector>

using namespace llvm;

static const char *kDataLayout =
    "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-"
    "i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8";
static const char *kTriple = "nvsass-nvidia-spirv";
static const unsigned kUserSlotBase = 19; // location N -> attribute slot 19+N (measured)

[[noreturn]] static void die(const Twine &m) { errs() << "air2nvvm: " << m << "\n"; exit(2); }

static std::string mdstr(const Metadata *m) {
  if (auto *s = dyn_cast_or_null<MDString>(m)) return s->getString().str();
  return "";
}
static int64_t mdint(const Metadata *m) {
  if (auto *c = dyn_cast_or_null<ConstantAsMetadata>(m))
    if (auto *ci = dyn_cast<ConstantInt>(c->getValue())) return ci->getSExtValue();
  die("expected integer metadata");
}
static bool has(const MDNode *n, StringRef s) {
  for (auto &op : n->operands()) if (mdstr(op) == s) return true;
  return false;
}
static std::string userName(const MDNode *n) {
  for (auto &op : n->operands()) { std::string s = mdstr(op); if (StringRef(s).starts_with("user(")) return s.substr(5, s.size() - 6); }
  return "";
}

struct Ctx {
  Module &M; LLVMContext &C; IRBuilder<> B; std::map<std::string, unsigned> link;
  std::vector<Metadata *> attrProps;
  Ctx(Module &m) : M(m), C(m.getContext()), B(m.getContext()) {}
  unsigned slotFor(const std::string &name) {
    auto it = link.find(name);
    if (it == link.end()) die("no --link location for user(" + name + ")");
    return kUserSlotBase + it->second;
  }
  // llvm.nvvm.read.attribute.<ty>(i32 kind, i32 slot, i32 0, i32 undef, i32 undef)
  Value *readAttr(Type *ty, unsigned kind, unsigned slot) {
    std::string n = "llvm.nvvm.read.attribute." + suffix(ty);
    auto *i32 = B.getInt32Ty();
    FunctionCallee f = M.getOrInsertFunction(n, FunctionType::get(ty, {i32, i32, i32, i32, i32}, false));
    if (auto *fn = dyn_cast<Function>(f.getCallee())) { fn->addFnAttr(Attribute::NoUnwind); fn->setOnlyReadsMemory(); }
    return B.CreateCall(f, {B.getInt32(kind), B.getInt32(slot), B.getInt32(0), UndefValue::get(i32), UndefValue::get(i32)});
  }
  void writeAttr(Value *v, unsigned kind, unsigned slot) {
    std::string n = "llvm.nvvm.write.attribute." + suffix(v->getType());
    auto *i32 = B.getInt32Ty();
    FunctionCallee f = M.getOrInsertFunction(n, FunctionType::get(B.getVoidTy(), {i32, i32, i32, i32, i32, v->getType()}, false));
    if (auto *fn = dyn_cast<Function>(f.getCallee())) fn->addFnAttr(Attribute::NoUnwind);
    B.CreateCall(f, {B.getInt32(kind), B.getInt32(slot), B.getInt32(0), UndefValue::get(i32), UndefValue::get(i32), v});
  }
  void writeRT(unsigned rt, Value *v) {
    auto *f32 = B.getFloatTy();
    FunctionCallee f = M.getOrInsertFunction("llvm.nvvm.write.render.target.comp.f32",
                                             FunctionType::get(B.getVoidTy(), {B.getInt32Ty(), B.getInt8Ty(), f32}, false));
    if (auto *fn = dyn_cast<Function>(f.getCallee())) fn->addFnAttr(Attribute::NoUnwind);
    Type *t = v->getType();
    if (t->isFloatTy()) { B.CreateCall(f, {B.getInt32(rt), B.getInt8(0), v}); return; }
    auto *vt = dyn_cast<FixedVectorType>(t);
    if (!vt || !vt->getElementType()->isFloatTy()) die("render_target: only float/floatN in v0 (got non-float)");
    for (unsigned c = 0; c < vt->getNumElements(); ++c) B.CreateCall(f, {B.getInt32(rt), B.getInt8(c), B.CreateExtractElement(v, c)});
  }
  void prop(std::vector<int> kv) {
    std::vector<Metadata *> ops;
    for (int x : kv) ops.push_back(ConstantAsMetadata::get(B.getInt32(x)));
    attrProps.push_back(MDNode::get(C, ops));
  }
  static std::string suffix(Type *t) {
    if (auto *vt = dyn_cast<FixedVectorType>(t)) return "v" + std::to_string(vt->getNumElements()) + suffix(vt->getElementType());
    if (t->isFloatTy()) return "f32";
    if (t->isIntegerTy(32)) return "i32";
    die("attribute type not supported in v0");
  }
};

// AIR intrinsic -> LLVM intrinsic. Everything not listed is rejected (never guessed).
static Value *lowerAirCall(Ctx &X, CallInst *ci) {
  Function *f = ci->getCalledFunction();
  if (!f) die("indirect call in AIR body");
  StringRef n = f->getName();
  if (!n.starts_with("air.")) return nullptr;
  StringRef base = n.drop_front(4).split('.').first; // e.g. fast_sqrt from air.fast_sqrt.f32
  bool fast = base.consume_front("fast_");
  Type *t = ci->getType();
  IRBuilder<> &B = X.B; B.SetInsertPoint(ci);
  auto un = [&](Intrinsic::ID id) { return B.CreateUnaryIntrinsic(id, ci->getArgOperand(0)); };
  auto bin = [&](Intrinsic::ID id) { return B.CreateBinaryIntrinsic(id, ci->getArgOperand(0), ci->getArgOperand(1)); };
  Value *r = nullptr;
  if (base == "sqrt") r = un(Intrinsic::sqrt);
  else if (base == "rsqrt") r = B.CreateFDiv(ConstantFP::get(t, 1.0), un(Intrinsic::sqrt));
  else if (base == "fabs") r = un(Intrinsic::fabs);
  else if (base == "floor") r = un(Intrinsic::floor);
  else if (base == "ceil") r = un(Intrinsic::ceil);
  else if (base == "trunc") r = un(Intrinsic::trunc);
  else if (base == "rint") r = un(Intrinsic::rint);
  else if (base == "sin") r = un(Intrinsic::sin);
  else if (base == "cos") r = un(Intrinsic::cos);
  else if (base == "exp2") r = un(Intrinsic::exp2);
  else if (base == "log2") r = un(Intrinsic::log2);
  else if (base == "fmin") r = bin(Intrinsic::minnum);
  else if (base == "fmax") r = bin(Intrinsic::maxnum);
  else if (base == "fma") r = B.CreateIntrinsic(Intrinsic::fma, {t}, {ci->getArgOperand(0), ci->getArgOperand(1), ci->getArgOperand(2)});
  else if (base == "saturate") {
    Value *z = ConstantFP::get(t, 0.0), *o = ConstantFP::get(t, 1.0);
    r = B.CreateBinaryIntrinsic(Intrinsic::minnum, B.CreateBinaryIntrinsic(Intrinsic::maxnum, ci->getArgOperand(0), z), o);
  } else if (base == "fract") {
    Value *x = ci->getArgOperand(0); r = B.CreateFSub(x, B.CreateUnaryIntrinsic(Intrinsic::floor, x));
  } else if (base == "dot") {
    Value *a = ci->getArgOperand(0), *b = ci->getArgOperand(1), *m = B.CreateFMul(a, b);
    unsigned k = cast<FixedVectorType>(a->getType())->getNumElements();
    r = B.CreateExtractElement(m, uint64_t(0));
    for (unsigned i = 1; i < k; ++i) r = B.CreateFAdd(r, B.CreateExtractElement(m, i));
  } else
    die("AIR intrinsic not supported in v0: " + n);
  if (fast) if (auto *I = dyn_cast<Instruction>(r)) if (isa<FPMathOperator>(I)) I->setFast(true);
  return r;
}

int main(int argc, char **argv) {
  std::string in, out = "-", linkArg;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "-o" && i + 1 < argc) out = argv[++i];
    else if (a == "--link" && i + 1 < argc) linkArg = argv[++i];
    else in = a;
  }
  if (in.empty()) die("usage: air2nvvm <air.ll|air.bc> -o out.bc --link name=loc,...");
  LLVMContext C; SMDiagnostic err;
  std::unique_ptr<Module> M = parseIRFile(in, err, C);
  if (!M) { err.print("air2nvvm", errs()); return 2; }
  Ctx X(*M);
  for (StringRef rest = linkArg; !rest.empty();) {
    auto [item, tail] = rest.split(','); rest = tail;
    auto [k, v] = item.split('='); X.link[k.str()] = std::stoul(v.str());
  }

  NamedMDNode *vs = M->getNamedMetadata("air.vertex"), *fs = M->getNamedMetadata("air.fragment");
  if (M->getNamedMetadata("air.kernel")) die("kernels: not in v0 (compute needs workgroup/resource records)");
  if (!vs == !fs) die("need exactly one of !air.vertex / !air.fragment");
  bool isVS = vs != nullptr;
  MDNode *desc = (isVS ? vs : fs)->getOperand(0);
  auto *air = cast<Function>(cast<ValueAsMetadata>(desc->getOperand(0))->getValue());
  auto *outs = cast<MDNode>(desc->getOperand(1)), *ins = cast<MDNode>(desc->getOperand(2));

  // New entry: void main_4() noinline, like NVIDIA's own lowering.
  Function *entry = Function::Create(FunctionType::get(Type::getVoidTy(C), false), GlobalValue::ExternalLinkage, "main_4", *M);
  entry->addFnAttr(Attribute::NoInline);
  X.B.SetInsertPoint(BasicBlock::Create(C, "entry", entry));

  std::vector<Value *> args(air->arg_size(), nullptr);
  for (const MDOperand &op : ins->operands()) {
    auto *n = cast<MDNode>(op);
    unsigned idx = mdint(n->getOperand(0)); std::string kind = mdstr(n->getOperand(1));
    Type *ty = air->getArg(idx)->getType();
    Type *rd = ty->isIntegerTy() && !ty->isIntegerTy(32) ? Type::getInt32Ty(C) : ty;
    Value *v = nullptr;
    if (kind == "air.vertex_input") {
      unsigned loc = mdint(n->getOperand(3));
      v = X.readAttr(rd, 0, kUserSlotBase + loc);
    } else if (kind == "air.vertex_id") v = X.readAttr(rd, 2, 1);
    else if (kind == "air.instance_id") v = X.readAttr(rd, 0, 3); // hypothesis: slot of gl_InstanceIndex in corpus
    else if (kind == "air.position" && !isVS) v = X.readAttr(rd, 0, 0);
    else if (kind == "air.fragment_input") {
      unsigned slot = X.slotFor(userName(n));
      if (has(n, "air.flat")) X.prop({(int)slot, 1, 1, 4, 1});
      else if (has(n, "air.no_perspective") || has(n, "air.sample") || has(n, "air.centroid"))
        die("fragment_input interpolation not in v0: " + userName(n));
      else X.prop({(int)slot, 4, 1});
      v = X.readAttr(rd, 0, slot);
    } else die("input not supported in v0: " + kind);
    if (rd != ty) v = X.B.CreateTrunc(v, ty);
    args[idx] = v;
  }
  for (unsigned i = 0; i < args.size(); ++i) if (!args[i]) die("AIR argument without input metadata: #" + Twine(i));

  CallInst *call = X.B.CreateCall(air, args);
  Value *ret = call;
  auto field = [&](unsigned i) -> Value * {
    return ret->getType()->isStructTy() ? X.B.CreateExtractValue(ret, i) : ret;
  };
  for (unsigned i = 0; i < outs->getNumOperands(); ++i) {
    auto *n = cast<MDNode>(outs->getOperand(i)); std::string kind = mdstr(n->getOperand(0));
    if (kind == "air.position" && isVS) { X.writeAttr(field(i), 0, 0); X.prop({0, 3, 2}); }
    else if (kind == "air.vertex_output") { unsigned s = X.slotFor(userName(n)); X.writeAttr(field(i), 0, s); X.prop({(int)s, 3, 2}); }
    else if (kind == "air.render_target") X.writeRT(mdint(n->getOperand(1)), field(i));
    else die("output not supported in v0: " + kind);
  }
  X.B.CreateRetVoid();

  // Inline the AIR body into main_4, then lower AIR intrinsics inside it.
  InlineFunctionInfo ifi;
  if (!InlineFunction(*call, ifi).isSuccess()) die("cannot inline AIR entry");
  std::vector<CallInst *> calls;
  for (auto &BB : *entry) for (auto &I : BB) if (auto *ci = dyn_cast<CallInst>(&I)) calls.push_back(ci);
  for (CallInst *ci : calls) if (Value *r = lowerAirCall(X, ci)) { ci->replaceAllUsesWith(r); ci->eraseFromParent(); }

  // Drop AIR: functions, named metadata, module flags; set the NVVM target.
  air->eraseFromParent();
  std::vector<Function *> dead;
  for (Function &F : *M) if (F.getName().starts_with("air.") && F.use_empty()) dead.push_back(&F);
  for (Function *F : dead) F->eraseFromParent();
  std::vector<NamedMDNode *> mds;
  for (NamedMDNode &N : M->named_metadata()) mds.push_back(&N);
  for (NamedMDNode *N : mds) N->eraseFromParent();
  M->setDataLayout(kDataLayout); M->setTargetTriple(kTriple); M->setSourceFileName("AIR");

  auto *epi = M->getOrInsertNamedMetadata("glvc.epi");
  epi->addOperand(MDNode::get(C, {ValueAsMetadata::get(entry)}));
  M->getOrInsertNamedMetadata("glvc.bindings")->addOperand(MDNode::get(C, {}));
  M->getOrInsertNamedMetadata("glvc.interfaces")->addOperand(MDNode::get(C, {}));
  if (!X.attrProps.empty())
    M->getOrInsertNamedMetadata("nvvm.annotations")->addOperand(MDNode::get(C,
        {ValueAsMetadata::get(entry), MDString::get(C, "attribute_properties"), MDNode::get(C, X.attrProps)}));

  if (verifyModule(*M, &errs())) die("verifier failed");
  std::error_code ec; raw_fd_ostream os(out, ec);
  if (ec) die("cannot write " + out);
  if (StringRef(out).ends_with(".ll")) M->print(os, nullptr); else WriteBitcodeToFile(*M, os);
  return 0;
}
