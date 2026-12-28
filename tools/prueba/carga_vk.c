/* SPDX-License-Identifier: GPL-3.0-only
 * carga_vk: fills the card's memory through a Vulkan loader and checks every word of it, round after round. Each round
 * writes a value per block, moves every block onto the next one with the GPU's copy engine and reads all of it back.
 *   carga_vk LOADER [--porcentaje P (85) | --mib N | --dejar MiB] [--bloque MiB (256)] [--segundos S (60)]
 * --dejar fills everything but that much of the card (for whoever else is using it), two blocks at least.
 * Exit 0 = CARGA_VK PASS, 1 = CARGA_VK FAIL (a wrong word, or the driver refused or hung), 2 = no Vulkan here.
 * -DCARGA_VK_ROMPER (host test only) changes one word, which the run must catch. */
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PIEZA (16u << 20)
#define TOPE 512
#define OK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { printf("CARGA_VK FAIL VkResult %d en %s\n", r_, #x); return 1; } } while (0)
#define F(n) PFN_##n n = (PFN_##n)gipa(inst, #n)

static double ahora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static uint32_t tipo(const VkPhysicalDeviceMemoryProperties *m, uint32_t bits, VkMemoryPropertyFlags f)
{
    for (uint32_t i = 0; i < m->memoryTypeCount; i++)
        if ((bits & (1u << i)) && (m->memoryTypes[i].propertyFlags & f) == f) return i;
    return UINT32_MAX;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("uso: carga_vk LOADER [--porcentaje P | --mib N | --dejar MiB] [--bloque MiB] [--segundos S]\n"); return 2; }
    uint64_t pct = 85, mib = 0, dejar = 0, bloque = 256; double segundos = 60;
    for (int i = 2; i + 1 < argc; i += 2) {
        const uint64_t v = strtoull(argv[i + 1], NULL, 10);
        if (!strcmp(argv[i], "--porcentaje")) pct = v;
        else if (!strcmp(argv[i], "--mib")) mib = v;
        else if (!strcmp(argv[i], "--dejar")) dejar = v;
        else if (!strcmp(argv[i], "--bloque")) bloque = v;
        else if (!strcmp(argv[i], "--segundos")) segundos = (double)v;
    }
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("CARGA_VK sin Vulkan: %s\n", dlerror()); return 2; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vkGetInstanceProcAddr");
    if (!gipa) { printf("CARGA_VK sin Vulkan: no es un cargador\n"); return 2; }
    PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "carga_vk", .apiVersion = VK_API_VERSION_1_1 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst;
    if (vkCreateInstance(&ici, NULL, &inst) != VK_SUCCESS) { printf("CARGA_VK sin Vulkan: vkCreateInstance\n"); return 2; }
    F(vkEnumeratePhysicalDevices); F(vkGetPhysicalDeviceProperties); F(vkGetPhysicalDeviceMemoryProperties);
    F(vkGetPhysicalDeviceQueueFamilyProperties); F(vkCreateDevice); F(vkGetDeviceProcAddr);
    VkPhysicalDevice pds[8], pd; uint32_t n = 8;
    if (vkEnumeratePhysicalDevices(inst, &n, pds) < 0 || !n) { printf("CARGA_VK sin Vulkan: ningún dispositivo\n"); return 2; }
    pd = pds[0];
    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(pds[i], &p);
        if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { pd = pds[i]; break; }
    }
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    uint32_t nq = 16, fam = 0; VkQueueFamilyProperties qf[16]; vkGetPhysicalDeviceQueueFamilyProperties(pd, &nq, qf);
    while (fam < nq && !(qf[fam].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))) fam++;
    float prio = 0.5f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = fam, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
    VkDevice dev; OK(vkCreateDevice(pd, &dci, NULL, &dev));
#define D(n) PFN_##n n = (PFN_##n)vkGetDeviceProcAddr(dev, #n)
    D(vkGetDeviceQueue); D(vkCreateBuffer); D(vkDestroyBuffer); D(vkGetBufferMemoryRequirements); D(vkAllocateMemory);
    D(vkBindBufferMemory); D(vkMapMemory); D(vkCreateCommandPool); D(vkAllocateCommandBuffers); D(vkBeginCommandBuffer);
    D(vkEndCommandBuffer); D(vkCmdFillBuffer); D(vkCmdCopyBuffer); D(vkCmdPipelineBarrier); D(vkQueueSubmit);
    D(vkCreateFence); D(vkWaitForFences); D(vkResetFences);
    VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);

    const uint32_t local = tipo(&mp, ~0u, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    const uint64_t monton = mp.memoryHeaps[mp.memoryTypes[local].heapIndex].size;
    const VkDeviceSize tam = bloque << 20;
    uint64_t quiero = mib ? mib / bloque : monton / 100 * pct / tam;
    if (dejar) quiero = monton > dejar << 20 && (monton - (dejar << 20)) / tam > 2 ? (monton - (dejar << 20)) / tam : 2;
    if (quiero > TOPE) quiero = TOPE;
    VkBuffer b[TOPE]; uint32_t nb = 0;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = tam,
                               .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    while (nb < quiero) {   /* as much as the driver gives: a nearly full card is the point */
        if (vkCreateBuffer(dev, &bci, NULL, &b[nb]) != VK_SUCCESS) break;
        VkMemoryRequirements mr; vkGetBufferMemoryRequirements(dev, b[nb], &mr);
        VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
                                     .memoryTypeIndex = tipo(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
        VkDeviceMemory m;
        if (vkAllocateMemory(dev, &mai, NULL, &m) != VK_SUCCESS || vkBindBufferMemory(dev, b[nb], m, 0) != VK_SUCCESS) {
            vkDestroyBuffer(dev, b[nb], NULL); break;
        }
        nb++;
    }
    if (nb < 2) { printf("CARGA_VK FAIL solo %u bloques de %llu MiB\n", nb, (unsigned long long)bloque); return 1; }

    bci.size = PIEZA;
    VkBuffer st; OK(vkCreateBuffer(dev, &bci, NULL, &st));
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(dev, st, &mr);
    const VkMemoryPropertyFlags hv = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t ht = tipo(&mp, mr.memoryTypeBits, hv | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);   /* uncached reads are far too slow */
    if (ht == UINT32_MAX) ht = tipo(&mp, mr.memoryTypeBits, hv);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = ht };
    VkDeviceMemory sm; OK(vkAllocateMemory(dev, &mai, NULL, &sm)); OK(vkBindBufferMemory(dev, st, sm, 0));
    uint32_t *w; OK(vkMapMemory(dev, sm, 0, PIEZA, 0, (void **)&w));

    VkCommandPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                    .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = fam };
    VkCommandPool pool; OK(vkCreateCommandPool(dev, &pci, NULL, &pool));
    VkCommandBufferAllocateInfo cai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cb; OK(vkAllocateCommandBuffers(dev, &cai, &cb));
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fe; OK(vkCreateFence(dev, &fci, NULL, &fe));
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    VkMemoryBarrier ba = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                           .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_HOST_READ_BIT };
#define BARRERA() vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &ba, 0, NULL, 0, NULL)
#define ENVIAR() do { OK(vkEndCommandBuffer(cb)); OK(vkQueueSubmit(q, 1, &si, fe)); \
        OK(vkWaitForFences(dev, 1, &fe, VK_TRUE, 60000000000ull)); OK(vkResetFences(dev, 1, &fe)); } while (0)

    const double t0 = ahora(); uint32_t vuelta = 0;
    do {
        vuelta++;
        OK(vkBeginCommandBuffer(cb, &bi));
        for (uint32_t i = 0; i < nb; i++) vkCmdFillBuffer(cb, b[i], 0, tam, vuelta << 16 | (i + 1));
        BARRERA();
        for (uint32_t i = nb - 1; i > 0; i--) {   /* last first: block i ends with block i-1's value */
            const VkBufferCopy r = { 0, 0, tam };
            vkCmdCopyBuffer(cb, b[i - 1], b[i], 1, &r);
            BARRERA();
        }
#ifdef CARGA_VK_ROMPER
        vkCmdFillBuffer(cb, b[1], 20, 4, 0xdeadbeefu);
        BARRERA();
#endif
        ENVIAR();
        for (uint32_t i = 0; i < nb; i++) {
            const uint32_t esperado = vuelta << 16 | (i ? i : 1);
            for (VkDeviceSize o = 0; o < tam; o += PIEZA) {
                const VkBufferCopy r = { o, 0, tam - o < PIEZA ? tam - o : PIEZA };
                OK(vkBeginCommandBuffer(cb, &bi));
                vkCmdCopyBuffer(cb, b[i], st, 1, &r);
                BARRERA();
                ENVIAR();
                for (VkDeviceSize k = 0; k < r.size / 4; k++)
                    if (w[k] != esperado) {
                        printf("CARGA_VK FAIL bloque %u palabra %llu: leído %08x, esperado %08x (vuelta %u)\n", i,
                               (unsigned long long)(o / 4 + k), w[k], esperado, vuelta);
                        return 1;
                    }
            }
        }
    } while (ahora() - t0 < segundos);
    printf("CARGA_VK PASS vueltas=%u MiB=%llu (memoria de la tarjeta %llu MiB)\n", vuelta, (unsigned long long)(nb * bloque),
           (unsigned long long)(monton >> 20));
    return 0;
}
