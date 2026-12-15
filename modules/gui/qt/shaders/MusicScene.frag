#version 440
// SPDX-License-Identifier: GPL-2.0-or-later
layout(location=0) in vec2 qt_TexCoord0;
layout(location=0) out vec4 fragColor;
layout(std140,binding=0) uniform Parameters {
    mat4 qt_Matrix;
    float qt_Opacity;
    float clockTime;
    float aspect;
    float tint;
    int mode;
    vec4 levels;
    vec4 spectrumA;
    vec4 spectrumB;
    vec4 spectrumC;
    vec4 spectrumD;
};
const float tau = 6.2831853;
const vec3 cyan = vec3(.13,.92,1.);
const vec3 pink = vec3(1.,.125,.52);
const vec3 violet = vec3(.48,.19,1.);
float hash(vec2 p) {
    vec3 h = fract(vec3(p.xyx)*vec3(.1031,.103,.0973));
    h += dot(h,h.yzx + 33.33);
    return fract((h.x+h.y)*h.z);
}
float noise(vec2 p) {
    vec2 i=floor(p), f=fract(p);
    f=f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),
               mix(hash(i+vec2(0,1)),hash(i+1.),f.x),f.y);
}
float binValue(int i) {
    vec4 b=i<4 ? spectrumA : i<8 ? spectrumB : i<12 ? spectrumC : spectrumD;
    return b[i%4];
}
float energy(float x) {
    float k=clamp(x*15.,0.,15.);
    return mix(binValue(int(k)),binValue(min(int(k)+1,15)),fract(k));
}
float glow(float d,float w) { return w/(w+abs(d)); }
float dust(vec2 p,float t) {
    vec2 cell=floor(p);
    float n=hash(cell);
    vec2 f=fract(p)-.15-.7*vec2(hash(cell+1.),hash(cell+2.));
    float d=dot(f,f);
    return step(.72,n)*(.65+.35*sin(4.*t+n*150.))*.0015/(.0015+d);
}
vec3 orbit(vec2 p,float t) {
    float r=length(p), a=atan(p.y,p.x);
    float radius=.211+.023*levels.x+.012*levels.w;
    float d=r-radius;
    float phase=a*3.+t*.72+3.*tint;
    vec3 col=mix(cyan,pink,.5+.5*sin(phase));
    vec3 c=vec3(.012,.013,.043)+(.055+levels.x*.055)*col*exp(-abs(d)*7.);
    c+=mix(violet,cyan,.35)*dust(p*42.+vec2(.6*t,0.),t);
    float arc=a*27.;
    float f=abs(fract((floor(arc)+.5)/tau/27.+.25)*2.-1.);
    float h=(.022+.135*energy(f))*(.8+.2*sin(arc*2.33+t*2.));
    float bars=smoothstep(.08,.25,fract(arc))*(1.-smoothstep(.75,.92,fract(arc)));
    c+=col*bars*smoothstep(.005,.012,d)*(1.-smoothstep(h,h+.002,d))*.94;
    for(int i=0;i<4;i++) {
        float n=float(i);
        float ripple=d+(.024+.019*levels.y)*sin(phase+n*.7+sin(5.*a-t))+.011*cos(7.*a+t*1.7+n*.6);
        c+=mix(col,cyan,n*.21)*(.38*glow(ripple,.002)+.25*exp(-abs(ripple)*390.));
    }
    c+=col*glow(d,.003)*1.25;
    c+=vec3(.72,.86,1.)*dust(vec2(a*10.,r*32.-4.*t-2.*levels.w),t)*smoothstep(0.,.12,d)*(.5+2.*levels.z);
    float ring=abs(d-.18*(1.-levels.w));
    c+=col*exp(-120.*ring)*levels.w*.36;
    return c;
}
vec3 horizon(vec2 p,float t) {
    float y=p.y+.047;
    vec3 c=mix(vec3(.035,.014,.115),vec3(.78,.087,.43),exp(-max(y,0.)*7.));
    c+=vec3(.75,.63,.97)*dust(p*52.+vec2(.38*t,0.),t);
    float sun=length(vec2(p.x,y-.106))-.161-.014*levels.x;
    c+=vec3(.96,.26,.076)*.65*exp(-max(sun,0.)*10.);
    float stripe=smoothstep(.07,.1,fract(y*45.))+(y-.073)*5.;
    c=mix(c,mix(pink,vec3(1.,.86,.27),smoothstep(.01,.245,y)),
          (1.-smoothstep(-.002,.002,sun))*clamp(stripe,0.,1.));
    for(int i=0;i<3;i++) {
        float k=float(i), x=abs(p.x);
        vec2 u=vec2(p.x*(6.+k*2.),k*70.+.12*t);
        float ridge=smoothstep(.03,.5,x)*(.12+.25*noise(u)+.07*noise(u*3.)+.026*noise(u*12.)+.082*energy(fract(x)))-.056*k;
        c=mix(c,vec3(.095,.025,.205)*(1.-.28*k),1.-smoothstep(ridge,ridge+.002,y));
        c+=mix(pink,violet,k*.42)*glow(y-ridge,.002)*.63;
    }
    if(y<0.) {
        float z=.115/max(-y,.002);
        vec2 uv=vec2(p.x*z*19.,z*3.+1.5*t);
        vec2 grid=abs(fract(uv+.5)-.5);
        float line=min(grid.x,grid.y);
        c=vec3(.025,.012,.083)+mix(violet,pink,.26+.28*levels.w)*(.5+levels.z)*glow(line,.04)*smoothstep(0.,.17,-y);
        c+=pink*.32*exp(-abs(p.x)*10.-abs(y)*4.);
    }
    return c+vec3(1.,.37,.35)*glow(y,.005)*.8;
}
vec3 silk(vec2 p,float t) {
    vec3 c=vec3(.007,.019,.054);
    float x=p.x;
    for(int i=0;i<20;i++) {
        float f=float(i)/19.;
        float bend=sin(x*3.7+1.2*t+f*3.)*.17+sin(x*6.3-t*.7+f*2.)*.092;
        float a=x*8.+f*5.+t;
        float y=p.y-bend-(.025+levels.x*.055)*sin(a+sin(a*.7+t))
               -.078*energy(f)*cos(x*5.+f*4.-t*2.);
        vec3 col=mix(mix(cyan,vec3(.1,1.,.56),tint),mix(violet,pink,tint),f);
        c+=col*(.45*glow(y,.0017)+.085*exp(-24.*abs(y)))*(.7+levels.y*.7);
    }
    c+=mix(cyan,pink,.55)*dust(vec2(x*31.-1.5*t,p.y*31.+sin(x*5.+t)),t)*(.65+levels.z*2.);
    return c;
}
void main() {
    vec2 p=(qt_TexCoord0-vec2(.5,.48))*vec2(aspect,-1.);
    vec3 rgb=mode==1 ? orbit(p,clockTime) : mode==2 ? horizon(p,clockTime) : silk(p,clockTime);
    rgb*=1.-.34*smoothstep(.35,.78,length(p));
    fragColor=qt_Opacity*vec4(rgb,1.);
}
