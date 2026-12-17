// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <libplacebo/shaders/custom.h>

// Six packed RGBA feature maps followed by one subpixel reconstruction.
// Keep one constant buffer per convolution and reuse the same hook across frames.
static char *BuildLiveActionShader(bool quality, size_t *length)
{
    static const float balanced[7][580*4] = {
#include "../liveaction_weights.h"
    };
    static const float full[7][2312*4] = {
#include "../liveaction_quality.h"
    };
    const int groups = quality ? 8 : 4;
    const int stride = 1 + groups*36;
    const size_t capacity = 2*(quality ? sizeof(full) : sizeof(balanced)) + 32768;
    char *text = malloc(capacity);
    if (!text) return NULL;
    size_t used = 0;
#define APPEND(...) do { \
    int len = snprintf(text + used, capacity - used, __VA_ARGS__); \
    if (len < 0 || (size_t)len >= capacity - used) { free(text); return NULL; } \
    used += len; \
} while (0)
    for (int n=0; n<7; ++n) {
        int vectors = n == 0 ? groups*10 : n == 6 ? stride : stride*groups;
        APPEND("//!BUFFER B%d\n//!VAR vec4 coeff%d[%d]\n", n, n, vectors);
        const unsigned char *bytes = (const unsigned char *)(quality ? full[n] : balanced[n]);
        const char hex[] = "0123456789abcdef";
        for (size_t i=0; i<vectors*4*sizeof(float); ++i) {
            text[used++] = hex[bytes[i] >> 4];
            text[used++] = hex[bytes[i] & 15];
        }
        APPEND("\n");
    }
    for (int n=0; n<7; ++n) {
        APPEND("//!HOOK LUMA\n//!BIND HOOKED\n//!BIND B%d\n", n);
        if (n) APPEND("//!BIND F%d\n", n-1);
        if (n<6)
            APPEND("//!SAVE F%d\n//!WIDTH HOOKED.w %d *\n//!HEIGHT HOOKED.h\n"
                   "//!COMPONENTS 4\n//!COMPUTE %d %d 8 8\n",n,groups,n ? 16 : 8,n ? 16 : 8);
        else
            APPEND("//!WIDTH HOOKED.w 2 *\n//!HEIGHT HOOKED.h 2 *\n"
                   "//!COMPONENTS 1\n//!COMPUTE 16 16 8 8\n");
        APPEND("#define W coeff%d\nvoid hook(){\n"
               "ivec2 t=ivec2(gl_GlobalInvocationID.xy), sz=ivec2(HOOKED_size);\n",n);
        // Each hidden pass computes two rows for two output channel groups.
        // A workgroup spans eight columns, usually all in the same group.
        // Iterate the groups touched by this tile so the coefficient index
        // is uniform even at unaligned edges. Each lane writes exactly once.
        if (n > 0 && n < 6) {
            APPEND("t.y*=2; ivec2 dim=imageSize(out_image); dim.x/=2;\n"
                   "if(any(greaterThanEqual(t,dim))) return;\n"
                   "int left=int(gl_WorkGroupID.x)*8;\n"
                   "for(int g=left/sz.x;g<=(left+7)/sz.x;g++){\n"
                   "ivec2 p=t-ivec2(g*sz.x,0); if(p.x<0||p.x>=sz.x)continue;\n"
                   "int base=g*%d,skip=%d;\n"
                   "vec4 s=W[base],v=s,a=W[base+skip],b=a;\n"
                   "for(int k=0;k<9;k++){ivec2 d=p+ivec2(k%%3,k/3)-1;\n"
                   "ivec2 q=clamp(d,ivec2(0),sz-1),u=clamp(d+ivec2(0,1),ivec2(0),sz-1);\n"
                   "for(int c=0;c<%d;c++){ivec2 o=ivec2(c*sz.x,0);\n"
                   "vec4 x=texelFetch(F%d_raw,q+o,0),y=texelFetch(F%d_raw,u+o,0);\n"
                   "int i=base+1+k*%d+c*4;\n"
                   "s+=x.x*W[i]+x.y*W[i+1]+x.z*W[i+2]+x.w*W[i+3];\n"
                   "v+=y.x*W[i]+y.y*W[i+1]+y.z*W[i+2]+y.w*W[i+3];\n"
                   "i+=skip;\n"
                   "a+=x.x*W[i]+x.y*W[i+1]+x.z*W[i+2]+x.w*W[i+3];\n"
                   "b+=y.x*W[i]+y.y*W[i+1]+y.z*W[i+2]+y.w*W[i+3];}}\n"
                   "imageStore(out_image,t,max(s,vec4(0)));\n"
                   "if(t.y+1<dim.y)imageStore(out_image,t+ivec2(0,1),max(v,vec4(0)));\n"
                   "t.x+=dim.x; imageStore(out_image,t,max(a,vec4(0)));\n"
                   "if(t.y+1<dim.y)imageStore(out_image,t+ivec2(0,1),max(b,vec4(0)));\n"
                   "break;}}\n#undef W\n",
                   stride,stride*groups/2,groups,n-1,n-1,groups*4);
            continue;
        }
        if (n<6)
            APPEND("if(any(greaterThanEqual(t,imageSize(out_image)))) return;\n"
                   "int g=t.x/sz.x; ivec2 p=t-ivec2(g*sz.x,0);\n");
        else
            APPEND("if(any(greaterThanEqual(t,sz))) return;\nint g=0; ivec2 p=t;\n");
        APPEND("int base=g*%d; vec4 sum=W[base];\n"
               "for(int k=0;k<9;k++){\n"
               "ivec2 q=clamp(p+ivec2(k%%3,k/3)-1,ivec2(0),sz-1);\n",n ? stride : 10);
        if (!n)
            APPEND("sum+=texelFetch(HOOKED_raw,q,0).r*HOOKED_mul*W[base+1+k];}\n");
        else
            APPEND("for(int c=0;c<%d;c++){\n"
                   "vec4 f=texelFetch(F%d_raw,q+ivec2(c*sz.x,0),0);\n"
                   "int i=base+1+k*%d+c*4;\n"
                   "sum+=f.x*W[i]+f.y*W[i+1]+f.z*W[i+2]+f.w*W[i+3];}}\n",groups,n-1,groups*4);
        if (n<6)
            APPEND("imageStore(out_image,t,max(sum,vec4(0)));}\n");
        else
            APPEND("for(int j=0;j<4;j++){ivec2 d=2*p+ivec2(j%%2,j/2);\n"
                   "float y=HOOKED_tex((vec2(d)+0.5)*0.5*HOOKED_pt).r;\n"
                   "imageStore(out_image,d,vec4(clamp(y+sum[j],0.0,1.0)));}}\n");
        APPEND("#undef W\n");
    }
#undef APPEND
    *length = used;
    return text;
}

static inline const struct pl_hook *LoadLiveAction(pl_gpu gpu, bool quality)
{
    const int groups = quality ? 8 : 4;
    const int stride = 1 + groups*36;
    if (!gpu->glsl.compute || gpu->limits.max_ubo_size < groups*stride*4*sizeof(float))
        return NULL;
    size_t used;
    char *text = BuildLiveActionShader(quality, &used);
    if (!text)
        return NULL;
    const struct pl_hook *hook = pl_mpv_user_shader_parse(gpu, text, used);
    free(text);
    return hook;
}
