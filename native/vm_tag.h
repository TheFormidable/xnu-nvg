#ifndef NVG_VM_TAG_H
#define NVG_VM_TAG_H
/* The Darwin VM tag (VM_MAKE_TAG, the application-specific range 240-255) of the guest's own anonymous memory and of the
 * reservations the facade leaves inside guest ranges. fd_vm_bridge.c replaces pages with MAP_FIXED only under it. */
#define NVG_VM_TAG 251
#endif
