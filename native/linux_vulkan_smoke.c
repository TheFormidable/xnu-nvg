/* Real Vulkan loader smoke: instance, physical device, logical device,
 * 4KiB fill/submit/fence/readback. No WSI, no display, no shaders. */
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define LOG(...) do{fprintf(stderr,"NVG_VK ");fprintf(stderr,__VA_ARGS__);fputc('\n',stderr);fflush(stderr);}while(0)
#define VK(call) do{VkResult r=(call);LOG(#call " result=%d",r);if(r!=VK_SUCCESS)goto done;}while(0)
int main(void){
    VkInstance instance=VK_NULL_HANDLE;VkDevice dev=VK_NULL_HANDLE;
    VkBuffer buf=VK_NULL_HANDLE;VkDeviceMemory mem=VK_NULL_HANDLE;
    VkCommandPool pool=VK_NULL_HANDLE;VkFence fence=VK_NULL_HANDLE;
    VkPhysicalDevice *pd=NULL;VkQueueFamilyProperties *qf=NULL;void *mapped=NULL;
    VkPhysicalDevice gpu=VK_NULL_HANDLE;uint32_t count=0,qcount=0,family=UINT32_MAX;
    int exitcode=2,pending=0;
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.pApplicationName="xnu-nvg-reference",.apiVersion=VK_API_VERSION_1_0};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VK(vkCreateInstance(&ci,NULL,&instance));
    VK(vkEnumeratePhysicalDevices(instance,&count,NULL));
    if(!count||count>64)goto done;
    pd=calloc(count,sizeof(*pd));if(!pd)goto done;
    VK(vkEnumeratePhysicalDevices(instance,&count,pd));
    for(uint32_t i=0;i<count;i++){
        VkPhysicalDeviceProperties p;vkGetPhysicalDeviceProperties(pd[i],&p);
        LOG("physical vendor=0x%x device=0x%x api=0x%x",p.vendorID,p.deviceID,p.apiVersion);
        if(p.vendorID==0x10de&&p.deviceID==0x2d83){gpu=pd[i];break;}
    }
    if(!gpu){LOG("target_missing");goto done;}
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&qcount,NULL);
    if(!qcount||qcount>256)goto done;
    qf=calloc(qcount,sizeof(*qf));if(!qf)goto done;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&qcount,qf);
    for(uint32_t i=0;i<qcount;i++)if(qf[i].queueCount&&(qf[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)){family=i;break;}
    if(family==UINT32_MAX)goto done;
    float priority=1.0f;
    VkDeviceQueueCreateInfo qc={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=family,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo dc={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&qc};
    VK(vkCreateDevice(gpu,&dc,NULL,&dev));
    VkQueue queue;vkGetDeviceQueue(dev,family,0,&queue);
    VkBufferCreateInfo bc={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=4096,.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT,.sharingMode=VK_SHARING_MODE_EXCLUSIVE};
    VK(vkCreateBuffer(dev,&bc,NULL,&buf));
    VkMemoryRequirements mr;vkGetBufferMemoryRequirements(dev,buf,&mr);
    VkPhysicalDeviceMemoryProperties mp;vkGetPhysicalDeviceMemoryProperties(gpu,&mp);
    uint32_t mt=UINT32_MAX;
    for(uint32_t i=0;i<mp.memoryTypeCount;i++)if((mr.memoryTypeBits&(1u<<i))&&(mp.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)){mt=i;break;}
    if(mt==UINT32_MAX||mr.size>16*1024*1024)goto done;
    VkMemoryAllocateInfo ma={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.allocationSize=mr.size,.memoryTypeIndex=mt};
    VK(vkAllocateMemory(dev,&ma,NULL,&mem));VK(vkBindBufferMemory(dev,buf,mem,0));
    VK(vkMapMemory(dev,mem,0,VK_WHOLE_SIZE,0,&mapped));memset(mapped,0,4096);
    VkMappedMemoryRange range={.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,.memory=mem,.offset=0,.size=VK_WHOLE_SIZE};
    if(!(mp.memoryTypes[mt].propertyFlags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))VK(vkFlushMappedMemoryRanges(dev,1,&range));
    VkCommandPoolCreateInfo pc={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=family};
    VK(vkCreateCommandPool(dev,&pc,NULL,&pool));
    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo ca={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=pool,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1};
    VK(vkAllocateCommandBuffers(dev,&ca,&cmd));
    VkCommandBufferBeginInfo cb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK(vkBeginCommandBuffer(cmd,&cb));vkCmdFillBuffer(cmd,buf,0,4096,0x5a17c0de);
    VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,NULL,0,NULL);
    VK(vkEndCommandBuffer(cmd));
    VkFenceCreateInfo fc={.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};VK(vkCreateFence(dev,&fc,NULL,&fence));
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
    VK(vkQueueSubmit(queue,1,&si,fence));pending=1;
    VK(vkWaitForFences(dev,1,&fence,VK_TRUE,10000000000ULL));pending=0;
    if(!(mp.memoryTypes[mt].propertyFlags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))VK(vkInvalidateMappedMemoryRanges(dev,1,&range));
    for(unsigned i=0;i<1024;i++)if(((uint32_t*)mapped)[i]!=0x5a17c0de){LOG("readback_mismatch index=%u",i);goto done;}
    LOG("READBACK_PASS words=1024");exitcode=0;
done:
    /* On a timed-out submission, exit the isolated process rather than free in-flight objects. */
    if(!pending){
        if(mapped)vkUnmapMemory(dev,mem);
        if(fence)vkDestroyFence(dev,fence,NULL);
        if(pool)vkDestroyCommandPool(dev,pool,NULL);
        if(buf)vkDestroyBuffer(dev,buf,NULL);
        if(mem)vkFreeMemory(dev,mem,NULL);
        if(dev)vkDestroyDevice(dev,NULL);
        if(instance)vkDestroyInstance(instance,NULL);
    }
    free(qf);free(pd);return exitcode;
}
