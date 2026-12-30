/* SPDX-License-Identifier: GPL-3.0-only
 * Black box of nvgfb_rot_sizes (docs/reescritura/nvgfb_rotsizes.md) on stand-ins of the few IOKit classes it uses
 * (reference counted: the address sanitizer reports what is not released). */
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

typedef uint32_t UInt32;
struct OSObject {
    int refs = 1;
    virtual ~OSObject() {}
    void retain() { refs++; }
    void release() { if (!--refs) delete this; }
};
struct OSData : OSObject {
    std::vector<uint8_t> b;
    static OSData *withBytes(const void *p, unsigned n) { OSData *d = new OSData; d->b.assign((const uint8_t *)p, (const uint8_t *)p + n); return d; }
};
struct OSArray : OSObject {
    std::vector<OSObject *> v;
    static OSArray *withObjects(const OSObject **o, unsigned n) { OSArray *a = new OSArray; for (unsigned i = 0; i < n; i++) { OSObject *x = const_cast<OSObject *>(o[i]); x->retain(); a->v.push_back(x); } return a; }
    ~OSArray() override { for (OSObject *o : v) o->release(); }
};
struct OSDictionary : OSObject {
    std::map<std::string, OSObject *> m;
    ~OSDictionary() override { for (auto &e : m) e.second->release(); }
    OSObject *getObject(const char *k) const { auto i = m.find(k); return i == m.end() ? nullptr : i->second; }
    void setObject(const char *k, OSObject *o) { o->retain(); removeObject(k); m[k] = o; }
    void removeObject(const char *k) { auto i = m.find(k); if (i != m.end()) { i->second->release(); m.erase(i); } }
    static OSDictionary *withDictionary(const OSDictionary *s) { OSDictionary *d = new OSDictionary; for (auto &e : s->m) d->setObject(e.first.c_str(), e.second); return d; }
};
#define OSDynamicCast(T, o) dynamic_cast<T *>(o)
struct IORegistryEntry {
    OSObject *attrs = nullptr;
    int sets = 0;
    OSObject *copyProperty(const char *k) { if (std::strcmp(k, "IODisplayAttributes") || !attrs) return nullptr; attrs->retain(); return attrs; }
    void setProperty(const char *k, OSObject *o) { if (std::strcmp(k, "IODisplayAttributes")) return; o->retain(); if (attrs) attrs->release(); attrs = o; sets++; }
    const char *getName() const { return "display"; }
};
#define OSSwapHostToBigInt32(x) __builtin_bswap32(x)
enum { kDisplayModeValidForMirroringFlag = 0x00200000 };
#define FBLOG(...) ((void)0)
#include "../src/nvgfb_rotsizes.inc"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static OSArray *sizes(IORegistryEntry &d) { return OSDynamicCast(OSArray, OSDynamicCast(OSDictionary, d.attrs)->getObject("scale-resolutions")); }
static bool entry_is(IORegistryEntry &d, UInt32 w, UInt32 h)
{
    OSArray *a = sizes(d);
    if (!a || a->v.size() != 1) return false;
    OSData *od = OSDynamicCast(OSData, a->v[0]);
    const UInt32 e[5] = { __builtin_bswap32(w), __builtin_bswap32(h), __builtin_bswap32(3), 0, __builtin_bswap32(kDisplayModeValidForMirroringFlag) };
    return od && od->b.size() == sizeof e && !std::memcmp(od->b.data(), e, sizeof e);
}

int main()
{
    IORegistryEntry d;
    bool ours = false;
    CHECK(!nvgfb_rot_sizes(&d, 1, 1920, 1080, &ours) && !d.sets);              /* no attributes yet */
    OSDictionary *first = new OSDictionary;
    OSData *other = OSData::withBytes("x", 1);
    first->setObject("other", other); other->release();
    d.attrs = first;
    CHECK(nvgfb_rot_sizes(&d, 0, 1920, 1080, &ours) && !d.sets && !ours);      /* nothing to withdraw */
    CHECK(nvgfb_rot_sizes(&d, 1, 1920, 1080, &ours) && d.sets == 1 && ours && entry_is(d, 1920, 1080));
    CHECK(OSDynamicCast(OSDictionary, d.attrs)->getObject("other") != nullptr);
    CHECK(nvgfb_rot_sizes(&d, 3, 2560, 1440, &ours) && ours && entry_is(d, 2560, 1440));
    CHECK(nvgfb_rot_sizes(&d, 2, 2560, 1440, &ours) && !ours && !sizes(d));    /* axes not swapped: withdrawn */
    CHECK(nvgfb_rot_sizes(&d, 1, 1920, 1080, &ours) && ours);
    CHECK(nvgfb_rot_sizes(&d, 1, 0, 1080, &ours) && !ours && !sizes(d));       /* no size: withdrawn */
    const int sets = d.sets;
    OSData *mine = OSData::withBytes("y", 1);
    OSDynamicCast(OSDictionary, d.attrs)->setObject("scale-resolutions", mine); mine->release();
    CHECK(nvgfb_rot_sizes(&d, 0, 1920, 1080, &ours) && d.sets == sets);        /* not ours: left alone */
    CHECK(OSDynamicCast(OSDictionary, d.attrs)->getObject("scale-resolutions") == mine);
    d.attrs->release();
    std::printf("test_rotsizes: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
