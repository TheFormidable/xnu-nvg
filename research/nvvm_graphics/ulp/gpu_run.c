/* GPU side of the ULP probe (Mac, RTX 5050, NVIDIA's proprietary ICD in process): one probe kernel per process, from
 * a pipeline binary (make_blobs.sh: our NVuc, no SPIR-V module, no compiler, no hook; the path of pb4..pb6 / P8 of
 * pb/test_pipeline_binary.c with the same layout: storage buffers at bindings 0 and 1, the 12-word dispatch region in
 * push constants, local size 64).
 *
 *   gpu_run <libnvg_vulkan.dylib> <blob prefix> <in file> <out file> [reps]
 *
 * <in file> is float[3n] (cpu_run --inputs: a, b, c of every case); the kernel writes d[3n + g] = fn(d[g], d[n + g],
 * d[2n + g]) and n comes from the file size. The n outputs go to <out file> (float[n]) for cpu_run --eval, which
 * judges them with the same code as the CPU run. Then <reps> more dispatches (default 20) of the same pipeline in one
 * command buffer, timed on the host around submit + fence: a cost comparison between the Metal-precision kernel and
 * the bare MUFU one (_a), not a benchmark.
 *
 * Read-only use of the public Vulkan API; the input buffer is never written by the kernel. Any failed submission or
 * fence exits 3 at once (without freeing what the GPU may still use), like the pb probes.
 */
#define _GNU_SOURCE   /* clock_gettime under -std=c11 on Linux (the cloud build check); no effect on macOS */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define FAIL(...) do { printf("ULP FAIL " __VA_ARGS__); printf("\n"); fflush(stdout); return 2; } while (0)
#define UNCERTAIN(...) do { printf("ULP UNCERTAIN " __VA_ARGS__); printf("\n"); fflush(stdout); _exit(3); } while (0)
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void *load(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb"); if (!f) return NULL;
  fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
  void *p = l > 0 ? malloc((size_t)l) : NULL;
  if (!p || fread(p, 1, (size_t)l, f) != (size_t)l) { free(p); fclose(f); return NULL; }
  fclose(f); *n = (size_t)l; return p;
}

int main(int argc, char **argv) {
  setvbuf(stdout, NULL, _IONBF, 0);
  if (argc < 5) { fprintf(stderr, "usage: gpu_run <icd> <blob prefix> <in> <out> [reps]\n"); return 2; }
  const char *lib = argv[1], *prefix = argv[2], *inPath = argv[3], *outPath = argv[4];
  unsigned reps = argc > 5 ? (unsigned)strtoul(argv[5], NULL, 0) : 20;
  size_t inBytes = 0, kn = 0, dn = 0; char path[1024];
  float *in = load(inPath, &inBytes);
  if (!in || inBytes % 12) FAIL("read %s", inPath);
  uint32_t n = (uint32_t)(inBytes / 12);
  if (n % 64) FAIL("n=%u is not a multiple of 64", n);
  snprintf(path, sizeof path, "%s.key", prefix); void *kb = load(path, &kn);
  snprintf(path, sizeof path, "%s.bin", prefix); void *db = load(path, &dn);
  if (!kb || !db || kn > VK_MAX_PIPELINE_BINARY_KEY_SIZE_KHR) FAIL("read %s.{key,bin}", prefix);

  void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
  if (!h) FAIL("dlopen %s", dlerror());
  VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
  PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
  if (!neg || !gipa) FAIL("exports");
  uint32_t v = 5; VkResult r = neg(&v);
  if (r) FAIL("negotiate %d", r);
  VkInstance inst = VK_NULL_HANDLE;
  PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
  VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-ulp", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
  VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
  if (!CreateInstance || (r = CreateInstance(&ici, NULL, &inst)) || !inst) FAIL("vkCreateInstance %d", r);
#define I(n) PFN_vk##n n = (PFN_vk##n)gipa(inst, "vk" #n); if (!n) FAIL("missing vk" #n);
  I(EnumeratePhysicalDevices) I(GetPhysicalDeviceProperties2) I(GetPhysicalDeviceQueueFamilyProperties)
  I(GetPhysicalDeviceMemoryProperties) I(CreateDevice) I(GetDeviceProcAddr)
  uint32_t pdn = 0; EnumeratePhysicalDevices(inst, &pdn, NULL);
  VkPhysicalDevice pd; if (pdn != 1) FAIL("physical count %u", pdn);
  EnumeratePhysicalDevices(inst, &pdn, &pd);
  VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
  VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv };
  GetPhysicalDeviceProperties2(pd, &p2);
  if (p2.properties.vendorID != 0x10de || p2.properties.deviceID != 0x2d83 || drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY)
    FAIL("not the proprietary NVIDIA driver on the RTX 5050");
  VkPhysicalDeviceMemoryProperties mp; GetPhysicalDeviceMemoryProperties(pd, &mp);
  uint32_t qn = 8; VkQueueFamilyProperties qf[8]; GetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
  uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { fam = i; break; }
  if (fam == UINT32_MAX) FAIL("no compute family");
  VkPhysicalDevicePipelineBinaryFeaturesKHR pbf_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR, NULL, VK_TRUE };
  VkPhysicalDeviceMaintenance5FeaturesKHR m5_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR, &pbf_on, VK_TRUE };
  const char *exts[2] = { "VK_KHR_maintenance5", "VK_KHR_pipeline_binary" };
  float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
  VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &m5_on, 0, 1, &qci, 0, NULL, 2, exts, NULL };
  VkDevice dev; if ((r = CreateDevice(pd, &dci, NULL, &dev)) || !dev) FAIL("vkCreateDevice %d", r);
#define D(n) PFN_vk##n n = (PFN_vk##n)GetDeviceProcAddr(dev, "vk" #n); if (!n) FAIL("missing vk" #n);
  D(GetDeviceQueue) D(CreateBuffer) D(GetBufferMemoryRequirements) D(AllocateMemory) D(BindBufferMemory) D(MapMemory)
  D(CreateCommandPool) D(AllocateCommandBuffers) D(BeginCommandBuffer) D(EndCommandBuffer) D(CmdBindPipeline)
  D(CmdBindDescriptorSets) D(CmdPushConstants) D(CmdDispatch) D(CmdPipelineBarrier) D(CreateFence) D(QueueSubmit)
  D(WaitForFences) D(DestroyFence) D(ResetFences) D(CreateDescriptorSetLayout) D(CreatePipelineLayout) D(CreateDescriptorPool)
  D(AllocateDescriptorSets) D(UpdateDescriptorSets) D(CreateComputePipelines) D(CreatePipelineBinariesKHR)
  VkQueue q; GetDeviceQueue(dev, fam, 0, &q);

  /* one host-visible buffer: d (4n floats) at 0, q = {n} after it at a 64 KiB-aligned offset */
  VkDeviceSize dBytes = (VkDeviceSize)n * 16, qOff = (dBytes + 65535) & ~(VkDeviceSize)65535, total = qOff + 256;
  VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, total, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, 0, 0, NULL };
  VkBuffer buf; if (CreateBuffer(dev, &bi, NULL, &buf)) FAIL("buffer");
  VkMemoryRequirements req; GetBufferMemoryRequirements(dev, buf, &req);
  uint32_t mt = UINT32_MAX;
  for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
    if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & 6) == 6) { mt = i; break; }
  VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, mt };
  VkDeviceMemory mem; uint8_t *ptr;
  if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &mem) || BindBufferMemory(dev, buf, mem, 0) ||
      MapMemory(dev, mem, 0, total, 0, (void **)&ptr)) FAIL("buffer memory");
  float *d = (float *)ptr;
  memcpy(d, in, inBytes);
  memset(d + 3 * (size_t)n, 0xff, (size_t)n * 4);     /* NaN pattern: an output the kernel never wrote is visible */
  uint32_t *qv = (uint32_t *)(ptr + qOff); qv[0] = n; qv[1] = qv[2] = qv[3] = 0;

  VkDescriptorSetLayoutBinding b[2] = { { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
                                        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL } };
  VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 2, b };
  VkDescriptorSetLayout dsl; if (CreateDescriptorSetLayout(dev, &dlci, NULL, &dsl)) FAIL("set layout");
  VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 48 };
  VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &dsl, 1, &pcr };
  VkPipelineLayout pl; if (CreatePipelineLayout(dev, &plci, NULL, &pl)) FAIL("pipeline layout");
  VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 };
  VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &ps };
  VkDescriptorPool dpool; if (CreateDescriptorPool(dev, &dpci, NULL, &dpool)) FAIL("descriptor pool");
  VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dpool, 1, &dsl };
  VkDescriptorSet set; if (AllocateDescriptorSets(dev, &dsai, &set)) FAIL("descriptor set");
  VkDescriptorBufferInfo d0 = { buf, 0, dBytes }, d1 = { buf, qOff, 256 };
  VkWriteDescriptorSet w[2] = {
    { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &d0, NULL },
    { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &d1, NULL } };
  UpdateDescriptorSets(dev, 2, w, 0, NULL);

  /* the pipeline from the binary alone */
  VkPipelineBinaryKeyKHR k = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR, NULL, (uint32_t)kn };
  memcpy(k.key, kb, kn);
  VkPipelineBinaryDataKHR dd = { dn, db };
  VkPipelineBinaryKeysAndDataKHR kd = { 1, &k, &dd };
  VkPipelineBinaryKHR bin = VK_NULL_HANDLE;
  VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 1, &bin };
  VkPipelineBinaryCreateInfoKHR bc = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
  if ((r = CreatePipelineBinariesKHR(dev, &bc, NULL, &hi))) FAIL("binary from %s rc=%d", prefix, r);
  VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, 1, &bin };
  VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, &pbi, 0,
    { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, VK_NULL_HANDLE, "main", NULL },
    pl, VK_NULL_HANDLE, -1 };
  VkPipeline pipe;
  if ((r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe))) FAIL("pipeline from %s rc=%d", prefix, r);

  VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
  VkCommandPool pool; if (CreateCommandPool(dev, &pci, NULL, &pool)) FAIL("command pool");
  VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 2 };
  VkCommandBuffer cmd[2]; if (AllocateCommandBuffers(dev, &cai, cmd)) FAIL("command buffers");
  uint32_t region[12] = { n, 1, 1, 0, 0, 0, 0, 0, 0, n / 64, 1, 1 };   /* threads and groups per grid; zero bases */
  VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
  for (int c = 0; c < 2; c++) {
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
    BeginCommandBuffer(cmd[c], &cbi);
    CmdBindPipeline(cmd[c], VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    CmdBindDescriptorSets(cmd[c], VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, NULL);
    CmdPushConstants(cmd[c], pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof region, region);
    for (unsigned i = 0; i < (c ? reps : 1); i++) CmdDispatch(cmd[c], n / 64, 1, 1);
    CmdPipelineBarrier(cmd[c], VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    EndCommandBuffer(cmd[c]);
  }
  VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
  VkFence fence; if (CreateFence(dev, &fci, NULL, &fence)) FAIL("fence");
  VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd[0], 0, NULL };
  if ((r = QueueSubmit(q, 1, &si, fence))) UNCERTAIN("submit %d", r);
  if ((r = WaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull))) UNCERTAIN("fence %d", r);
  uint32_t unwritten = 0;
  for (uint32_t i = 0; i < n; i++) { uint32_t u; memcpy(&u, d + 3 * (size_t)n + i, 4); unwritten += u == 0xffffffffu; }
  FILE *f = fopen(outPath, "wb");
  if (!f || fwrite(d + 3 * (size_t)n, 4, n, f) != n || fclose(f)) FAIL("write %s", outPath);
  double ms = 0;
  if (reps) {
    ResetFences(dev, 1, &fence);
    si.pCommandBuffers = &cmd[1];
    double t0 = now_ms();
    if ((r = QueueSubmit(q, 1, &si, fence))) UNCERTAIN("submit %d", r);
    if ((r = WaitForFences(dev, 1, &fence, VK_TRUE, 10000000000ull))) UNCERTAIN("fence %d", r);
    ms = (now_ms() - t0) / reps;
  }
  printf("ULP %s n=%u unwritten=%u ms_per_dispatch=%.4f reps=%u\n", prefix, n, unwritten, ms, reps);
  /* the objects go with the process; nothing is in flight here */
  return unwritten ? 1 : 0;
}
