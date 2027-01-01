#include "common.h"

namespace a2n {

std::string mdstr(const Metadata *m) {
  if (auto *s = dyn_cast_or_null<MDString>(m)) return s->getString().str();
  return "";
}

bool isInt(const Metadata *m) {
  auto *c = dyn_cast_or_null<ConstantAsMetadata>(m);
  return c && isa<ConstantInt>(c->getValue());
}

int64_t mdint(const Metadata *m) {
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

bool has(const MDNode *n, StringRef s) {
  for (auto &op : n->operands()) if (mdstr(op) == s) return true;
  return false;
}
// an integer given by metadata: literal, or the global a static initializer filled (Metal writes an argument's
// location and array length that way when they depend on function constants)
bool intValue(const Metadata *m, int64_t &v) {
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
int64_t after(const MDNode *n, StringRef key, int64_t dflt) {
  int64_t v;
  for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i)
    if (mdstr(n->getOperand(i)) == key && intValue(n->getOperand(i + 1), v)) return v;
  return dflt;
}

std::string afterStr(const MDNode *n, StringRef key) {
  for (unsigned i = 0; i + 1 < n->getNumOperands(); ++i)
    if (mdstr(n->getOperand(i)) == key) return mdstr(n->getOperand(i + 1));
  return "";
}
// "arguments" of the reflection: the entry's resource arguments as Apple's AIR declares them, for MTLFunction.arguments
// and newArgumentEncoderWithBufferIndex: (NVGMetal). Builtins and stage_in are left out. Types are AIR's own spellings
// (type_name); mapping them to MTLDataType / MTLTextureType is the runtime's, with the SDK's enums. An argument buffer
// (air.struct_type_info) lists its members: struct_type_info is (offset, element size, array length or 0, type, name)
// per member, then its attributes; a member with air.indirect_argument is a resource whose [[id(n)]] is that node's
// air.location_index, a plain data member has id -1.
// the members of an air.struct_type_info node: groups (offset, element size, array length or 0, type name, name) each
// followed by attribute pairs; a member that is itself a struct carries its own air.struct_type_info (nested members)
std::string structMembers(const MDNode *st, int depth) {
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

std::string argReflection(const MDNode *args) {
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

std::string jsonEsc(const std::string &s) {
  std::string o;
  for (char c : s) { if (c == '"' || c == '\\') o += '\\'; if ((unsigned char)c >= 0x20) o += c; }
  return o;
}
// ---- visible function reflection (air2nvvm_visible_reflection) ----
std::string mdStr(const Metadata *m) { auto *s = dyn_cast_or_null<MDString>(m); return s ? s->getString().str() : ""; }
// "air.arg_type_name" style: the string after a tag in a node's operands
std::string mdAfter(const MDNode *n, StringRef tag) {
  for (unsigned i = 0; n && i + 1 < n->getNumOperands(); ++i)
    if (mdStr(n->getOperand(i)) == tag) return mdStr(n->getOperand(i + 1));
  return "";
}
// an AIR type node (air.float_type / air.integer_type / air.vector_type ...) as Metal names it: float, half2, int4 ...
std::string mdTypeName(const MDNode *n) {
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

}  // namespace a2n

using namespace a2n;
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

// the function constants the AIR reads (air2nvvm_api.h): those of air.function_constants with a load
extern "C" int air2nvvm_function_constant_count(const void *air, size_t air_len) {
  if (!air || !air_len) return -1;
  try {
    LLVMContext C;
    Io io; io.data = (const char *)air; io.len = air_len;
    std::unique_ptr<Module> M = loadModule("air", "function constants", C, &io);
    int n = 0;
    if (NamedMDNode *fcs = M->getNamedMetadata("air.function_constants"))
      for (MDNode *e : fcs->operands()) {
        auto *vm = e && e->getNumOperands() ? dyn_cast_or_null<ValueAsMetadata>(e->getOperand(0)) : nullptr;
        auto *g = vm ? dyn_cast<GlobalVariable>(vm->getValue()) : nullptr;
        if (!g) continue;
        for (User *u : g->users()) if (isa<LoadInst>(u)) { n++; break; }
      }
    return n;
  } catch (Fail &) {
    return -1;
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
