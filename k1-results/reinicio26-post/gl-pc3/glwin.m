// glwin: NSOpenGLView (layer-backed) draws N frames alternating colours, then a known colour; times swaps; reads the window
#define GL_SILENCE_DEPRECATION
#import <Cocoa/Cocoa.h>
#import <OpenGL/gl.h>
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
int main(int argc,char**argv){@autoreleasepool{
 int N=argc>1?atoi(argv[1]):300;
 [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
 NSRect r=NSMakeRect(100,100,640,480);
 NSWindow*w=[[NSWindow alloc]initWithContentRect:r styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
 NSOpenGLPixelFormatAttribute at[]={NSOpenGLPFADoubleBuffer,NSOpenGLPFAAccelerated,NSOpenGLPFAColorSize,24,0};
 NSOpenGLPixelFormat*pf=[[NSOpenGLPixelFormat alloc]initWithAttributes:at];
 w.releasedWhenClosed=NO;
 NSView*v=[[NSView alloc]initWithFrame:NSMakeRect(0,0,640,480)];
 [v setWantsLayer:YES]; [v setWantsBestResolutionOpenGLSurface:NO];
 [w setContentView:v]; [w makeKeyAndOrderFront:nil];
 for(int i=0;i<20;i++) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
 NSOpenGLContext*c=[[NSOpenGLContext alloc]initWithFormat:pf shareContext:nil]; [c setView:v]; [c makeCurrentContext]; GLint one=1; [c setValues:&one forParameter:NSOpenGLContextParameterSwapInterval];
 printf("GLWIN renderer=%s version=%s\n",glGetString(GL_RENDERER),glGetString(GL_VERSION));
 double t0=now();
 for(int i=0;i<N;i++){ glViewport(0,0,640,480); glClearColor(i&1?1:0,0,i&1?0:1,1); glClear(GL_COLOR_BUFFER_BIT); [c flushBuffer];
   if((i&15)==0)[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0]]; }
 double dt=now()-t0;
 for(int k=0;k<3;k++){ glClearColor(0,1,0,1); glClear(GL_COLOR_BUFFER_BIT); [c flushBuffer]; }
 for(int i=0;i<25;i++) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
 printf("GLWIN frames=%d fps=%.1f ms=%.3f glError=0x%x\n",N,N/dt,dt*1000/N,glGetError());
 printf("GLWIN wid=%ld\n",(long)[w windowNumber]); fflush(stdout);
 for(int i=0;i<200;i++) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
 [w close];
}return 0;}
