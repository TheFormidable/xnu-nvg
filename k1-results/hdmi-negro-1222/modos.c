#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
int main(int c, char **v){ CGDirectDisplayID d=CGMainDisplayID(); CFDictionaryRef o=NULL;
 const void *k[]={kCGDisplayShowDuplicateLowResolutionModes}; const void *val[]={kCFBooleanTrue};
 o=CFDictionaryCreate(NULL,k,val,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
 CFArrayRef a=CGDisplayCopyAllDisplayModes(d,o); CGDisplayModeRef cur=CGDisplayCopyDisplayMode(d);
 printf("current %zux%zu @%.2f\n",CGDisplayModeGetWidth(cur),CGDisplayModeGetHeight(cur),CGDisplayModeGetRefreshRate(cur));
 for(CFIndex i=0;i<CFArrayGetCount(a);i++){CGDisplayModeRef m=(CGDisplayModeRef)CFArrayGetValueAtIndex(a,i);
  printf("%ld: %zux%zu px %zux%zu @%.2f usable %d\n",(long)i,CGDisplayModeGetWidth(m),CGDisplayModeGetHeight(m),CGDisplayModeGetPixelWidth(m),CGDisplayModeGetPixelHeight(m),CGDisplayModeGetRefreshRate(m),CGDisplayModeIsUsableForDesktopGUI(m));}
 if(c>1){int i=atoi(v[1]); CGDisplayModeRef m=(CGDisplayModeRef)CFArrayGetValueAtIndex(a,i); CGDisplayConfigRef cf; CGBeginDisplayConfiguration(&cf); CGConfigureDisplayWithDisplayMode(cf,d,m,NULL); printf("set %d -> %d\n",i,CGCompleteDisplayConfiguration(cf,kCGConfigurePermanently));}
 return 0;}
