#version 100 
#define PI 3.14159265358979324
#define M_L 0.3819660113
#define M_R 0.6180339887
#define MAXR 8
#define SOLVER 8
precision highp float;
float kernal(vec3 ver)
;uniform vec3 right, forward, up, origin;
varying vec3 dir, localdir;
uniform float len;
vec3 ver;
int sign;float v, v1, v2;
float r1, r2, r3, r4, m1, m2, m3, m4;
vec3 n, reflect;
const float step = 0.002;
vec3 color;
void main() {
   color.r=0.0;
   color.g=0.0;
   color.b=0.0;
   sign=0;   v1 = kernal(origin + dir * (step*len));
   v2 = kernal(origin);
   for (int k = 2; k < 1002; k++) {
      ver = origin + dir * (step*len*float(k));
      v = kernal(ver);
      if (v > 0.0 && v1 < 0.0) {
         r1 = step * len*float(k - 1);
         r2 = step * len*float(k);
         m1 = kernal(origin + dir * r1);
         m2 = kernal(origin + dir * r2);
         for (int l = 0; l < SOLVER; l++) {
            r3 = r1 * 0.5 + r2 * 0.5;
            m3 = kernal(origin + dir * r3);
            if (m3 > 0.0) {
               r2 = r3;
               m2 = m3;
            }
            else {
               r1 = r3;
               m1 = m3;
            }
         }
         if (r3 < 2.0 * len) {
               sign=1;            break;
         }
      }
      if (v < v1&&v1>v2&&v1 < 0.0 && (v1*2.0 > v || v1 * 2.0 > v2)) {
         r1 = step * len*float(k - 2);
         r2 = step * len*(float(k) - 2.0 + 2.0*M_L);
         r3 = step * len*(float(k) - 2.0 + 2.0*M_R);
         r4 = step * len*float(k);
         m2 = kernal(origin + dir * r2);
         m3 = kernal(origin + dir * r3);
         for (int l = 0; l < MAXR; l++) {
            if (m2 > m3) {
               r4 = r3;
               r3 = r2;
               r2 = r4 * M_L + r1 * M_R;
               m3 = m2;
               m2 = kernal(origin + dir * r2);
            }
            else {
               r1 = r2;
               r2 = r3;
               r3 = r4 * M_R + r1 * M_L;
               m2 = m3;
               m3 = kernal(origin + dir * r3);
            }
         }
         if (m2 > 0.0) {
            r1 = step * len*float(k - 2);
            r2 = r2;
            m1 = kernal(origin + dir * r1);
            m2 = kernal(origin + dir * r2);
            for (int l = 0; l < SOLVER; l++) {
               r3 = r1 * 0.5 + r2 * 0.5;
               m3 = kernal(origin + dir * r3);
               if (m3 > 0.0) {
                  r2 = r3;
                  m2 = m3;
               }
               else {
                  r1 = r3;
                  m1 = m3;
               }
            }
            if (r3 < 2.0 * len&&r3> step*len) {
                   sign=1;               break;
            }
         }
         else if (m3 > 0.0) {
            r1 = step * len*float(k - 2);
            r2 = r3;
            m1 = kernal(origin + dir * r1);
            m2 = kernal(origin + dir * r2);
            for (int l = 0; l < SOLVER; l++) {
               r3 = r1 * 0.5 + r2 * 0.5;
               m3 = kernal(origin + dir * r3);
               if (m3 > 0.0) {
                  r2 = r3;
                  m2 = m3;
               }
               else {
                  r1 = r3;
                  m1 = m3;
               }
            }
            if (r3 < 2.0 * len&&r3> step*len) {
                   sign=1;               break;
            }
         }
      }
      v2 = v1;
      v1 = v;
   }
   if (sign==1) {
      ver = origin + dir*r3 ;
       r1=ver.x*ver.x+ver.y*ver.y+ver.z*ver.z;      n.x = kernal(ver - right * (r3*0.00025)) - kernal(ver + right * (r3*0.00025));
      n.y = kernal(ver - up * (r3*0.00025)) - kernal(ver + up * (r3*0.00025));
      n.z = kernal(ver + forward * (r3*0.00025)) - kernal(ver - forward * (r3*0.00025));
      r3 = n.x*n.x+n.y*n.y+n.z*n.z;
      n = n * (1.0 / sqrt(r3));
      ver = localdir;
      r3 = ver.x*ver.x+ver.y*ver.y+ver.z*ver.z;
      ver = ver * (1.0 / sqrt(r3));
      reflect = n * (-2.0*dot(ver, n)) + ver;
      r3 = reflect.x*0.276+reflect.y*0.920+reflect.z*0.276;
      r4 = n.x*0.276+n.y*0.920+n.z*0.276;
      r3 = max(0.0,r3);
      r3 = r3 * r3*r3*r3;
      r3 = r3 * 0.45 + r4 * 0.25 + 0.3;
      n.x = sin(r1*10.0)*0.5+0.5;
      n.y = sin(r1*10.0+2.05)*0.5+0.5;
      n.z = sin(r1*10.0-2.05)*0.5+0.5;
      color = n*r3;
   }
   gl_FragColor = vec4(color.x, color.y, color.z, 1.0);}float kernal(vec3 ver){
   vec3 a;
float b,c,d,e;
   a=ver;
   for(int i=0;i<5;i++){
       b=length(a);
       c=atan(a.y,a.x)*8.0;
       e=1.0/b;
       d=acos(a.z/b)*8.0;
       b=pow(b,8.0);
       a=vec3(b*sin(d)*cos(c),b*sin(d)*sin(c),b*cos(d))+ver;
       if(b>6.0){
           break;
       }
   }   return 4.0-a.x*a.x-a.y*a.y-a.z*a.z;}