// Resource arguments: buffers, textures, samplers, threadgroup memory.
#include "translation.h"

namespace a2n {

// a [[threadgroup(n)]] argument: Apple's compiler writes it as an air.buffer in address space 3 (maxthreads.air,
// metal 32023.883); air.threadgroup is the older form
static bool isThreadgroupArg(const std::string &kind, Type *ty) {
  return kind == "air.threadgroup" || (kind == "air.buffer" && ty->isPointerTy() && cast<PointerType>(ty)->getAddressSpace() == 3);
}


// buffers, acceleration structures, textures, samplers and threadgroup memory
Value * Translation::resourceArg(MDNode *n, const std::string &kind, Type *ty) {
  const bool tgArg = isThreadgroupArg(kind, ty);
  Value *v = nullptr;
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
  }
  return v;
}

}  // namespace a2n
