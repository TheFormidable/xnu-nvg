/* CPU test of the interposer's splice on files: air2nvvm_hook.c's splice_glvc on our GLVC and a driver GLVC, written
 * to out.glvc, for comparison with the Python twins (glvc_splice.py, dp_template.py). No NVIDIA library involved.
 * usage: test_splice_cpu <ours.glvc> <driver.glvc> <what> <out.glvc> */
#include "air2nvvm_hook.c"

int main(int argc, char **argv) {
    if (argc != 5) { fprintf(stderr, "usage: %s <ours.glvc> <driver.glvc> <what> <out.glvc>\n", argv[0]); return 2; }
    size_t on, dn, n;
    unsigned char *o = read_file(argv[1], &on), *d = read_file(argv[2], &dn);
    struct glvc go, gd;
    if (!o || !d || glvc_parse(o, on, &go) || glvc_parse(d, dn, &gd)) { fprintf(stderr, "bad GLVC\n"); return 1; }
    struct shader s = {0};
    char note[512];
    unsigned char *r = splice_glvc(&go, &gd, &s, argv[3], &n, note, sizeof note);
    if (!r) { fprintf(stderr, "refused: %s\n", note); return 1; }
    write_file(argv[4], r, n);
    printf("%s\n", note);
    return 0;
}
