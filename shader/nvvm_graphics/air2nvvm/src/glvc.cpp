#include "glvc.h"

namespace a2n::glvcw {

uint32_t dimIndex(const std::string &d, const char *const *t, size_t n) {
  for (size_t i = 0; i < n; ++i) if (d == t[i]) return (uint32_t)i;
  fail("resource", "GLVC record: dimension " + d);
}

uint32_t compBase(const std::string &c, uint32_t f, uint32_t i, uint32_t u) {
  if (c.empty() || c == "f") return f;
  if (c == "i") return i;
  if (c == "u") return u;
  fail("resource", "GLVC record: component type " + c);
}

uint32_t textureType(const std::string &d, const std::string &c) { return compBase(c, 0xad, 0xb8, 0xc3) + dimIndex(d, kDims, 11); }

uint32_t imageType(const std::string &d, const std::string &c) { return compBase(c, 0x8c, 0x97, 0xa2) + dimIndex(d, kDims, 11); }

uint32_t depthType(const std::string &d) { return 0x6e + dimIndex(d, kDepthDims, 7); }

Records records(const std::vector<Res> &res, const std::string &stage) {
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

std::string readFile(const std::string &p) {
  auto b = MemoryBuffer::getFile(p, /*IsText=*/false, /*RequiresNullTerminator=*/false);
  if (!b) fail("stage", "cannot read " + p);
  return (*b)->getBuffer().str();
}

// Python's str.splitlines() for text with only \n line ends, and its join
std::vector<std::string> lines(const std::string &s) {
  std::vector<std::string> v; size_t i = 0;
  while (i < s.size()) { size_t e = s.find('\n', i); if (e == std::string::npos) { v.push_back(s.substr(i)); break; } v.push_back(s.substr(i, e - i)); i = e + 1; }
  return v;
}

bool lineStart(const std::string &y, size_t p) { return p == 0 || y[p - 1] == '\n'; }
// re.search(r'^(\s*KEY:\s*).*$', y, re.M) -> [value start, line end)
bool fieldAt(const std::string &y, const std::string &key, size_t &vs, size_t &ve, size_t &colon) {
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

void setField(std::string &y, const std::string &key, const std::string &val) {
  size_t vs, ve, c;
  if (!fieldAt(y, key, vs, ve, c)) fail("stage", "GLVC template has no " + key);
  y.replace(vs, ve - vs, val);
}
// glvc_splice.section: ^KEY:.*\n then lines that are empty or start with a space, each with its \n
bool section(const std::string &y, const std::string &key, size_t &a, size_t &z) {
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
std::vector<std::pair<std::string, std::string>> blocks(const std::string &sec) {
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

std::string hex(uint64_t v, int w) { char b[32]; snprintf(b, sizeof b, "0x%0*llX", w, (unsigned long long)v); return b; }

// dp_template.cta_reg_targets
// resident warps and CTAs per SM: 48 and 24 on Ada and Blackwell, 48 and 16 on Ampere (sm_86), 32 and 16 on Turing (CUDA
// programming guide, compute capabilities); 64K registers on all
std::vector<unsigned> ctaRegTargets(unsigned threads, const std::string &arch) {
  const bool turing = arch.find("TURING") != std::string::npos, ampere = arch.find("AMPERE") != std::string::npos;
  unsigned warps = threads ? (threads + 31) / 32 : 1; if (!warps) warps = 1;
  unsigned n = std::max(1u, std::min(turing || ampere ? 16u : 24u, (turing ? 32 : 48) / warps));
  std::vector<unsigned> r;
  for (unsigned k = 1; k <= n; ++k) { unsigned part = (warps * k + 3) / 4; r.push_back(std::min(255u, (16384 / (32 * part)) / 8 * 8)); }
  return r;
}

// a card before Hopper: Turing, Ampere or Ada (--arch names it; empty is the templates' own, the RTX 50)
static bool preHopper(const std::string &arch) {
  return arch.find("TURING") != std::string::npos || arch.find("AMPERE") != std::string::npos || arch.find("ADA") != std::string::npos;
}

std::string build(const Ctx &X, const std::string &bc, const Opts &o) {
  // the static tables of the translator are never destroyed: exit() would tear them down under the pipeline warm-up
  static const auto &stage = *new const std::map<std::string, std::pair<const char *, int>>{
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
    static const auto &mode = *new const std::map<std::string, int>{{"point", 0}, {"line", 1}, {"triangle", 4}};
    auto m = mode.find(X.meshTopo); if (m == mode.end()) fail("stage", "GLVC writer: mesh topology " + X.meshTopo);
    setField(y, "outputVertices", std::to_string(X.meshNV)); setField(y, "outputPrimitives", std::to_string(X.meshNP));
    setField(y, "mode", std::to_string(m->second));
  }
  setField(y, "usesSubgroupInsts", tf(X.usesSubgroup)); setField(y, "usesFragmentDiscard", tf(X.usesDiscard));
  if (X.usesCooperativeMatrix) setField(y, "usesCooperativeMatrix", "true");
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
  // the RT cores' generation of the card: Turing 1, Ampere 2, Ada 3, Blackwell (the templates') 4
  const char *ttu = o.arch.find("TURING") != std::string::npos ? "1" : o.arch.find("AMPERE") != std::string::npos ? "2"
                  : o.arch.find("ADA") != std::string::npos ? "3" : "4";
  for (const char *s : {"dp", "cgopts"}) {
    size_t ta, tz, oa, oz;
    if (!section(dt, s, ta, tz)) fail("stage", std::string("device template has no ") + s);
    std::map<std::string, std::string> ob;
    if (section(y, s, oa, oz)) for (auto &b : blocks(y.substr(oa, oz - oa))) ob.insert(b);
    std::string text = s; text += ":";
    for (auto &b : blocks(dt.substr(ta, tz - ta))) {
      std::string v = b.second; const std::string &k = b.first;
      if ((k == "glvSOLIDVersion" || k == "canReplaceConstantDepth") && ob.count(k)) v = ob[k];
      // the texture header the driver writes for the card: Hopper's (TEXHEAD_V2) only from Hopper on; Turing, Ampere and
      // Ada have the one before (NVIDIA's open-gpu-doc: clc597tex.h, clc797tex.h and clc997tex.h have no V2; clcb97tex.h
      // adds it and clcd97tex.h, Blackwell, has only V2). The templates are the RTX 50's and say true
      else if (!strcmp(s, "dp") && k == "imageDescriptor" && preHopper(o.arch)) {
        const std::string t = "hopperTextureHeader: true";
        size_t at = v.find(t);
        if (at == std::string::npos) fail("stage", "device template: imageDescriptor without hopperTextureHeader: true");
        v.replace(at, t.size(), "hopperTextureHeader: false");
      }
      // resident warps per SM: 32 on Turing, 48 from Ampere to Blackwell (CUDA programming guide, as ctaRegTargets)
      else if (!strcmp(s, "dp") && k == "warpsPerSM" && o.arch.find("TURING") != std::string::npos) v = "  warpsPerSM:      " + hex(32, 8);
      // ray query: the RT cores' generation of sm_120 (4, as the driver's compile on the GPU; the compute template was
      // derived without a GPU and says 0, which compiles a traversal that hits nothing)
      else if (!strcmp(s, "dp") && k == "ttuGeneration" && bc.find("nv_rq_trace") != std::string::npos) v = std::string("  ttuGeneration:   ") + ttu;
      else if (!strcmp(s, "dp") && (k == "shaderModuleHash" || k == "appHash")) v = "  " + k + ": " + hex(k == "shaderModuleHash" ? h0 : h1, 16);
      else if (!strcmp(s, "cgopts") && k == "totalSharedMemory") v = "  totalSharedMemory: " + hex(shared, 8);
      else if (!strcmp(s, "cgopts") && (k == "numCtaRegTargets" || k == "ctaRegTargets") && model == 5) {
        size_t vs, ve, c; unsigned ls[3] = {1, 1, 1}; const char *names[3] = {"localSizeX", "localSizeY", "localSizeZ"};
        for (int i = 0; i < 3; ++i) { if (!fieldAt(y, names[i], vs, ve, c)) fail("stage", "no localSize"); ls[i] = (unsigned)std::stoul(y.substr(c + 1, ve - c - 1), nullptr, 0); }
        std::vector<unsigned> regs = ctaRegTargets(ls[0] * ls[1] * ls[2], o.arch);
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
  if (!o.arch.empty()) {   // the templates name the card they were taken on
    size_t vs, ve, c;
    if (!fieldAt(y, "archVariant", vs, ve, c)) fail("stage", "GLVC template has no archVariant");
    y.replace(c + 1, ve - c - 1, " " + o.arch);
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

}  // namespace a2n::glvcw
