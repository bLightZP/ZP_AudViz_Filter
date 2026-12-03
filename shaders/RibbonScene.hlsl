cbuffer Frame : register(b0) {
    float4 geometry; // aspect, delta, inverse flow size
    float4 phase;
    float4 motion;
    float4 levels;
    float4 stereo;
    float4 view;
    float4 waveform[128];
    float4 articulation, strikes[3];
};
cbuffer PostSettings : register(b1) { float4 passInfo; };
Texture2D image0 : register(t0);
Texture2D image1 : register(t1);
SamplerState linearClamp : register(s0);
struct Vertex { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
Vertex vs_main(uint id : SV_VertexID) {
    Vertex o; o.uv=float2((id<<1)&2,id&2);
    o.position=float4(o.uv*float2(2,-2)+float2(-1,1),0,1); return o;
}
float edge(float2 uv) {
    return smoothstep(0.025,0.12,uv.x)*smoothstep(0.025,0.12,1-uv.x)*
        smoothstep(0.025,0.12,uv.y)*smoothstep(0.025,0.12,1-uv.y);
}
float2 waves(float u) {
    float p=saturate(u)*127; uint i=min(126,(uint)p);
    return lerp(waveform[i].xy,waveform[i+1].xy,p-i);
}
#include "TransientMarks.hlsli"
float3 ribbons(float2 uv) {
    float x=(uv.x*2-1)*min(geometry.x,2.5), y=uv.y*2-1;
    float2 samples=waves(uv.x)*.60+.20*(waves(uv.x-1./127)+waves(uv.x+1./127));
    float2 spectralIndex=float2(uv.x,1-uv.x);
    float bass=articulation.x,mid=articulation.y,treble=articulation.z;
    float beat=passingMark(abs(x),strikes[0],2.8,.17);
    float twist=2.8*x+phase.y+.43*sin(phase.x)+beat*.67;
    float bend=.31*x+.34*sin(x*1.34+phase.x);
    float spread=.24+.08*stereo.w+.34*bass;
    float3 plum=float3(.35,.009,.23), turquoise=float3(.012,.74,.65);
    float3 red=lerp(plum,float3(1.58,.24,.065),.5+.5*cos(phase.w));
    float3 blue=lerp(turquoise,float3(.17,.18,1.22),.5+.5*sin(phase.w));
    float3 light=0;
    [unroll] for (uint i=0;i<2;++i) {
        float side=i==0?1:-1;
        float center=bend+side*spread*sin(twist+.34*i)+samples[i]*(.29+.38*mid);
        float projection=.035+.14*abs(cos(twist+.34*i))+.044*bass;
        float pitch=1.11+.13*cos(twist*.64+i);
        float turn=floor((y-center)/pitch+.5);
        float d=(y-center-turn*pitch)/(projection*(1.12+.14*cos(turn*2+twist)));
        float winding=.5+.5*cos(turn*2.18+twist+i);
        float silk=saturate(1-d*d);
        float grainPhase=28*d+2.7*sin(2*d+twist)+3.2*mid*samples[i];
        float fiber=.5+.5*cos(grainPhase);
        float rim=rcp(1+190*(abs(d)-.89)*(abs(d)-.89));
        float glint=passingMark(spectralIndex[i],strikes[2],1.85,.047);
        float depth=.58+.42*(.5+.5*cos(twist+i*3.14159));
        float3 dye=lerp(i==0?blue:red,i==0?red:blue,.41*(1-winding));
        light+=dye*silk*(.10+.66*fiber*fiber)*depth*(.78+1.6*beat);
        light+=lerp(dye,float3(.9,.90,.64),.46)*rim*(.57+treble+2*glint);
        light+=dye*rcp(1+6*d*d)*(.08+.15*bass);
    }
    return light;
}
float2 flow(float2 uv) {
    float2 p=uv*2-1; float speed=.042+.13*articulation.x;
    return geometry.y*speed*float2((sin(p.y*4+phase.x)+0.35*sin(p.x*5-phase.y))/max(0.5,geometry.x),
        -cos(p.x*4+phase.y)+0.35*cos(p.y*5+phase.x));
}
float4 flow_main(Vertex input) : SV_TARGET {
    float2 uv=input.uv;
    float decay=exp(-geometry.y*0.85);
    float3 previous=image0.SampleLevel(linearClamp,uv+flow(uv),0).rgb;
    float damping=geometry.y*8*(1-edge(uv));
    float3 value=previous*decay/(1+damping+0.5*damping*damping)+ribbons(uv)*(1-decay)*0.85;
    return float4(min(value,3.5),1);
}
float4 blur_main(Vertex input) : SV_TARGET {
    float2 direction=passInfo.z<0.5?float2(geometry.z,0):float2(0,geometry.w);
    float3 sum=0; float weightSum=0;
    [unroll] for(int k=-4;k<=4;++k) {
        float weight=exp(-float(k*k)/(2*2.1*2.1));
        float3 color=image0.SampleLevel(linearClamp,input.uv+direction*k,0).rgb;
        if(passInfo.z<0.5) color=max(0,color-0.28);
        sum+=color*weight; weightSum+=weight;
    }
    return float4(sum/weightSum,1);
}
float3 background(float2 uv) {
    float3 base=lerp(float3(0.0014,0.003,0.008),float3(0.0022,0.006,0.014),uv.x*0.3+uv.y*0.7);
    float2 p=uv*2-1; p.x*=geometry.x;
    float atmosphere=max(0,1-0.18*p.x*p.x-0.65*p.y*p.y)*edge(uv);
    float field=0.5+0.5*sin(p.x*1.1+p.y*0.8+motion.x);
    return base+float3(0.006,0.011,0.025)*atmosphere*field;
}
float4 compose_main(Vertex input) : SV_TARGET {
    float2 uv=input.uv;
    float3 history=image0.SampleLevel(linearClamp,uv,0).rgb;
    float3 bloom=image1.SampleLevel(linearClamp,uv,0).rgb;
    // The stage lighting falls away only in the four extreme corners;
    // along each edge the helix continues through the frame at full strength.
    float2 margin=min(uv,1-uv)*float2(geometry.x,1);
    float cornerFalloff=smoothstep(.0025,.0144,dot(margin,margin));
    float3 radiance=background(uv)+(ribbons(uv)*.78+history*.95+bloom*.60)*cornerFalloff;
    // Smooth bounded shoulder, then SDR encoding. No feedback is tone mapped.
    float3 color=pow(max(0,radiance)/(1+max(0,radiance)),1.0/2.2);
    return float4(saturate(color),1);
}

// Transfer normalized feedback into a differently sized simulation grid.
float4 ps_copy(Vertex input) : SV_TARGET {
    return image0.SampleLevel(linearClamp, input.uv, 0);
}
