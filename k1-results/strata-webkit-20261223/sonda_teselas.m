// SPDX-License-Identifier: Apache-2.0
// Teselas como las de WebKit: 6 posiciones x 2 IOSurfaces 512x512 escritas por CPU y puestas en CALayer.
// Comprueba (a) que la memoria de CPU no cambia sola entre dos escrituras y (b) que en pantalla no hay negro.
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <IOSurface/IOSurface.h>
#define N 6
#define S 512
static IOSurfaceRef surf[N][2]; static uint32_t sh[N][2][S*S]; static int shown[N];
static uint32_t gray(int v){ return 0xff000000u|(v<<16)|(v<<8)|v; }
static void pump(double s){ NSDate *d=[NSDate dateWithTimeIntervalSinceNow:s]; NSEvent *e; while((e=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:d inMode:NSDefaultRunLoopMode dequeue:YES])) [NSApp sendEvent:e]; }
int main(int argc,char**argv){ @autoreleasepool{
  int frames=argc>1?atoi(argv[1]):600, partial=argc>2?atoi(argv[2]):1; const char*out=argc>3?argv[3]:"cap.png";
  [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
  NSWindow *w=[[NSWindow alloc] initWithContentRect:NSMakeRect(40,120,3*S,2*S) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
  w.level=NSFloatingWindowLevel; NSView*v=w.contentView; v.wantsLayer=YES;
  CALayer*l[N];
  for(int t=0;t<N;t++){ for(int b=0;b<2;b++){
      surf[t][b]=IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth:@S,(id)kIOSurfaceHeight:@S,(id)kIOSurfaceBytesPerElement:@4,(id)kIOSurfacePixelFormat:@((uint32_t)'BGRA')});
      IOSurfaceLock(surf[t][b],0,NULL); uint32_t*p=IOSurfaceGetBaseAddress(surf[t][b]); size_t rw=IOSurfaceGetBytesPerRow(surf[t][b])/4;
      for(int y=0;y<S;y++)for(int x=0;x<S;x++) p[y*rw+x]=sh[t][b][y*S+x]=gray(100+t*20);
      IOSurfaceUnlock(surf[t][b],0,NULL); }
    l[t]=[CALayer layer]; l[t].frame=CGRectMake((t%3)*S,(t/3)*S,S,S); l[t].contentsScale=1; l[t].contents=(__bridge id)surf[t][0]; l[t].actions=@{@"contents":[NSNull null]}; [v.layer addSublayer:l[t]]; }
  [w orderFrontRegardless]; [NSApp activateIgnoringOtherApps:YES]; pump(1.0);
  long fwd=0,cpubad=0,cpublack=0,scrblack=0,caps=0;
  for(int f=0;f<frames;f++){ int t=rand()%N, b=shown[t]^1, o=shown[t]; int fresh=rand()%4==0, pur=rand()%8==0; uint32_t old;
    if(fresh){ CFRelease(surf[t][b]); surf[t][b]=IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth:@S,(id)kIOSurfaceHeight:@S,(id)kIOSurfaceBytesPerElement:@4,(id)kIOSurfacePixelFormat:@((uint32_t)'BGRA')}); }
    if(pur){ IOSurfaceSetPurgeable(surf[t][b],kIOSurfacePurgeableVolatile,&old); pump(0.02); IOSurfaceSetPurgeable(surf[t][b],kIOSurfacePurgeableNonVolatile,&old); if(old==kIOSurfacePurgeableEmpty){ puts("purgado"); fresh=1; } }
    static uint32_t tmp[S*S]; IOSurfaceLock(surf[t][o],kIOSurfaceLockReadOnly,NULL); { uint32_t*q=IOSurfaceGetBaseAddress(surf[t][o]); size_t rq=IOSurfaceGetBytesPerRow(surf[t][o])/4; for(int y=0;y<S;y++)memcpy(tmp+y*S,q+y*rq,S*4); }
    IOSurfaceUnlock(surf[t][o],kIOSurfaceLockReadOnly,NULL);
    for(int y=4;y<S;y+=16)for(int x=4;x<S;x+=16) if(tmp[y*S+x]!=sh[t][o][y*S+x]){ fwd++; }
    IOSurfaceLock(surf[t][b],0,NULL);
    uint32_t*p=IOSurfaceGetBaseAddress(surf[t][b]); size_t rw=IOSurfaceGetBytesPerRow(surf[t][b])/4;
    if(!fresh&&!pur) for(int y=4;y<S;y+=16)for(int x=4;x<S;x+=16) if(p[y*rw+x]!=sh[t][b][y*S+x]){ cpubad++; if(!(p[y*rw+x]&0xffffff))cpublack++; }
    for(int y=0;y<S;y++)for(int x=0;x<S;x++) p[y*rw+x]=sh[t][b][y*S+x]=tmp[y*S+x];
    int c=90+rand()%160, full=!partial||rand()%16==0, x0=full?0:rand()%(S-96), y0=full?0:rand()%(S-64), wd=full?S:96, ht=full?S:64;
    for(int y=y0;y<y0+ht;y++)for(int x=x0;x<x0+wd;x++) p[y*rw+x]=sh[t][b][y*S+x]=gray(c);
    IOSurfaceUnlock(surf[t][b],0,NULL);
    [CATransaction begin]; l[t].contents=(__bridge id)surf[t][b]; [CATransaction commit]; shown[t]=b; pump(0.016);
    if(f%50==49){ pump(0.3); NSTask*k=[NSTask launchedTaskWithExecutableURL:[NSURL fileURLWithPath:@"/usr/sbin/screencapture"] arguments:@[@"-x",@"-o",[NSString stringWithFormat:@"-l%ld",(long)w.windowNumber],@(out)] error:nil terminationHandler:nil]; [k waitUntilExit];
      NSBitmapImageRep*r=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:@(out)]]; if(!r)continue; caps++; long n=0;
      for(int y=8;y<r.pixelsHigh;y+=16)for(int x=8;x<r.pixelsWide;x+=16){ NSUInteger px[5]={0}; [r getPixel:px atX:x y:y]; if(px[0]<12&&px[1]<12&&px[2]<12)n++; }
      scrblack+=n; if(n){ printf("frame %d: %ld muestras negras en pantalla\n",f,n); [NSData.data writeToFile:@"x" atomically:NO]; [[NSFileManager defaultManager] copyItemAtPath:@(out) toPath:[NSString stringWithFormat:@"negro-%d.png",f] error:nil]; if(scrblack>2000)break; } } }
  printf("SONDA anterior_mal=%ld ",fwd); printf("frames=%d parcial=%d capturas=%ld cpu_cambiadas=%ld cpu_negras=%ld pantalla_negras=%ld\n",frames,partial,caps,cpubad,cpublack,scrblack);
}}
