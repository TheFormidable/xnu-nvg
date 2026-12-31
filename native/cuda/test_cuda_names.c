/* Host test of the names NVIDIA's driver libraries answer to inside a program that uses CUDA. Engines written for Linux
 * open them by a bare name (llama.cpp and Strata do it for NVML), and macOS looks for one only in the program's own
 * rpath and among what it has already loaded. This program links one CUDA library and nothing else. No GPU.
 *   test_cuda_names LIBRARY FUNCTION...    LIBRARY is found, and has each FUNCTION (the one linked, that very one) */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
extern int LINKED(void *);
int main(int argc, char **argv)
{
    int bad = 0;
    void *volatile linked = (void *)LINKED;                /* the one library this program was built with */
    if (argc < 3 || !linked) return 2;
    if (!dlopen(argv[1], RTLD_LAZY | RTLD_NOLOAD)) printf("FAIL %s is not there as loaded: a program asks that way whether CUDA is in use\n", argv[1]), bad = 1;
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("FAIL %s\n", dlerror()); return 1; }
    for (int i = 2; i < argc; i++) {
        void *f = dlsym(h, argv[i]);
        if (!f) printf("FAIL %s has no %s\n", argv[1], argv[i]), bad = 1;
        else if (!strcmp(argv[i], TEXT(LINKED)) && f != linked) printf("FAIL %s: %s is not the one the program is linked with\n", argv[1], argv[i]), bad = 1;
    }
    if (!bad) printf("CUDA_DYLIB name %s PASS\n", argv[1]);
    return bad;
}
