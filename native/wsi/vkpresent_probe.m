/* SPDX-License-Identifier: GPL-3.0-only
 *
 * vkpresent_probe: Smooth Motion on the GPU without installing anything, through the Khronos loader. A FIFO swapchain on
 * a CAMetalLayer (in a window with -w); each frame clears to a new colour at a fixed app rate. With NVIDIA's layer on,
 * nvg_vkapps (NVG_VKAPPS_STATS=1) must report about twice the frames this program presented.
 *   vkpresent_probe LOADER.dylib [frames [fps]] [-w]
 * with VK_DRIVER_FILES naming libnvg_vkapps.dylib, VK_IMPLICIT_LAYER_PATH holding nvg_vkpresent.json and
 * NVPRESENT_ENABLE_SMOOTH_MOTION=1.
 * Build: clang -fobjc-arc -I VULKAN_INCLUDE native/wsi/vkpresent_probe.m -framework Cocoa -framework QuartzCore -o vkpresent_probe */
#define VK_USE_PLATFORM_METAL_EXT 1
#include <vulkan/vulkan.h>
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>

#ifndef PW
#define PW 640
#define PH 360
#endif
#define OK(x) do { VkResult r_ = (x); if (r_ < 0) { printf("VKPRESENT_PROBE FAIL %d at line %d: %s\n", r_, __LINE__, #x); return 1; } } while (0)

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s loader.dylib [frames [fps]] [-w]\n", argv[0]); return 2; }
        const int window = !strcmp(argv[argc - 1], "-w");
        const int frames = argc > 2 && atoi(argv[2]) ? atoi(argv[2]) : 240, fps = argc > 3 && atoi(argv[3]) ? atoi(argv[3]) : 30;
        void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        if (!h) { printf("VKPRESENT_PROBE FAIL dlopen: %s\n", dlerror()); return 1; }
        PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vkGetInstanceProcAddr");
#define IP(n) PFN_##n n = (PFN_##n)gipa(inst, #n)
        VkInstance inst = VK_NULL_HANDLE;
        IP(vkCreateInstance);
        const char *iext[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_METAL_SURFACE_EXTENSION_NAME };
        VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "vkpresent-probe", 1, NULL, 0, VK_API_VERSION_1_3 };
        VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 2, iext };
        OK(vkCreateInstance(&ici, NULL, &inst));
        CAMetalLayer *layer = [CAMetalLayer layer];
        layer.bounds = CGRectMake(0, 0, PW, PH); layer.contentsScale = 1;
        layer.drawableSize = CGSizeMake(PW, PH);
        if (window) {
            [NSApplication sharedApplication];
            NSWindow *win = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, PW, PH) styleMask:NSWindowStyleMaskTitled
                                                          backing:NSBackingStoreBuffered defer:NO];
            win.contentView.layer = layer; win.contentView.wantsLayer = YES;
            [win orderFrontRegardless];
        }
        IP(vkCreateMetalSurfaceEXT); IP(vkEnumeratePhysicalDevices); IP(vkCreateDevice); IP(vkGetDeviceProcAddr);
        VkMetalSurfaceCreateInfoEXT sci = { VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT, NULL, 0, layer };
        VkSurfaceKHR surf;
        OK(vkCreateMetalSurfaceEXT(inst, &sci, NULL, &surf));
        uint32_t n = 1;
        VkPhysicalDevice pd;
        OK(vkEnumeratePhysicalDevices(inst, &n, &pd));
        const float prio = 1;
        VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, 0, 1, &prio };
        const char *dext[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
        VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &qci, 0, NULL, 1, dext };
        VkDevice dev;
        OK(vkCreateDevice(pd, &dci, NULL, &dev));
#define DP(n) PFN_##n n = (PFN_##n)vkGetDeviceProcAddr(dev, #n)
        DP(vkGetDeviceQueue); DP(vkCreateSwapchainKHR); DP(vkGetSwapchainImagesKHR); DP(vkCreateCommandPool);
        DP(vkAllocateCommandBuffers); DP(vkBeginCommandBuffer); DP(vkEndCommandBuffer); DP(vkCmdPipelineBarrier);
        DP(vkCmdClearColorImage); DP(vkCreateSemaphore); DP(vkCreateFence); DP(vkWaitForFences); DP(vkResetFences);
        DP(vkAcquireNextImageKHR); DP(vkQueueSubmit); DP(vkQueuePresentKHR); DP(vkDeviceWaitIdle);
        DP(vkDestroySwapchainKHR);
        VkQueue q;
        vkGetDeviceQueue(dev, 0, 0, &q);
        VkSwapchainCreateInfoKHR sc = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, NULL, 0, surf, 3, VK_FORMAT_B8G8R8A8_UNORM,
            VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, { PW, PH }, 1, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
            VK_PRESENT_MODE_FIFO_KHR, VK_TRUE, VK_NULL_HANDLE };
        VkSwapchainKHR sw;
        OK(vkCreateSwapchainKHR(dev, &sc, NULL, &sw));
        VkImage img[16];
        uint32_t ni = 16;
        OK(vkGetSwapchainImagesKHR(dev, sw, &ni, img));
        printf("swapchain %u images\n", ni);
        VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0 };
        VkCommandPool pool;
        OK(vkCreateCommandPool(dev, &pci, NULL, &pool));
        VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        VkCommandBuffer cb;
        OK(vkAllocateCommandBuffers(dev, &cai, &cb));
        VkSemaphoreCreateInfo smi = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        VkSemaphore acq[16], done[16];
        for (uint32_t i = 0; i < ni; i++) { OK(vkCreateSemaphore(dev, &smi, NULL, &acq[i])); OK(vkCreateSemaphore(dev, &smi, NULL, &done[i])); }
        VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
        VkFence fence;
        OK(vkCreateFence(dev, &fci, NULL, &fence));
        const CFTimeInterval t0 = CACurrentMediaTime();
        int sent = 0;
        for (int f = 0; f < frames; f++) {
            OK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull));
            uint32_t idx;
            VkSemaphore as = acq[f % ni];
            OK(vkAcquireNextImageKHR(dev, sw, 5000000000ull, as, VK_NULL_HANDLE, &idx));
            OK(vkResetFences(dev, 1, &fence));
            VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
            OK(vkBeginCommandBuffer(cb, &bi));
            VkImageSubresourceRange rg = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img[idx], rg };
            vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
            const float t = (f % 120) / 120.0f;
            VkClearColorValue c = { { t, 0.25f, 1 - t, 1 } };
            vkCmdClearColorImage(cb, img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &c, 1, &rg);
            b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = 0;
            b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b);
            OK(vkEndCommandBuffer(cb));
            VkPipelineStageFlags st = VK_PIPELINE_STAGE_TRANSFER_BIT;
            VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 1, &as, &st, 1, &cb, 1, &done[idx] };
            OK(vkQueueSubmit(q, 1, &si, fence));
            VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, NULL, 1, &done[idx], 1, &sw, &idx, NULL };
            OK(vkQueuePresentKHR(q, &pi));
            sent++;
            if (window) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate date]];
            const CFTimeInterval next = t0 + (double)(f + 1) / fps;
            const CFTimeInterval now = CACurrentMediaTime();
            if (next > now) usleep((useconds_t)((next - now) * 1e6));
        }
        const double sec = CACurrentMediaTime() - t0;
        OK(vkDeviceWaitIdle(dev));
        vkDestroySwapchainKHR(dev, sw, NULL);
        printf("VKPRESENT_PROBE PASS app presented %d in %.2f s (%.1f/s)\n", sent, sec, sent / sec);
    }
    return 0;
}
