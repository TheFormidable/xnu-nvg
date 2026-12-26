/* SPDX-License-Identifier: GPL-3.0-only
 *
 * vkapps_probe: G5 on the GPU without installing anything. Opens libnvg_vkapps.dylib as an ICD by path (no Khronos loader,
 * no manifest), makes a VK_EXT_metal_surface surface on a CAMetalLayer, a swapchain, clears each image to its own colour
 * and presents it, then checks the layer shows the last colour, pixel for pixel. No window: the layer's contents are read.
 *   vkapps_probe PATH/libnvg_vkapps.dylib [frames]
 * Build (macOS): clang -fno-objc-arc -I VULKAN_INCLUDE native/wsi/vkapps_probe.m -framework Foundation -framework QuartzCore \
 *   -framework IOSurface -o vkapps_probe */
#define VK_USE_PLATFORM_METAL_EXT 1
#include <vulkan/vulkan.h>
#import <Foundation/Foundation.h>
#import <QuartzCore/QuartzCore.h>
#include <IOSurface/IOSurface.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (c) { printf("ok   "); } else { printf("FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)
#define W 64
#define H 48

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s libnvg_vkapps.dylib [frames]\n", argv[0]); return 2; }
        const int frames = argc > 2 ? atoi(argv[2]) : 6;
        void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        if (!h) { printf("VKAPPS_PROBE FAIL dlopen: %s\n", dlerror()); return 1; }
        VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
        PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
        if (!neg || !gipa) { printf("VKAPPS_PROBE FAIL not an ICD\n"); return 1; }
        uint32_t ver = 5;
        CHECK(neg(&ver) == VK_SUCCESS, "negotiate (interface %u)", ver);
#define IP(n) PFN_##n n = (PFN_##n)gipa(inst, #n)
        VkInstance inst = VK_NULL_HANDLE;
        IP(vkCreateInstance);
        const char *iext[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_METAL_SURFACE_EXTENSION_NAME };
        VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "vkapps-probe", 1, NULL, 0, VK_API_VERSION_1_3 };
        VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 2, iext };
        VkResult r = vkCreateInstance(&ici, NULL, &inst);
        CHECK(r == VK_SUCCESS, "instance with VK_KHR_surface + VK_EXT_metal_surface (%d)", r);
        if (r) goto out;
        {
            IP(vkEnumeratePhysicalDevices); IP(vkGetPhysicalDeviceProperties); IP(vkGetPhysicalDeviceQueueFamilyProperties);
            IP(vkCreateDevice); IP(vkGetDeviceProcAddr); IP(vkCreateMetalSurfaceEXT); IP(vkGetPhysicalDeviceSurfaceSupportKHR);
            IP(vkGetPhysicalDeviceSurfaceCapabilitiesKHR); IP(vkGetPhysicalDeviceSurfacePresentModesKHR);
            uint32_t n = 1; VkPhysicalDevice pd;
            r = vkEnumeratePhysicalDevices(inst, &n, &pd);
            CHECK((r == VK_SUCCESS || r == VK_INCOMPLETE) && n >= 1, "physical device (%d)", r);
            if (n < 1) goto out;
            VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd, &pp);
            printf("info device %s\n", pp.deviceName);
            uint32_t nq = 0; vkGetPhysicalDeviceQueueFamilyProperties(pd, &nq, NULL);
            VkQueueFamilyProperties qf[16]; if (nq > 16) nq = 16; vkGetPhysicalDeviceQueueFamilyProperties(pd, &nq, qf);
            uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < nq && fam == UINT32_MAX; i++) if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) fam = i;
            CAMetalLayer *layer = [CAMetalLayer layer];
            layer.drawableSize = CGSizeMake(W, H); layer.bounds = CGRectMake(0, 0, W, H);
            VkMetalSurfaceCreateInfoEXT mci = { VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT, NULL, 0, layer };
            VkSurfaceKHR surf = VK_NULL_HANDLE;
            r = vkCreateMetalSurfaceEXT(inst, &mci, NULL, &surf);
            CHECK(r == VK_SUCCESS, "metal surface (%d)", r);
            VkBool32 sup = 0; vkGetPhysicalDeviceSurfaceSupportKHR(pd, fam, surf, &sup);
            CHECK(sup, "queue family %u presents", fam);
            VkSurfaceCapabilitiesKHR caps; vkGetPhysicalDeviceSurfaceCapabilitiesKHR(pd, surf, &caps);
            uint32_t npm = 8; VkPresentModeKHR pm[8]; vkGetPhysicalDeviceSurfacePresentModesKHR(pd, surf, &npm, pm);
            printf("info images %u..%u, %u present modes:", caps.minImageCount, caps.maxImageCount, npm);
            for (uint32_t i = 0; i < npm; i++) printf(" %d", pm[i]);
            printf("\n");
            /* VK_NV_low_latency2 takes the app's swapchain, which is not one of NVIDIA's: without Smooth Motion (which
             * answers it itself) it must not be offered, or a game with Reflex crashes inside the driver */
            if (!getenv("NVPRESENT_ENABLE_SMOOTH_MOTION")) {
                IP(vkEnumerateDeviceExtensionProperties);
                uint32_t ne = 0; vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, NULL);
                VkExtensionProperties *e = calloc(ne ? ne : 1, sizeof *e); vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, e);
                int listed = 0; for (uint32_t i = 0; i < ne; i++) listed |= !strcmp(e[i].extensionName, VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
                free(e);
                CHECK(!listed, "VK_NV_low_latency2 not offered (%u extensions)", ne);
                CHECK(!gipa(inst, "vkSetLatencySleepModeNV") && !gipa(inst, "vkLatencySleepNV"), "no latency entry points");
            }
            float prio = 1;
            VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
            const char *dext[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
            VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &qci, 0, NULL, 1, dext, NULL };
            VkDevice dev; r = vkCreateDevice(pd, &dci, NULL, &dev);
            CHECK(r == VK_SUCCESS, "device with VK_KHR_swapchain (%d)", r);
            if (r) goto out;
#define DP(n) PFN_##n n = (PFN_##n)vkGetDeviceProcAddr(dev, #n)
            DP(vkGetDeviceQueue); DP(vkCreateSwapchainKHR); DP(vkGetSwapchainImagesKHR); DP(vkAcquireNextImageKHR);
            DP(vkQueuePresentKHR); DP(vkCreateCommandPool); DP(vkAllocateCommandBuffers); DP(vkBeginCommandBuffer);
            DP(vkCmdPipelineBarrier); DP(vkCmdClearColorImage); DP(vkEndCommandBuffer); DP(vkQueueSubmit);
            DP(vkCreateSemaphore); DP(vkCreateFence); DP(vkWaitForFences); DP(vkResetFences); DP(vkDeviceWaitIdle);
            DP(vkDestroySwapchainKHR); DP(vkResetCommandBuffer);
            VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
            VkSwapchainCreateInfoKHR sci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, NULL, 0, surf, 3, VK_FORMAT_B8G8R8A8_UNORM,
                VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, { W, H }, 1, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
                VK_PRESENT_MODE_FIFO_KHR, VK_TRUE, VK_NULL_HANDLE };
            VkSwapchainKHR sw; r = vkCreateSwapchainKHR(dev, &sci, NULL, &sw);
            CHECK(r == VK_SUCCESS, "swapchain %ux%u (%d)", W, H, r);
            if (r) goto out;
            uint32_t ni = 0; vkGetSwapchainImagesKHR(dev, sw, &ni, NULL);
            VkImage im[8]; if (ni > 8) ni = 8; vkGetSwapchainImagesKHR(dev, sw, &ni, im);
            VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, fam };
            VkCommandPool pool; vkCreateCommandPool(dev, &cpi, NULL, &pool);
            VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
            VkCommandBuffer cb; vkAllocateCommandBuffers(dev, &cai, &cb);
            VkSemaphoreCreateInfo smi = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
            VkSemaphore acq, ren; vkCreateSemaphore(dev, &smi, NULL, &acq); vkCreateSemaphore(dev, &smi, NULL, &ren);
            VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
            VkFence fe; vkCreateFence(dev, &fci, NULL, &fe);
            static const float col[4][4] = { { 1, 0, 0, 1 }, { 0, 1, 0, 1 }, { 0, 0, 1, 1 }, { 1, 1, 0, 1 } };
            int last = -1, bad = 0;
            for (int f = 0; f < frames && !bad; f++) {
                uint32_t idx; r = vkAcquireNextImageKHR(dev, sw, UINT64_MAX, acq, VK_NULL_HANDLE, &idx);
                if (r) { CHECK(0, "acquire frame %d (%d)", f, r); bad = 1; break; }
                vkResetCommandBuffer(cb, 0);
                VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
                vkBeginCommandBuffer(cb, &bi);
                VkImageSubresourceRange rg = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
                VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im[idx], rg };
                vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
                VkClearColorValue cv; memcpy(cv.float32, col[f % 4], sizeof cv.float32);
                vkCmdClearColorImage(cb, im[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cv, 1, &rg);
                b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = 0;
                b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b);
                vkEndCommandBuffer(cb);
                VkPipelineStageFlags ws = VK_PIPELINE_STAGE_TRANSFER_BIT;
                VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 1, &acq, &ws, 1, &cb, 1, &ren };
                vkResetFences(dev, 1, &fe);
                if ((r = vkQueueSubmit(q, 1, &si, fe))) { CHECK(0, "submit frame %d (%d)", f, r); bad = 1; break; }
                VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, NULL, 1, &ren, 1, &sw, &idx, NULL };
                if ((r = vkQueuePresentKHR(q, &pi))) { CHECK(0, "present frame %d (%d)", f, r); bad = 1; break; }
                vkWaitForFences(dev, 1, &fe, VK_TRUE, UINT64_MAX);
                last = f;
            }
            CHECK(!bad && last == frames - 1, "%d frames acquired, cleared and presented", frames);
            vkDeviceWaitIdle(dev);
            /* the copies of the presented images reach the layer on the next acquires (as an app's next frames would) */
            for (uint32_t k = 0; k < ni; k++) { uint32_t idx; if (vkAcquireNextImageKHR(dev, sw, UINT64_MAX, VK_NULL_HANDLE, fe, &idx) == VK_SUCCESS) { vkWaitForFences(dev, 1, &fe, VK_TRUE, UINT64_MAX); vkResetFences(dev, 1, &fe); } }
            [CATransaction flush];
            id c = layer.contents;
            for (CALayer *k in layer.sublayers) if ([k.name isEqualToString:@"xnu-nvg.vkapps"]) c = k.contents;   /* where the driver puts its frames */
            CHECK(c && CFGetTypeID((__bridge CFTypeRef)c) == IOSurfaceGetTypeID(), "the layer shows an IOSurface");
            if (c && CFGetTypeID((__bridge CFTypeRef)c) == IOSurfaceGetTypeID() && last >= 0) {
                IOSurfaceRef s = (__bridge IOSurfaceRef)c;
                IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
                const uint8_t *p = IOSurfaceGetBaseAddress(s); size_t row = IOSurfaceGetBytesPerRow(s);
                const float *want = col[last % 4]; int wrong = 0;
                for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
                    const uint8_t *px = p + y * row + x * 4;   /* BGRA */
                    if (px[2] != (uint8_t)(want[0] * 255) || px[1] != (uint8_t)(want[1] * 255) || px[0] != (uint8_t)(want[2] * 255)) wrong++;
                }
                IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
                CHECK(wrong == 0, "the last frame's colour on the layer: %d of %d pixels wrong (first 0x%08x)", wrong, W * H, *(const uint32_t *)p);
            }
            vkDestroySwapchainKHR(dev, sw, NULL);
        }
    out:
        printf("VKAPPS_PROBE %s %d/%d\n", fails ? "FAIL" : "PASS", checks - fails, checks);
        return fails ? 1 : 0;
    }
}
