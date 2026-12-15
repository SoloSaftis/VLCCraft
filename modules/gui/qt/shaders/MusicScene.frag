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
    vec4 stereo;
    vec4 waveA;
    vec4 waveB;
    vec4 waveC;
    vec4 waveD;
    vec4 waveE;
    vec4 waveF;
    vec4 waveG;
    vec4 waveH;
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
// Stereo meter face. The calibrated labels and needles are independent
// scene-graph items so the panel can stay still between audio samples.
vec3 meters(vec2 uv) {
    vec2 p=(uv-vec2(.5,.445))*vec2(aspect,1.)/min(aspect*.422,.735);
    float volume=p.x<0. ? stereo.x : stereo.y;
    p.x-=p.x<0. ? -.558 : .558;
    float r=length(p), angle=atan(p.x,-p.y), a=abs(angle);
    float light=.5-.5*p.y+.16*sin(a*3.);
    vec3 c=vec3(.026,.038,.062)+vec3(.038,.055,.083)*exp(-3.*r);
    if(r<.50) {
        c=vec3(.08,.11,.16)*(.6+light*.45);
        c+=vec3(.38,.43,.51)*pow(abs(sin(angle+.68)),8.)*smoothstep(.459,.49,r);
        c+=vec3(.18,.23,.29)*exp(-160.*abs(r-.49))*(.6+light);
        c+=vec3(.14,.18,.22)*exp(-160.*abs(r-.463));
        if(r<.46) {
            c=vec3(.044,.062,.094)+vec3(.055,.087,.128)*exp(-7.*r);
            c+=vec3(.055,.066,.081)*(1.-smoothstep(-.4,-.05,p.y));
            if(a<2.046) {
                vec3 band=mix(vec3(.21,.61,.82),vec3(1.,.61,.21),smoothstep(1.16,1.34,angle));
                band=mix(band,vec3(1.,.19,.13),smoothstep(1.72,1.79,angle));
                float db=20.*log(max(.001,volume))/log(10.);
                float arc=1.-smoothstep(-.012,.012,angle-(2.042+db*.08508));
                c+=band*arc*.105*exp(-30.*abs(r-.406));
                c+=band*(.24+.96*arc)*(.88*(1.-smoothstep(.001,.006,abs(r-.438)))+.25*exp(-80.*abs(r-.438)));
            }
        }
    }
    return c;
}
vec3 spectrometer(vec2 p,float t) {
    float r=length(p);
    float a=atan(p.y,p.x)/tau+.5;
    float sector=floor(a*120.);
    float k=abs(fract((sector+.5)/120.+.25)*2.-1.);
    float power=energy(k);
    float d=r-.19;
    float bars=smoothstep(.12,.24,fract(a*120.))*(1.-smoothstep(.76,.88,fract(a*120.)));
    vec3 ink=mix(vec3(.11,1.,.74),vec3(.20,.48,1.),k);
    vec3 c=vec3(.008,.035,.065)+ink*.12*exp(-10.*abs(d));
    float cut=.016+.22*sqrt(power);
    float rings=smoothstep(.12,.22,fract(d*74.));
    c+=ink*bars*rings*smoothstep(.0,.003,d)*(1.-smoothstep(cut,cut+.002,d));
    c+=vec3(.96,.86,.42)*bars*exp(-290.*abs(d-cut-.009));
    c+=ink*(glow(d+.01,.002)+glow(d-.25,.0005)*.3);
    float phase=fract(a+t*.082);
    c+=ink*(.12*pow(phase,5.)+.21*pow(phase,130.))*(1.-smoothstep(.15,.18,r));
    c+=ink*.19*glow(abs(fract(r*21.+.5)-.5),.033)*(1.-smoothstep(.16,.18,r));
    c+=ink*glow(r-.042-.042*levels.x,.004);
    return c;
}
float wave(int n) {
    int i=clamp(n,0,31);
    vec4 v=i<16 ? (i<8 ? (i<4 ? waveA : waveB) : (i<12 ? waveC : waveD))
                : (i<24 ? (i<20 ? waveE : waveF) : (i<28 ? waveG : waveH));
    return v[i%4];
}
vec3 scope(vec2 p,float t) {
    float x=qt_TexCoord0.x*31.;
    int i=int(x);
    float u=fract(x), a=wave(i-1), b=wave(i), c=wave(i+1), d=wave(i+2);
    float sampleY=b+.5*u*(c-a+u*(2.*a-5.*b+4.*c-d+u*(3.*(b-c)+d-a)));
    float y=p.y-.36*tanh(3.4*sampleY);
    float dist=abs(y)/sqrt(1.+pow(abs(c-b)*24./aspect,2.));
    vec2 grid=abs(fract(p*10.+.5)-.5);
    vec3 green=vec3(.14,1.,.67);
    vec3 col=vec3(.009,.045,.06)+green*.07*(1.-smoothstep(.003,.018,min(grid.x,grid.y)));
    col+=green*(.14*glow(p.y,.002)+.22*exp(-abs(y)*14.));
    col+=green*(.93*glow(dist,.005)+.59*exp(-dist*74.));
    col+=vec3(.72,1.,.94)*exp(-dist*435.);
    float halo=abs(y)-(.025+.065*levels.y);
    col+=vec3(.05,.6,.91)*.21*glow(halo,.005);
    col+=green*.135*exp(-abs(fract(x/31.-t*.35)-.5)*14.);
    return col;
}
vec3 spectrum(vec2 p) {
    float x=qt_TexCoord0.x*60.-2.;
    float f=(floor(x)+.5)/56.;
    float y=p.y+.254;
    float h=.018+.62*energy(f);
    vec3 ink=mix(vec3(.1,.93,1.),violet,smoothstep(0.,.65,f));
    ink=mix(ink,vec3(1.,.25,.35),smoothstep(.52,1.,f));
    float bar=(1.-smoothstep(.34,.42,abs(fract(x)-.5)))*step(0.,f)*step(f,1.);
    vec3 col=vec3(.017,.022,.065)+ink*.12*exp(-abs(y)*5.);
    float dist=abs(y);
    float mask=bar*(y<0.? .35*exp(-dist*15.) : 1.);
    col+=mix(ink,vec3(.97,.93,.88),.55*dist)*mask*(1.-smoothstep(h,h+.003,dist))
        *(.51+.49*smoothstep(.0,.19,fract(dist*63.)));
    col+=mask*vec3(.86,.92,1.)*exp(-250.*abs(h+.013-dist));
    return col+ink*glow(y,.003)*.4;
}
// Procedural plasma with nested, counter-rotating folds. Continuous phase
// means a silent block can never leave an old video buffer on screen.
vec3 plasma(vec2 p,float t) {
    float r=length(p);
    float polar=atan(p.y,p.x);
    float a=polar+sin(4.*r-t)*.64+t*.22;
    vec2 v=r*vec2(cos(a),sin(a))*3.;
    for(int i=0;i<4;i++) {
        v+=.32*sin(v.yx*2.2+vec2(.7,-.9)*t+float(i)*2.);
        v=mat2(.88,.48,-.48,.88)*v;
    }
    float d=sin(5.*v.x+t)+cos(4.*v.y-.73*t)+.39*sin(12.*r-2.*t+levels.x);
    vec3 ink=mix(vec3(1.,.16,.04),vec3(.084,.43,1.),.5+.5*sin(a*2.+r*5.+t*.48));
    vec3 col=vec3(.027,.006,.048)+ink*(.085+.35*glow(d,.18));
    col+=ink*(.7*glow(d,.034)+.49*glow(abs(d)-.23-.23*levels.y,.018));
    float w=r-.245-.056*sin(5.*polar+t+sin(9.*polar-t))-.07*levels.x;
    col+=mix(vec3(.98,.53,.19),cyan,tint)*(.57*glow(w,.006)+.2*glow(w+.016,.003));
    return col;
}
vec3 terrain(vec2 p,float t) {
    vec3 col=vec3(.018,.012,.053)+violet*.09*exp(-4.*abs(p.y));
    for(int i=0;i<14;i++) {
        float k=(float(i)+fract(t*.83))/14.;
        float x=p.x/(.92+k)+.5;
        float power=energy(clamp(x+.055*sin(7.*k+t),0.,1.));
        float h=.154-.48*k*k+(.09+.29*k)*power+.045*sin(x*11.+k*4.+t);
        float y=p.y-h;
        vec3 ink=mix(vec3(.95,.14,.52),vec3(.12,.81,1.),k);
        float fade=smoothstep(0.,.12,k)*(1.-smoothstep(.89,1.,k));
        if(y<0.) col=mix(col,vec3(.016,.022,.059)+ink*.05,.92*fade);
        col+=ink*fade*(glow(y,.0024)+.32*exp(-abs(y)*67.));
    }
    return col;
}
vec3 prism(vec2 p,float t) {
    float r=length(p), angle=atan(p.y,p.x);
    float a=abs(mod(angle+.13*t+.27*sin(r*4.-t),tau/8.)-tau/16.);
    vec2 fold=r*vec2(cos(a),sin(a));
    vec3 col=vec3(.022,.009,.059);
    for(int i=0;i<4;i++) {
        float k=float(i);
        vec2 uv=fold*(3.+k*.84)+vec2(t*.09,k*.21);
        float d=abs(fract(uv.x+uv.y*.8)-.5)+abs(fract(uv.x-uv.y*.8)-.5);
        float edge=abs(d-.37-.06*sin(t+k)-.12*levels.y);
        vec3 ink=.52+.48*cos(vec3(0.,2.2,4.4)+k*.9+r*6.+t*.45);
        col+=ink*(.65*glow(edge,.012)+.075*exp(-edge*5.));
    }
    return col+vec3(.5,.28,.16)*glow(r-.063-.044*levels.x,.005);
}
void main() {
    vec2 p=(qt_TexCoord0-vec2(.5,.48))*vec2(aspect,-1.);
    vec3 rgb;
    if(mode==1) rgb=orbit(p,clockTime);
    else if(mode==2) rgb=horizon(p,clockTime);
    else if(mode==3) rgb=silk(p,clockTime);
    else if(mode==4) rgb=meters(qt_TexCoord0);
    else if(mode==5) rgb=spectrometer(p,clockTime);
    else if(mode==6) rgb=scope(p,clockTime);
    else if(mode==7) rgb=spectrum(p);
    else if(mode==8) rgb=plasma(p,clockTime);
    else if(mode==9) rgb=terrain(p,clockTime);
    else rgb=prism(p,clockTime);
    if(mode!=4) rgb*=1.-.34*smoothstep(.35,.78,length(p));
    fragColor=qt_Opacity*vec4(rgb,1.);
}
