/*
 * K-UVM U3: the XnuNvgUVM connection contract (src/nvxnu_uvm_conn.c) against 2508c38b:docs/historico/diseno/K-UVM-nvgrm.md §6 and the
 * calls native/uvm_fd.c makes. The nvxnu_uvm_* backend here is a test-only recorder: it notes each call and returns
 * what the test asks. It is not UVM and nothing here stands for a GPU.
 *
 *   cc -std=c11 -Wall -Wextra -Werror -I include src/nvxnu_uvm_conn.c host/test_uvm_conn.c -o test_uvm_conn
 */
#include "nvxnu_uvm.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int open_err, bind_rc, opened, released, binds, ioctls;
static long ioctl_rc;
static void *bound_task;
static int bound_fd = -1;
static unsigned int last_cmd;
static unsigned long long last_addr;
static char token;

int nvxnu_uvm_start(void) { return 0; }
void nvxnu_uvm_stop(void) { }
void *nvxnu_uvm_open(int *err)
{
    if (open_err) {
        *err = open_err;
        return 0;
    }
    opened++;
    return &token;
}
int nvxnu_uvm_bind_fd(void *file, void *task, int fd)
{
    assert(file == &token);
    binds++;
    if (bind_rc)
        return bind_rc;
    bound_task = task;
    bound_fd = fd;
    return 0;
}
long nvxnu_uvm_ioctl(void *file, unsigned int cmd, unsigned long long uaddr)
{
    assert(file == &token);
    ioctls++;
    last_cmd = cmd;
    last_addr = uaddr;
    return ioctl_rc;
}
static int mmaps, munmaps;
static unsigned long long mm_last[4];
long nvxnu_uvm_mmap(void *file, unsigned long long addr, unsigned long long len, unsigned int prot,
                    unsigned long long offset)
{
    assert(file == &token);
    mmaps++;
    mm_last[0] = addr; mm_last[1] = len; mm_last[2] = prot; mm_last[3] = offset;
    return addr == 0 ? -22 : 0;
}
long nvxnu_uvm_munmap(void *file, unsigned long long addr, unsigned long long len)
{
    assert(file == &token);
    munmaps++;
    mm_last[0] = addr; mm_last[1] = len;
    return 0;
}
static int faults;
long nvxnu_uvm_fault(void *file, unsigned long long addr, int write)
{
    assert(file == &token);
    faults++;
    mm_last[0] = addr; mm_last[1] = (unsigned long long)write;
    return addr == 0x1000 ? -14 : 0;
}
void nvxnu_uvm_release(void *file)
{
    assert(file == &token);
    released++;
}

int main(void)
{
    struct nvxnu_uvm_conn c;
    unsigned long long in[2] = {0, 0}, out[2] = {0, 0};
    int task_marker;

    /* open failure passes the backend's errno through and leaves nothing open */
    open_err = -19;
    assert(nvxnu_uvm_conn_open(&c, &task_marker) == -19 && c.file == 0);
    assert(nvxnu_uvm_conn_call(&c, 0x30000001u, in, 1, out, 1) == NVXNU_UVMC_NOT_OPEN && ioctls == 0);
    nvxnu_uvm_conn_close(&c);
    assert(released == 0);
    open_err = 0;

    assert(nvxnu_uvm_conn_open(&c, &task_marker) == 0 && opened == 1 && c.fd == -1);

    /* SET_FD: exactly one scalar in, none out, a non-negative int, once */
    in[0] = 7;
    assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_SET_FD, in, 1, out, 1) == NVXNU_UVMC_BAD_ARGUMENT);
    assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_SET_FD, in, 0, 0, 0) == NVXNU_UVMC_BAD_ARGUMENT);
    in[0] = 0x80000000ull;
    assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_SET_FD, in, 1, 0, 0) == NVXNU_UVMC_BAD_ARGUMENT);
    assert(binds == 0);
    bind_rc = -12;
    in[0] = 7;
    assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_SET_FD, in, 1, 0, 0) == NVXNU_UVMC_NO_MEMORY && c.fd == -1);
    bind_rc = -5;
    assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_SET_FD, in, 1, 0, 0) == NVXNU_UVMC_ERROR && c.fd == -1);
    bind_rc = 0;
    assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_SET_FD, in, 1, 0, 0) == NVXNU_UVMC_OK);
    assert(c.fd == 7 && bound_fd == 7 && bound_task == &task_marker);
    in[0] = 8;
    assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_SET_FD, in, 1, 0, 0) == NVXNU_UVMC_BUSY && c.fd == 7);

    /* an ioctl: the command is the selector, the address goes through untouched, the result comes back as is */
    binds = 0;
    in[0] = 0x7ff000001000ull;
    ioctl_rc = 0;
    assert(nvxnu_uvm_conn_call(&c, 0x30000001u, in, 1, out, 1) == NVXNU_UVMC_OK && out[0] == 0);
    assert(last_cmd == 0x30000001u && last_addr == 0x7ff000001000ull && ioctls == 1);
    ioctl_rc = -22;  /* UVM's own error is the call's result, not a transport error */
    assert(nvxnu_uvm_conn_call(&c, 75, in, 1, out, 1) == NVXNU_UVMC_OK && (long long)out[0] == -22);
    assert(last_cmd == 75 && ioctls == 2);
    /* an unknown command still goes to nvidia-uvm, which answers it as Linux would */
    ioctl_rc = -25;
    assert(nvxnu_uvm_conn_call(&c, 0x1234u, in, 1, out, 1) == NVXNU_UVMC_OK && (long long)out[0] == -25);
    assert(ioctls == 3);
    /* wrong scalar counts never reach UVM */
    assert(nvxnu_uvm_conn_call(&c, 37, in, 0, out, 1) == NVXNU_UVMC_BAD_ARGUMENT);
    assert(nvxnu_uvm_conn_call(&c, 37, in, 2, out, 1) == NVXNU_UVMC_BAD_ARGUMENT);
    assert(nvxnu_uvm_conn_call(&c, 37, in, 1, out, 0) == NVXNU_UVMC_BAD_ARGUMENT);
    assert(ioctls == 3 && binds == 0);

    /* MMAP: four scalars in, one out, prot an unsigned int; MUNMAP: two in, one out; never an ioctl */
    {
        unsigned long long m[4] = {0x406e00000ull, 0x200000, 3, 0x406e00000ull};
        assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_MMAP, m, 4, out, 1) == NVXNU_UVMC_OK && out[0] == 0);
        assert(mmaps == 1 && mm_last[0] == m[0] && mm_last[1] == m[1] && mm_last[2] == 3 && mm_last[3] == m[3]);
        assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_MMAP, m, 3, out, 1) == NVXNU_UVMC_BAD_ARGUMENT);
        assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_MMAP, m, 4, out, 0) == NVXNU_UVMC_BAD_ARGUMENT);
        m[2] = 0x100000000ull;
        assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_MMAP, m, 4, out, 1) == NVXNU_UVMC_BAD_ARGUMENT && mmaps == 1);
        m[0] = 0; m[2] = 3;
        assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_MMAP, m, 4, out, 1) == NVXNU_UVMC_OK && (long long)out[0] == -22);
        m[0] = 0x406e00000ull;
        assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_MUNMAP, m, 2, out, 1) == NVXNU_UVMC_OK && out[0] == 0);
        assert(munmaps == 1 && mm_last[0] == m[0] && mm_last[1] == m[1]);
        assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_MUNMAP, m, 4, out, 1) == NVXNU_UVMC_BAD_ARGUMENT);
        /* FAULT: two in (addr, write 0 or 1), one out; never an ioctl */
        {
            unsigned long long fa[2] = { 0x33c000123ull, 1 };
            int before = ioctls;
            assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_FAULT, fa, 2, out, 1) == NVXNU_UVMC_OK && out[0] == 0);
            assert(faults == 1 && mm_last[0] == 0x33c000123ull && mm_last[1] == 1 && ioctls == before);
            fa[1] = 2;
            assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_FAULT, fa, 2, out, 1) == NVXNU_UVMC_BAD_ARGUMENT);
            fa[1] = 0;
            assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_FAULT, fa, 1, out, 1) == NVXNU_UVMC_BAD_ARGUMENT && faults == 1);
            fa[0] = 0x1000;
            assert(nvxnu_uvm_conn_call(&c, NVXNU_UVM_SELECTOR_FAULT, fa, 2, out, 1) == NVXNU_UVMC_OK && (long long)out[0] == -14);
        }
        assert(ioctls == 3 && munmaps == 1 && mmaps == 2);
    }

    /* release once; calls after it find no file */
    nvxnu_uvm_conn_close(&c);
    nvxnu_uvm_conn_close(&c);
    assert(released == 1);
    assert(nvxnu_uvm_conn_call(&c, 37, in, 1, out, 1) == NVXNU_UVMC_NOT_OPEN && ioctls == 3);

    printf("test_uvm_conn: PASS\n");
    return 0;
}
