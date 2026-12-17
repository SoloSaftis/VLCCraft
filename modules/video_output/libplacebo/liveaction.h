// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdlib.h>
#include <string.h>
#include <libplacebo/shaders/custom.h>

// Each intermediate stores four RGBA feature groups side by side.
// Preserve the original LUMA until the final subpixel reconstruction.
#define SR_PASS "//!HOOK LUMA\n//!BIND HOOKED\n//!BIND W\n"
#define SR_SAVE(name) "//!SAVE " name "\n//!WIDTH HOOKED.w 4 *\n//!HEIGHT HOOKED.h\n//!COMPONENTS 4\n"
#define SR_START \
    "//!COMPUTE 8 8\nvoid hook(){\n" \
    "ivec2 t=ivec2(gl_GlobalInvocationID.xy), sz=ivec2(HOOKED_size);\n" \
    "if(any(greaterThanEqual(t,imageSize(out_image)))) return;\n"
#define SR_CONV(n, prev) \
    "int base=g*145;\n" \
    "vec4 sum=texelFetch(W,ivec2(base," #n "),0);\n" \
    "for(int k=0;k<9;k++){\n" \
    "ivec2 q=clamp(p+ivec2(k%3,k/3)-1,ivec2(0),sz-1);\n" \
    "for(int c=0;c<4;c++){\n" \
    "vec4 f=texelFetch(" prev "_raw,q+ivec2(c*sz.x,0),0);\n" \
    "int i=base+1+k*16+c*4;\n" \
    "sum+=f.x*texelFetch(W,ivec2(i," #n "),0)+f.y*texelFetch(W,ivec2(i+1," #n "),0)" \
    "+f.z*texelFetch(W,ivec2(i+2," #n "),0)+f.w*texelFetch(W,ivec2(i+3," #n "),0);\n}}\n"
#define SR_POS "int g=t.x/sz.x; ivec2 p=ivec2(t.x%sz.x,t.y);\n"
#define SR_END "imageStore(out_image,t,max(sum,vec4(0)));}\n"
#define SR_MIDDLE(n, prev, name) \
    SR_PASS "//!BIND " prev "\n" SR_SAVE(name) SR_START SR_POS SR_CONV(n,prev) SR_END

static const struct pl_hook *LoadLiveAction(pl_gpu gpu)
{
    static const float weights[7][580*4] = {
#include "../liveaction_weights.h"
    };
    static const char prefix[] =
        "//!TEXTURE W\n//!SIZE 580 7\n//!FORMAT rgba32f\n//!FILTER NEAREST\n";
    static const char shader[] =
        "\n" SR_PASS SR_SAVE("F0") SR_START SR_POS
        "vec4 sum=texelFetch(W,ivec2(g*10,0),0);\n"
        "for(int k=0;k<9;k++){\n"
        "ivec2 q=clamp(p+ivec2(k%3,k/3)-1,ivec2(0),sz-1);\n"
        "sum+=texelFetch(HOOKED_raw,q,0).r*HOOKED_mul*texelFetch(W,ivec2(g*10+1+k,0),0);}\n"
        SR_END
        SR_MIDDLE(1,"F0","F1")
        SR_MIDDLE(2,"F1","F2")
        SR_MIDDLE(3,"F2","F3")
        SR_MIDDLE(4,"F3","F4")
        SR_MIDDLE(5,"F4","F5")
        SR_PASS "//!BIND F5\n//!WIDTH HOOKED.w 2 *\n//!HEIGHT HOOKED.h 2 *\n//!COMPONENTS 1\n"
        SR_START "int g=0; ivec2 p=t/2;\n" SR_CONV(6,"F5")
        "float y=HOOKED_tex((vec2(t)+0.5)*0.5*HOOKED_pt).r;\n"
        "imageStore(out_image,t,vec4(clamp(y+sum[(t.y%2)*2+t.x%2],0.0,1.0)));}\n";

    char *text = malloc(sizeof(prefix)-1 + 2*sizeof(weights) + sizeof(shader));
    if (!text) return NULL;
    memcpy(text, prefix, sizeof(prefix)-1);
    char *dst = text + sizeof(prefix)-1;
    const unsigned char *bytes = (const unsigned char *)weights;
    const char hex[] = "0123456789abcdef";
    for (size_t i=0; i<sizeof(weights); ++i) {
        *dst++ = hex[bytes[i] >> 4];
        *dst++ = hex[bytes[i] & 15];
    }
    memcpy(dst, shader, sizeof(shader));
    const struct pl_hook *hook = pl_mpv_user_shader_parse(gpu, text, dst-text+sizeof(shader)-1);
    free(text);
    return hook;
}
#undef SR_PASS
#undef SR_SAVE
#undef SR_START
#undef SR_CONV
#undef SR_POS
#undef SR_END
#undef SR_MIDDLE
