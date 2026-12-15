#import <AVFoundation/AVFoundation.h>
#import <VideoToolbox/VideoToolbox.h>
// bgra MOVIE N: decodes N frames into BGRA + MetalCompatibility (the destination Angry Birds asks for) with the hardware
// decoder (ours) and with Apple's software one; per frame: mean |diff|, black frames, frames equal to the previous one
static NSMutableArray *dec(NSString *path,int N,int hw){ AVAsset *a=[AVAsset assetWithURL:[NSURL fileURLWithPath:path]];
 AVAssetTrack *t=[a tracksWithMediaType:AVMediaTypeVideo][0]; AVAssetReader *r=[AVAssetReader assetReaderWithAsset:a error:nil];
 AVAssetReaderTrackOutput *o=[AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:t outputSettings:nil]; [r addOutput:o]; [r startReading];
 CMFormatDescriptionRef fd=(__bridge CMFormatDescriptionRef)t.formatDescriptions[0];
 NSDictionary *spec=@{(id)kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder:@(hw),(id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder:@(hw)};
 NSDictionary *dst=@{(id)kCVPixelBufferPixelFormatTypeKey:@(kCVPixelFormatType_32BGRA),(id)kCVPixelBufferMetalCompatibilityKey:@YES,(id)kCVPixelBufferIOSurfacePropertiesKey:@{}};
 VTDecompressionSessionRef s=NULL; OSStatus st=VTDecompressionSessionCreate(NULL,fd,(__bridge CFDictionaryRef)spec,(__bridge CFDictionaryRef)dst,NULL,&s);
 if(st){printf("%s: session %d\n",hw?"hw":"sw",(int)st);return nil;}
 NSMutableArray *fr=[NSMutableArray array]; CMSampleBufferRef sb;
 while(fr.count<(NSUInteger)N && (sb=[o copyNextSampleBuffer])){
  VTDecompressionSessionDecodeFrameWithOutputHandler(s,sb,0,NULL,^(OSStatus e,VTDecodeInfoFlags f,CVImageBufferRef ib,CMTime pts,CMTime d){
   if(e||!ib){printf("%s err %d\n",hw?"hw":"sw",(int)e);return;}
   CVPixelBufferLockBaseAddress(ib,kCVPixelBufferLock_ReadOnly); size_t w=CVPixelBufferGetWidth(ib),h=CVPixelBufferGetHeight(ib),bpr=CVPixelBufferGetBytesPerRow(ib);
   NSMutableData *m=[NSMutableData dataWithLength:w*h*4]; for(size_t y=0;y<h;y++) memcpy((uint8_t*)m.mutableBytes+y*w*4,(uint8_t*)CVPixelBufferGetBaseAddress(ib)+y*bpr,w*4);
   CVPixelBufferUnlockBaseAddress(ib,kCVPixelBufferLock_ReadOnly); @synchronized(fr){[fr addObject:@[@(CMTimeGetSeconds(pts)),m]];} });
  CFRelease(sb); }
 VTDecompressionSessionWaitForAsynchronousFrames(s); VTDecompressionSessionInvalidate(s); CFRelease(s);
 [fr sortUsingComparator:^(NSArray *x,NSArray *y){return [x[0] compare:y[0]];}]; return fr; }
int main(int c,char**v){@autoreleasepool{ int N=c>2?atoi(v[2]):210; NSString *p=@(v[1]);
 NSArray *H=dec(p,N,1),*S=dec(p,N,0); if(!H||!S) return 1; int n=(int)MIN(H.count,S.count),bad=0,black=0,same=0; double worst=0;
 for(int i=0;i<n;i++){ const uint8_t *a=[H[i][1] bytes],*b=[S[i][1] bytes]; size_t L=[H[i][1] length]; double sd=0; long nz=0;
  for(size_t k=0;k<L;k+=4){ for(int q=0;q<3;q++) sd+=abs(a[k+q]-b[k+q]); if(a[k]|a[k+1]|a[k+2]) nz++; } sd/=(L/4*3);
  int eqprev=i&&!memcmp(a,[H[i-1][1] bytes],L), eqprevS=i&&!memcmp(b,[S[i-1][1] bytes],L);
  if(nz<(long)(L/4/100)) black++; if(eqprev&&!eqprevS) same++; if(sd>worst) worst=sd; if(sd>3){bad++; if(bad<=8) printf("frame %d (%.3f s): mean |diff| %.2f%s\n",i,[H[i][0] doubleValue],sd,nz<(long)(L/400)?" NEGRO":"");} }
 printf("BGRA hw vs sw: %d frames (hw %lu, sw %lu), %d con diff media >3, peor %.2f, negros %d, repetidos (hw igual al anterior, sw no) %d -> %s\n",n,(unsigned long)H.count,(unsigned long)S.count,bad,worst,black,same,(bad||black||same||H.count!=S.count)?"FAIL":"PASS"); }}
