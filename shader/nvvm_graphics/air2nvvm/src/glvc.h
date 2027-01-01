// The GLVC writer (glvc.cpp): records, sections and compiler options around the NVVM bitcode.
#pragma once
#include "common.h"

namespace a2n::glvcw {


const uint32_t FF = 0xffffffffu;
const uint32_t USED = 0x400000, VAR = 0x100000, READONLY = 0x2000000;
const uint32_t CLS_HANDLE = 0x1, CLS_UBO = 0x11, CLS_UBO_MEMBER = 0x201, CLS_SSBO = 0x18, CLS_SSBO_MEMBER = 0x208,
                      CLS_PUSH = 0x2010, CLS_PUSH_MEMBER = 0x2200, CLS_SHARED = 0x20000;
const uint32_t TY_U32 = 0x19, TY_I64 = 0x21 /* u64, as glvc_records.TY_I64 */, TY_F16 = 0x25, TY_SAMPLER = 0x8b;
const char *const kDims[] = {"1d", "2d", "3d", "cube", "rect", "2dms", "buffer", "1darray", "2darray", "cubearray", "2dmsarray"};
const char *const kDepthDims[] = {"1d", "2d", "cube", "rect", "1darray", "2darray", "cubearray"};
typedef std::array<uint32_t, 66> Rec;
uint32_t dimIndex(const std::string &d, const char *const *t, size_t n);
uint32_t compBase(const std::string &c, uint32_t f, uint32_t i, uint32_t u);
uint32_t textureType(const std::string &d, const std::string &c);
uint32_t imageType(const std::string &d, const std::string &c);
uint32_t depthType(const std::string &d);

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
Records records(const std::vector<Res> &res, const std::string &stage);
std::string readFile(const std::string &p);
std::vector<std::string> lines(const std::string &s);
bool lineStart(const std::string &y, size_t p);
bool fieldAt(const std::string &y, const std::string &key, size_t &vs, size_t &ve, size_t &colon);
void setField(std::string &y, const std::string &key, const std::string &val);
bool section(const std::string &y, const std::string &key, size_t &a, size_t &z);
std::vector<std::pair<std::string, std::string>> blocks(const std::string &sec);
std::string hex(uint64_t v, int w);
std::vector<unsigned> ctaRegTargets(unsigned threads);

struct Opts { std::string templates, dpTemplates, opt, tess, arch; bool noSmemSpill = false; };
std::string build(const Ctx &X, const std::string &bc, const Opts &o);

}  // namespace a2n::glvcw
