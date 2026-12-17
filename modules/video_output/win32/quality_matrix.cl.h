// SPDX-License-Identifier: LGPL-2.1-or-later
R"CL(
#pragma OPENCL EXTENSION cl_khr_fp16 : enable
#pragma OPENCL EXTENSION cl_intel_subgroups : enable
#pragma OPENCL EXTENSION cl_intel_subgroup_matrix_multiply_accumulate : enable
#define MAD(A,B,C) intel_sub_group_f16_f16_matrix_mad_k16(as_int8(A),as_int8(B),C)
#define READ(x) intel_sub_group_block_read8(x)
#define PACK(x,y) (convert_uint8(as_ushort8(convert_half8_rte(max(x,0.f)))) | (convert_uint8(as_ushort8(convert_half8_rte(max(y,0.f))))<<16))
// Convert the existing HLSL weights once. A lane stores features n and n+8
// as adjacent halves. B uses input pairs in rows and output channels in columns.
inline float coeff(__global const float *src,int oc,int index){
    return src[(oc/4*289+index)*4+oc%4];
}
__kernel void pack_weights(__global const float *src,__global uint *dst,
                           __global float *bias){
    int i=get_global_id(0), oc=(i%256/64)*8+i%8;
    int channel=(i/256%2)*16+i/8%8;
    int j=1+i/512*32+channel;
    if(i<32) bias[i]=coeff(src,i,0);
    dst[i]=as_uint(convert_half2_rte((float2)(coeff(src,oc,j),coeff(src,oc,j+8))));
}

const sampler_t pointSampler=CLK_NORMALIZED_COORDS_FALSE|CLK_ADDRESS_CLAMP_TO_EDGE|CLK_FILTER_NEAREST;
const sampler_t linearSampler=CLK_NORMALIZED_COORDS_FALSE|CLK_ADDRESS_CLAMP_TO_EDGE|CLK_FILTER_LINEAR;

__kernel void first(read_only image2d_t input,__global uint *out,__global const float4 *weights){
    int x=get_global_id(0),y=get_global_id(1),w=get_global_size(0),h=get_global_size(1);
    float4 a[8];
    #pragma unroll
    for(int i=0;i<8;i++) a[i]=weights[i*10];
    #pragma unroll
    for(int k=0;k<9;k++){
        float q=read_imagef(input,pointSampler,(int2)(x+k%3-1,y+k/3-1)).x;
        #pragma unroll
        for(int i=0;i<8;i++) a[i]=mad(q,weights[i*10+k+1],a[i]);
    }
    vstore8(PACK(((float8)(a[0],a[1])),((float8)(a[2],a[3]))),y*w+x,out);
    vstore8(PACK(((float8)(a[4],a[5])),((float8)(a[6],a[7]))),(h+y)*w+x,out);
}
__attribute__((intel_reqd_sub_group_size(8)))
__kernel void conv(__global const uint *in,__global uint *out,__global const uint *weights,__global const float *bias){
    // Eight lanes compute eight consecutive pixels. Block reads supply
    // the center columns, with one additional sample at each edge.
    int l=get_sub_group_local_id(),x=get_global_id(0)-l,y=get_global_id(1),w=get_global_size(0),h=get_global_size(1);
    float8 a=bias[l],b=bias[l+8],c=bias[l+16],d=bias[l+24];
    #pragma unroll
    for(int i=0;i<3;i++){
        #pragma unroll
        for(int j=0;j<2;j++){
            __global const uint *p=in+((j*h+clamp(y+i-1,0,h-1))*w+x)*8;
            uint8 mid=READ(p);
            uint8 left=(uint8)(x?p[l-8]:mid.s0,mid.s0123,mid.s45,mid.s6);
            uint8 right=(uint8)(mid.s1,mid.s23,mid.s4567,x+8<w?p[l+64]:mid.s7);
            #pragma unroll
            for(int t=0;t<3;t++){
                uint8 v=t==0?left:t==1?mid:right;
                __global const uint *k=weights+((i*3+t)*2+j)*256;
                a=MAD(v,READ(k),a);b=MAD(v,READ(k+64),b);
                c=MAD(v,READ(k+128),c);d=MAD(v,READ(k+192),d);
            }
        }
    }
    intel_sub_group_block_write8(out+(y*w+x)*8,PACK(a,b));
    intel_sub_group_block_write8(out+((h+y)*w+x)*8,PACK(c,d));
}
__attribute__((intel_reqd_sub_group_size(8)))
__kernel void last(read_only image2d_t src,write_only image2d_t image,__global const uint *in,__global const uint *weights,__global const float *bias){
    // Eight lanes compute eight consecutive pixels. Block reads supply
    // the center columns, with one additional sample at each edge.
    int l=get_sub_group_local_id(),x=get_global_id(0)-l,y=get_global_id(1),w=get_global_size(0),h=get_global_size(1);
    float8 a=bias[l],b=bias[l+8],c=bias[l+16],d=bias[l+24];
    #pragma unroll
    for(int i=0;i<3;i++){
        #pragma unroll
        for(int j=0;j<2;j++){
            __global const uint *p=in+((j*h+clamp(y+i-1,0,h-1))*w+x)*8;
            uint8 mid=READ(p);
            uint8 left=(uint8)(x?p[l-8]:mid.s0,mid.s0123,mid.s45,mid.s6);
            uint8 right=(uint8)(mid.s1,mid.s23,mid.s4567,x+8<w?p[l+64]:mid.s7);
            #pragma unroll
            for(int t=0;t<3;t++){
                uint8 v=t==0?left:t==1?mid:right;
                __global const uint *k=weights+((i*3+t)*2+j)*256;
                a=MAD(v,READ(k),a);
            }
        }
    }
    // Transpose the matrix result back to four subpixels per lane.
    float4 delta;
    #pragma unroll
    for(int i=0;i<4;i++) delta[i]=intel_sub_group_shuffle(a,i)[l];
    float2 p=(float2)(x+l,y);
    float4 base=(float4)(read_imagef(src,linearSampler,p+(float2)(0.25f,0.25f)).x,
                         read_imagef(src,linearSampler,p+(float2)(0.75f,0.25f)).x,
                         read_imagef(src,linearSampler,p+(float2)(0.25f,0.75f)).x,
                         read_imagef(src,linearSampler,p+(float2)(0.75f,0.75f)).x);
    float4 val=clamp(base+delta,0.f,1.f);
    int2 pos=(int2)((x+l)*2,y*2);
    write_imagef(image,pos,(float4)(val.x));
    write_imagef(image,pos+(int2)(1,0),(float4)(val.y));
    write_imagef(image,pos+(int2)(0,1),(float4)(val.z));
    write_imagef(image,pos+1,(float4)(val.w));
    // The decoder can allocate a wider surface than the visible image.
    // Duplicate the border sampled by the final bilinear video quad.
    bool padX = x+l == w-1 && get_image_width(image)>2*w;
    bool padY = y == h-1 && get_image_height(image)>2*h;
    if (padX) {
        write_imagef(image,pos+(int2)(2,0),(float4)(val.y));
        write_imagef(image,pos+(int2)(2,1),(float4)(val.w));
    }
    if (padY) {
        write_imagef(image,pos+(int2)(0,2),(float4)(val.z));
        write_imagef(image,pos+(int2)(1,2),(float4)(val.w));
    }
    if (padX && padY) write_imagef(image,pos+2,(float4)(val.w));
}
)CL"
