/* SPDX-License-Identifier: Apache-2.0
 *
 * RMT conformance, first slice, for the legacy-v0 adapter (design 04 §7).
 *   Any host: the escape check refuses what is not on the allowlist (wrong escape, wrong size, too many cards).
 *   macOS (--hardware): read-only operations against the running NVRM.kext: open control and device, caps (selector 7,
 *   CHECK_VERSION, CARD_INFO), client index, one event read with timeout 0, and the adapter refusing a forbidden escape
 *   before the kernel sees it, and so does a map with an unknown flag or no length. Allocates no RM object, maps
 *   nothing, submits nothing.
 * Output: RMT_LEGACY PASS checks=N failures=0. */
#include "../include/rmt_abi.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(int argc, char **argv) {
    CHECK(rmt_legacy_escape_entry(210, 72) != NULL, "CHECK_VERSION 72 refused");
    CHECK(rmt_legacy_escape_entry(210, 71) == NULL, "CHECK_VERSION 71 accepted");
    CHECK(rmt_legacy_escape_entry(0x29, 16) != NULL, "FREE 16 refused");
    CHECK(rmt_legacy_escape_entry(0x99, 16) == NULL, "escape 0x99 accepted");
    CHECK(rmt_legacy_escape_entry(200, 72) && rmt_legacy_escape_entry(200, 72 * 128), "card info 1 or 128 refused");
    CHECK(!rmt_legacy_escape_entry(200, 72 * 129) && !rmt_legacy_escape_entry(200, 0) && !rmt_legacy_escape_entry(200, 100),
          "card info of a bad size accepted");
    int hardware = argc > 1 && !strcmp(argv[1], "--hardware");
#ifdef __APPLE__
    if (hardware) {
        const struct rmt_adapter *a = &rmt_legacy_v0;
        uintptr_t ctl = 0, dev = 0;
        int rc = a->open(NULL, 0, &ctl);
        CHECK(rc == 0, "open control: %d", rc);
        if (!rc) {
            struct rmt_caps caps;
            rc = a->caps(NULL, ctl, &caps);
            CHECK(rc == 0, "caps: %d", rc);
            if (!rc) {
                CHECK(caps.gpu_count == 1 && caps.pci_vendor == 0x10de, "gpu %u vendor %#x", caps.gpu_count, caps.pci_vendor);
                CHECK(caps.rm_version[0] != 0, "empty RM version");
                CHECK(caps.bits & RMT_CAP_TOKEN_MAP, "no token map bit (%#x)", caps.bits);
                printf("RMT_LEGACY_CAPS rm=%s pci=%04x:%04x bits=%#x\n", caps.rm_version, caps.pci_vendor, caps.pci_device, caps.bits);
            }
            uint8_t junk[16] = { 0 };
            CHECK(a->rm(NULL, ctl, 0x99, junk, sizeof junk) == EPERM, "forbidden escape not refused by the adapter");
            CHECK(a->rm(NULL, ctl, 210, junk, sizeof junk) == EPERM, "CHECK_VERSION of the wrong size not refused");
            rc = a->open(NULL, 1, &dev);
            CHECK(rc == 0, "open device: %d", rc);
            if (!rc) {
                uint32_t index = 0, count = 0, reason = 0;
                CHECK(a->client_index(NULL, dev, &index) == 0, "client index");
                CHECK(a->event_wait(NULL, dev, 0, 0, &count, &reason) == 0, "event read with timeout 0");
                CHECK(a->event_wait(NULL, dev, 0, 200000, &count, &reason) == EINVAL, "timeout above 100 ms accepted");
                uint64_t word = 0, address = 0;
                CHECK(rmt_legacy_caps_word(NULL, dev, &word) == 0 && (word & 1u), "caps word %#llx", (unsigned long long)word);
                /* Map refusals that never reach the kernel; nothing is mapped. */
                CHECK(a->map(NULL, dev, 0x80000001u, 4096, 0x80u, &address) == EINVAL && !address, "unknown map flag accepted");
                CHECK(a->map(NULL, dev, 0x80000001u, 0, 0, &address) == EINVAL && !address, "zero-length map accepted");
                CHECK(a->unmap(NULL, dev, 0x80000001u, 0, 4096) == EINVAL, "unmap of address 0 accepted");
                printf("RMT_LEGACY_DEVICE index=%u events=%u reason=%u caps_word=%#llx\n", index, count, reason,
                       (unsigned long long)word);
                CHECK(a->close(NULL, dev) == 0, "close device");
            }
            CHECK(a->close(NULL, ctl) == 0, "close control");
        }
    }
#endif
    printf("RMT_LEGACY %s checks=%d failures=%d%s\n", failures ? "FAIL" : "PASS", checks, failures,
           hardware ? "" : " (allowlist only; --hardware on the Mac for the kernel checks)");
    return failures ? 1 : 0;
}
