#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#define W 192
#define H 108
static int load(const char *p,uint8_t *g){ CGImageSourceRef s=CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:@(p)],NULL); if(!s)return 0;
 CGImageRef im=CGImageSourceCreateImageAtIndex(s,0,NULL); CFRelease(s); if(!im)return 0; CGColorSpaceRef cs=CGColorSpaceCreateDeviceGray();
 CGContextRef c=CGBitmapContextCreate(g,W,H,8,W,cs,kCGImageAlphaNone); CGContextDrawImage(c,CGRectMake(0,0,W,H),im); CGContextRelease(c); CGColorSpaceRelease(cs); CGImageRelease(im); return 1; }
static double d(uint8_t*a,uint8_t*b){ double s=0; for(int i=0;i<W*H;i++) s+=abs(a[i]-b[i]); return s/(W*H); }
int main(int c,char**v){@autoreleasepool{ int n=c-1; uint8_t (*g)[W*H]=calloc(n,W*H);
 for(int i=0;i<n;i++) load(v[i+1],g[i]); int flick=0,rep=0,blk=0;
 for(int i=0;i<n;i++){ double m=0; int b=0; for(int k=0;k<W*H;k++){m+=g[i][k]; if(g[i][k]<16)b++;} m/=W*H;
  double dp=i?d(g[i],g[i-1]):-1, dn=i<n-1?d(g[i],g[i+1]):-1, pn=(i&&i<n-1)?d(g[i-1],g[i+1]):-1;
  int f=(dp>6&&dn>6&&pn>=0&&pn<dp/2&&pn<dn/2), r=(dp==0); flick+=f; rep+=r; double pb=100.0*b/(W*H); if(pb>50)blk++;
  printf("%3d luma %6.1f negro %5.1f%% dif-ant %6.2f%s%s\n",i,m,pb,dp,f?"  PARPADEO":"",r?"  repetido":""); }
 printf("TOTAL cuadros %d, parpadeos %d, repetidos %d, >50%% negros %d\n",n,flick,rep,blk); }}
