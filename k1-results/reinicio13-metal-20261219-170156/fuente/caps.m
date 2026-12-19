#import <Metal/Metal.h>
#include <stdio.h>
#define Y(b) ((b)?"YES":"NO")
int main(){@autoreleasepool{
 id<MTLDevice> d=MTLCreateSystemDefaultDevice(); if(!d){puts("sin device");return 1;}
 printf("device %s\n",d.name.UTF8String);
 printf("Metal3 %s\nCommon3 %s\nMac2 %s\n",Y([d supportsFamily:MTLGPUFamilyMetal3]),Y([d supportsFamily:MTLGPUFamilyCommon3]),Y([d supportsFamily:MTLGPUFamilyMac2]));
 printf("argumentBuffersSupport Tier%d\n",(int)d.argumentBuffersSupport+1);
 for(int s=2;s<=8;s*=2) printf("sampleCount%d %s\n",s,Y([d supportsTextureSampleCount:s]));
 printf("vertexAmplification2 %s\n",Y([d supportsVertexAmplificationCount:2]));
 printf("programmableSamplePositions %s\n",Y(d.areProgrammableSamplePositionsSupported));
 printf("dynamicLibraries %s\n",Y(d.supportsDynamicLibraries));
}return 0;}
