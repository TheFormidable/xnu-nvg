#include <CoreVideo/CoreVideo.h>
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <unistd.h>
#include <mach/mach_time.h>
static volatile int n; static double gaps[2000]; static uint64_t last; static mach_timebase_info_data_t tb;
static CVReturn cb(CVDisplayLinkRef l, const CVTimeStamp *now, const CVTimeStamp *out, CVOptionFlags f, CVOptionFlags *fo, void *c){
    uint64_t t=mach_absolute_time(); if(last&&n<2000) gaps[n]=(t-last)*tb.numer/tb.denom/1e6; last=t; n++; return kCVReturnSuccess; }
int main(void){ mach_timebase_info(&tb); CVDisplayLinkRef l; CGDirectDisplayID d=CGMainDisplayID();
  CVDisplayLinkCreateWithCGDisplay(d,&l); CVTime p=CVDisplayLinkGetNominalOutputVideoRefreshPeriod(l);
  CGDisplayModeRef m=CGDisplayCopyDisplayMode(d);
  printf("mode refresh %.2f Hz, nominal period %lld/%d = %.2f Hz, actual %.3f ms\n", CGDisplayModeGetRefreshRate(m), p.timeValue, p.timeScale, p.timeValue? (double)p.timeScale/p.timeValue:0, CVDisplayLinkGetActualOutputVideoRefreshPeriod(l)*1e3);
  CVDisplayLinkSetOutputCallback(l,cb,0); CVDisplayLinkStart(l); sleep(5); CVDisplayLinkStop(l);
  int k=n<2000?n:2000; double mx=0,s=0; int over=0; for(int i=1;i<k;i++){s+=gaps[i]; if(gaps[i]>mx)mx=gaps[i]; if(gaps[i]>20)over++;}
  printf("callbacks %d in 5 s = %.1f/s, mean gap %.2f ms, max %.2f ms, gaps>20ms %d, actual %.3f ms\n", n, n/5.0, k>1?s/(k-1):0, mx, over, CVDisplayLinkGetActualOutputVideoRefreshPeriod(l)*1e3);
  return 0; }
