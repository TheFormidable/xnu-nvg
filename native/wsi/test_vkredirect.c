/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of libnvg_vkredirect's decision (any OS):
 *   cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined native/wsi/nvg_vkredirect.c native/wsi/test_vkredirect.c -o /tmp/t && /tmp/t */
#include <stdio.h>
#include "nvg_vkredirect.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    /* what apps ship */
    CHECK(nvg_vkredirect_is_moltenvk("/private/var/folders/x/T/lwjgl_ike/3.4.3+4/x64/libMoltenVK.dylib"));
    CHECK(nvg_vkredirect_is_moltenvk("libMoltenVK.dylib"));
    CHECK(nvg_vkredirect_is_moltenvk("@rpath/libMoltenVK.dylib"));
    CHECK(nvg_vkredirect_is_moltenvk("/Applications/G.app/Contents/Frameworks/MoltenVK.framework/MoltenVK"));
    CHECK(nvg_vkredirect_is_moltenvk("@executable_path/../Frameworks/MoltenVK.framework/Versions/A/MoltenVK"));
    CHECK(nvg_vkredirect_is_moltenvk("MoltenVK.framework/MoltenVK"));
    /* what must pass through */
    CHECK(!nvg_vkredirect_is_moltenvk(NULL));
    CHECK(!nvg_vkredirect_is_moltenvk("MoltenVK"));
    CHECK(!nvg_vkredirect_is_moltenvk("/usr/lib/libSystem.B.dylib"));
    CHECK(!nvg_vkredirect_is_moltenvk("/usr/local/lib/libvulkan.1.dylib"));
    CHECK(!nvg_vkredirect_is_moltenvk("/x/NotMoltenVK.framework/MoltenVK"));
    CHECK(!nvg_vkredirect_is_moltenvk("/x/libMoltenVK.dylib.bak"));
    CHECK(!nvg_vkredirect_is_moltenvk("/x/MoltenVK.framework/Headers"));
    CHECK(!nvg_vkredirect_is_moltenvk(""));

    CHECK(nvg_vkredirect_excluded("# apps\njava\n", "java"));
    CHECK(nvg_vkredirect_excluded("  Foo Bar \r\n", "Foo Bar"));
    CHECK(!nvg_vkredirect_excluded("javax\n#java\n", "java"));
    CHECK(!nvg_vkredirect_excluded("java", ""));
    CHECK(!nvg_vkredirect_excluded(NULL, "java"));

    const char *mvk = "/t/libMoltenVK.dylib";
    struct nvg_vkredirect_env all = { 0, 0, 1, 1, 1 };
    CHECK(nvg_vkredirect_decide(&all, mvk) == NVG_VKREDIRECT_LOADER);
    CHECK(nvg_vkredirect_decide(&all, "/usr/lib/libz.dylib") == NVG_VKREDIRECT_PASS);
    struct nvg_vkredirect_env e = all; e.off = 1;
    CHECK(nvg_vkredirect_decide(&e, mvk) == NVG_VKREDIRECT_OFF);
    e = all; e.excluded = 1;
    CHECK(nvg_vkredirect_decide(&e, mvk) == NVG_VKREDIRECT_EXCLUDED);
    for (int i = 0; i < 3; i++) {
        e = all;
        if (i == 0) e.have_loader = 0;
        if (i == 1) e.have_manifest = 0;
        if (i == 2) e.have_facade = 0;
        CHECK(nvg_vkredirect_decide(&e, mvk) == NVG_VKREDIRECT_MISSING);
    }
    printf("%s test_vkredirect (%d fallos)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
