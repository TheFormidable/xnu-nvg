/* x86-64 ELF fixture for tests/test_unwind_bridge.cpp: two frames with ordinary
 * DWARF CFI and no imports. Built with clang -target x86_64-linux-gnu and
 * ld.lld --eh-frame-hdr; the entry point is the e_entry of the ELF header. */
typedef int (*nvg_raise_fn)(void *);
__attribute__((noinline)) static int inner(nvg_raise_fn raise_fn,void *e,volatile int *trail){
    *trail+=1;
    int rc=raise_fn(e);
    *trail+=100;   /* only reached when the raise returned: nothing caught it */
    return rc;
}
int nvg_fixture_entry(nvg_raise_fn raise_fn,void *e,volatile int *trail){
    int rc=inner(raise_fn,e,trail);
    *trail+=1000;
    return rc;
}
