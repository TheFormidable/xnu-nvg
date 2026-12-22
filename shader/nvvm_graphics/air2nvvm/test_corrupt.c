/* C-024: a corrupt or truncated AIR library must come back from air2nvvm_translate as AIR2NVVM_REFUSED with a
 * message (NVGMetal turns it into nil + NSError), never abort or exit the process. One process translates, in turn:
 * every truncation of a real AIR at 1/64 steps, random bytes, an empty metallib header, metallib headers whose
 * offsets point past the end, a bare bitcode magic, LLVM text that does not parse, an entry the AIR lacks, and the
 * corrupt files given after the entry (fixtures/metal-src/corrupt_attr.air: core.air with one attribute-group id
 * flipped, which made LLVM's reader end the process with "out of memory"). Each case must return; the good input must
 * still translate at the end (the library's state survived). Arbitrary bit flips are not part of it: LLVM's bitcode
 * reader does not promise to survive every malformed record (a flipped metadata record can still crash inside it).
 * usage: test_corrupt <good .air> <entry> [corrupt files...]    -> "corrupt: n cases, r refused, o ok, good ok" */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "air2nvvm_api.h"

static uint8_t *slurp(const char *p, size_t *len) {
  FILE *f = fopen(p, "rb");
  if (!f) { perror(p); exit(2); }
  fseek(f, 0, SEEK_END); *len = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*len ? *len : 1);
  if (fread(d, 1, *len, f) != *len) exit(2);
  fclose(f);
  return d;
}
static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }
static int n, refused, ok;
static void one(const uint8_t *d, size_t len, const char *const *argv, int argc) {
  struct air2nvvm_out o;
  int rc = air2nvvm_translate(len ? d : (const uint8_t *)"", len ? len : 1, argc, argv, &o);
  n++;
  if (rc == AIR2NVVM_OK) ok++;
  else if (rc == AIR2NVVM_REFUSED || rc == AIR2NVVM_BAD_ARGS) {
    refused++;
    if (rc == AIR2NVVM_REFUSED && (!o.error || !*o.error)) { fprintf(stderr, "refused without a message (case %d)\n", n); exit(1); }
  } else { fprintf(stderr, "unexpected code %d (case %d)\n", rc, n); exit(1); }
  air2nvvm_out_free(&o);
}
int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: test_corrupt <good .air> <entry> [corrupt files...]\n"); return 2; }
  size_t len;
  uint8_t *good = slurp(argv[1], &len), *b = malloc(4096);
  const char *a[] = {"--entry", argv[2], "--local-size", "32,1,1"};
  for (int k = 1; k < 64; k++) one(good, len * (size_t)k / 64, a, 4);                       /* truncations */
  for (int k = 3; k < argc; k++) { size_t l; uint8_t *c = slurp(argv[k], &l); one(c, l, a, 4); free(c); }
  for (int c = 0; c < 16; c++) { for (size_t i = 0; i < 4096; i++) b[i] = (uint8_t)rnd(); one(b, 64 + rnd() % 4000, a, 4); }
  memset(b, 0, 4096); memcpy(b, "MTLB", 4); one(b, 4096, a, 4);                             /* empty metallib */
  for (int c = 0; c < 16; c++) {                                                        /* offsets past the end */
    memset(b, 0, 256); memcpy(b, "MTLB", 4);
    for (int i = 4; i < 256; i += 8) { uint64_t v = rnd(); memcpy(b + i, &v, 8); }
    one(b, 256, a, 4);
  }
  memcpy(b, "BC\xc0\xde", 4); one(b, 4, a, 4);                                            /* raw bitcode magic only */
  const char *txt = "define void @k( { ret void }\n";
  one((const uint8_t *)txt, strlen(txt), a, 4);
  const char *bad[] = {"--entry", "no_such_function"};
  one(good, len, bad, 2);
  int before = ok; one(good, len, a, 4);
  printf("corrupt: %d cases, %d refused, %d ok, good %s\n", n, refused, ok, ok > before ? "ok" : "REFUSED");
  return ok > before ? 0 : 1;
}
