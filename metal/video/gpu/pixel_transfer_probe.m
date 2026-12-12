/* VTPixelTransferSession x420 -> 420v between IOSurface-backed buffers, 10 frames a size, both planes checked on the CPU.
 * RUNS ON THE GPU: above a small size VideoToolbox converts with Metal (NVGMetal). K1 12-dic: 320x192 right; 1280x720 and up lose one plane
 * a frame (frame 0 the chroma, the following ones the luma). cc -framework Foundation -framework VideoToolbox -framework CoreMedia -framework CoreVideo */
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
int main(){ @autoreleasepool{ int sz[4][2]={{320,192},{1280,720},{1920,1080},{1920,1088}}; for(int z=0;z<4;z++){int W=sz[z][0],H=sz[z][1]; VTPixelTransferSessionRef t;VTPixelTransferSessionCreate(0,&t);
 NSDictionary*A=@{(id)kCVPixelBufferIOSurfacePropertiesKey:@{}};CVPixelBufferRef s,d;CVPixelBufferCreate(0,W,H,'x420',(__bridge CFDictionaryRef)A,&s);CVPixelBufferCreate(0,W,H,'420v',(__bridge CFDictionaryRef)A,&d);int bad=0;
 for(int f=0;f<10;f++){CVPixelBufferLockBaseAddress(s,0);for(int p=0;p<2;p++){uint8_t*b=CVPixelBufferGetBaseAddressOfPlane(s,p);size_t r=CVPixelBufferGetBytesPerRowOfPlane(s,p);for(int y=0;y<H>>p;y++)for(int x=0;x<W;x++)((uint16_t*)(b+y*r))[x]=((64+(x+y+f*37)%800)<<6);}CVPixelBufferUnlockBaseAddress(s,0);
 OSStatus e=VTPixelTransferSessionTransferImage(t,s,d);CVPixelBufferLockBaseAddress(d,1);long n[2]={0};for(int p=0;p<2;p++){uint8_t*b=CVPixelBufferGetBaseAddressOfPlane(d,p);size_t r=CVPixelBufferGetBytesPerRowOfPlane(d,p);for(int y=0;y<H>>p;y++)for(int x=0;x<W;x++){int w=(64+(x+y+f*37)%800)/4;if(abs(b[y*r+x]-w)>2)n[p]++;}}CVPixelBufferUnlockBaseAddress(d,1);if(e||n[0]||n[1]){bad++;if(bad<3)printf("%dx%d f%d e=%d luma mal %ld croma mal %ld\n",W,H,f,(int)e,n[0],n[1]);}}
 printf("%dx%d: %d de 10 mal\n",W,H,bad);}}}
