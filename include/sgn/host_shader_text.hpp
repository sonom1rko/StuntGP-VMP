#pragma once
#include <stdexcept>
#include <string>

// NEW, porting macOS/Linux (Fase 4.7): the HLSL of the polygon, gamma and resolve passes and of their
// variants, moved without change out of polygon_d3d12.cpp, sdr_gamma_d3d12.cpp, renderer.cpp and
// host_post_process_d3d12.cpp. One
// source for every backend: D3D12 compiles these strings at run time, Vulkan and Metal at build time
// through tools/porting/shader_text.cpp. The comments of each variant stayed with its text.
namespace sgn::host_shader_text
{
// R28 HUD split and bloom, from host_post_process_d3d12.cpp, which describes the passes.
inline constexpr char post_process[] = R"(
Texture2D<float4> image : register(t0);
Texture2D<float4> extra : register(t1);
SamplerState bilinear : register(s0);
cbuffer Constants : register(b0) { float2 rcp_target; float2 rcp_image; float2 rcp_extra; float strength; float unused; };
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 p=float2((id<<1)&2,id&2);
    return float4(p*float2(2,-2)+float2(-1,1),0,1);
}
float3 at(Texture2D<float4> t,float2 uv) { return t.SampleLevel(bilinear,uv,0).rgb; }
float3 tent(Texture2D<float4> t,float2 uv,float2 h) {
    float3 sum=at(t,uv+float2(-2.0*h.x,0))+at(t,uv+float2(2.0*h.x,0))+at(t,uv+float2(0,-2.0*h.y))+at(t,uv+float2(0,2.0*h.y));
    sum+=(at(t,uv+float2(-h.x,-h.y))+at(t,uv+float2(h.x,-h.y))+at(t,uv+float2(-h.x,h.y))+at(t,uv+float2(h.x,h.y)))*2.0;
    return sum*(1.0/12.0);
}
float4 reduce4(float4 position : SV_Position) : SV_Target {
    float2 corner=floor(position.xy)*4.0;
    float3 sum=at(image,(corner+float2(1,1))*rcp_image)+at(image,(corner+float2(3,1))*rcp_image)
              +at(image,(corner+float2(1,3))*rcp_image)+at(image,(corner+float2(3,3))*rcp_image);
    return float4(sum*0.25,1);
}
float4 down(float4 position : SV_Position) : SV_Target {
    float2 uv=position.xy*rcp_target;
    float2 o=rcp_image;
    float3 sum=at(image,uv)*4.0+at(image,uv-o)+at(image,uv+o)+at(image,uv+float2(o.x,-o.y))+at(image,uv+float2(-o.x,o.y));
    return float4(sum*0.125,1);
}
float4 up(float4 position : SV_Position) : SV_Target {
    float2 uv=position.xy*rcp_target;
    return float4(tent(image,uv,rcp_image*0.5)+extra.Load(int3(int2(position.xy),0)).rgb,1);
}
#if FXAA
float luma(float3 rgb) { return dot(rgb,float3(0.299,0.587,0.114)); }
float luma_at(float2 p) { return luma(image.SampleLevel(bilinear,p,0).rgb); }
static const float steps[8]={1.0,1.5,2.0,2.0,2.0,2.0,4.0,8.0};
float3 fxaa(float2 posM,float3 rgbM) {
    float lumaM=luma(rgbM);
    float lumaS=luma(image.SampleLevel(bilinear,posM,0,int2( 0, 1)).rgb);
    float lumaE=luma(image.SampleLevel(bilinear,posM,0,int2( 1, 0)).rgb);
    float lumaN=luma(image.SampleLevel(bilinear,posM,0,int2( 0,-1)).rgb);
    float lumaW=luma(image.SampleLevel(bilinear,posM,0,int2(-1, 0)).rgb);
    float rangeMax=max(max(lumaN,lumaW),max(lumaE,max(lumaS,lumaM)));
    float rangeMin=min(min(lumaN,lumaW),min(lumaE,min(lumaS,lumaM)));
    float range=rangeMax-rangeMin;
    if(range<max(0.0833,rangeMax*0.166)) return rgbM;
    float lumaNW=luma(image.SampleLevel(bilinear,posM,0,int2(-1,-1)).rgb);
    float lumaSE=luma(image.SampleLevel(bilinear,posM,0,int2( 1, 1)).rgb);
    float lumaNE=luma(image.SampleLevel(bilinear,posM,0,int2( 1,-1)).rgb);
    float lumaSW=luma(image.SampleLevel(bilinear,posM,0,int2(-1, 1)).rgb);
    float lumaNS=lumaN+lumaS;
    float lumaWE=lumaW+lumaE;
    float lumaNESE=lumaNE+lumaSE;
    float lumaNWNE=lumaNW+lumaNE;
    float lumaNWSW=lumaNW+lumaSW;
    float lumaSWSE=lumaSW+lumaSE;
    float edgeHorz=abs(-2.0*lumaW+lumaNWSW)+abs(-2.0*lumaM+lumaNS)*2.0+abs(-2.0*lumaE+lumaNESE);
    float edgeVert=abs(-2.0*lumaS+lumaSWSE)+abs(-2.0*lumaM+lumaWE)*2.0+abs(-2.0*lumaN+lumaNWNE);
    bool horzSpan=edgeHorz>=edgeVert;
    float subpixA=(lumaNS+lumaWE)*2.0+lumaNWSW+lumaNESE;
    if(!horzSpan) { lumaN=lumaW; lumaS=lumaE; }
    float lengthSign=horzSpan?rcp_target.y:rcp_target.x;
    float subpixB=subpixA*(1.0/12.0)-lumaM;
    float gradientN=lumaN-lumaM;
    float gradientS=lumaS-lumaM;
    float lumaNN=lumaN+lumaM;
    float lumaSS=lumaS+lumaM;
    bool pairN=abs(gradientN)>=abs(gradientS);
    float gradient=max(abs(gradientN),abs(gradientS));
    if(pairN) lengthSign=-lengthSign;
    float subpixC=saturate(abs(subpixB)/range);
    float2 posB=posM;
    float2 offNP=horzSpan?float2(rcp_target.x,0.0):float2(0.0,rcp_target.y);
    if(horzSpan) posB.y+=lengthSign*0.5; else posB.x+=lengthSign*0.5;
    if(!pairN) lumaNN=lumaSS;
    float gradientScaled=gradient*0.25;
    float lumaMM=lumaM-lumaNN*0.5;
    bool lumaMLTZero=lumaMM<0.0;
    float2 posN=posB-offNP*steps[0];
    float2 posP=posB+offNP*steps[0];
    float lumaEndN=luma_at(posN)-lumaNN*0.5;
    float lumaEndP=luma_at(posP)-lumaNN*0.5;
    bool doneN=abs(lumaEndN)>=gradientScaled;
    bool doneP=abs(lumaEndP)>=gradientScaled;
    if(!doneN) posN-=offNP*steps[1];
    if(!doneP) posP+=offNP*steps[1];
    [unroll] for(uint i=2;i<8;++i) {
        if(!doneN) { lumaEndN=luma_at(posN)-lumaNN*0.5; doneN=abs(lumaEndN)>=gradientScaled; }
        if(!doneP) { lumaEndP=luma_at(posP)-lumaNN*0.5; doneP=abs(lumaEndP)>=gradientScaled; }
        if(!doneN) posN-=offNP*steps[i];
        if(!doneP) posP+=offNP*steps[i];
    }
    float dstN=horzSpan?posM.x-posN.x:posM.y-posN.y;
    float dstP=horzSpan?posP.x-posM.x:posP.y-posM.y;
    bool goodSpanN=(lumaEndN<0.0)!=lumaMLTZero;
    bool goodSpanP=(lumaEndP<0.0)!=lumaMLTZero;
    float spanLength=dstP+dstN;
    bool directionN=dstN<dstP;
    float dst=min(dstN,dstP);
    bool goodSpan=directionN?goodSpanN:goodSpanP;
    float subpixF=(-2.0*subpixC+3.0)*subpixC*subpixC;
    float pixelOffset=0.5-dst/spanLength;
    float pixelOffsetSubpix=max(goodSpan?pixelOffset:0.0,subpixF*subpixF*0.75);
    float2 pos=posM;
    if(horzSpan) pos.y+=pixelOffsetSubpix*lengthSign; else pos.x+=pixelOffsetSubpix*lengthSign;
    return image.SampleLevel(bilinear,pos,0).rgb;
}
#endif
float4 composite(float4 position : SV_Position) : SV_Target {
#if FXAA
    float4 pixel=image.Load(int3(int2(position.xy),0));
    float3 rgb=fxaa(position.xy*rcp_target,pixel.rgb);
#if BLOOM
    rgb+=strength*tent(extra,position.xy*rcp_target,rcp_extra*0.5);
#endif
    return float4(rgb,pixel.a);
#else
    return float4(strength*tent(extra,position.xy*rcp_target,rcp_extra*0.5),0);
#endif
}
)";
inline constexpr char polygon[] = R"(
cbuffer State:register(b0) {
    float2 size; uint alpha_enable,alpha_ref;
    uint alpha_func,specular_enable,enabled0,enabled1;
    uint4 color0,alpha0,color1,alpha1;
};
Texture2D texture0:register(t0); Texture2D texture1:register(t1);
SamplerState sampler0:register(s0); SamplerState sampler1:register(s1);
struct Input {float4 p:POSITION;uint diffuse:COLOR0;uint specular:COLOR1;float4 uv:TEXCOORD0;};
struct Output {float4 p:SV_POSITION;noperspective float4 diffuse:COLOR0;noperspective float4 specular:COLOR1;float4 uv:TEXCOORD0;};
float4 unpack(uint x){return float4((x>>16)&255,(x>>8)&255,x&255,x>>24)/255.0;}
Output vs(Input v){Output o;float w=rcp(v.p.w);
    // New D3D12 raster convention: legacy pixel centers are at integer XY.
    o.p=float4(((v.p.xy+0.5)/size*2.0-1.0)*float2(1,-1)*w,v.p.z*w,w);
    o.diffuse=unpack(v.diffuse);o.specular=unpack(v.specular);o.uv=v.uv;return o;
}
float4 argument(uint arg,float4 diffuse,float4 current,float4 tex){return arg==0?diffuse:arg==1?current:tex;}
float4 operation(uint op,float4 a,float4 b){
    if(op==2)return a;if(op==3)return b;if(op==4)return a*b;
    if(op==5)return saturate(a*b*2);if(op==6)return saturate(a*b*4);return saturate(a+b);
}
float4 stage(uint4 c,uint4 a,float4 diffuse,float4 current,float4 tex){
    float3 rgb=operation(c.x,argument(c.y,diffuse,current,tex),argument(c.z,diffuse,current,tex)).rgb;
    float alpha=operation(a.x,argument(a.y,diffuse,current,tex),argument(a.z,diffuse,current,tex)).a;
    return saturate(float4(rgb,alpha));
}
bool compare_alpha(uint a,uint b){
    if(alpha_func==1)return false;if(alpha_func==2)return a<b;if(alpha_func==3)return a==b;
    if(alpha_func==4)return a<=b;if(alpha_func==5)return a>b;if(alpha_func==6)return a!=b;
    return alpha_func==7?a>=b:true;
}
float4 ps(Output i):SV_TARGET {
    float4 c=i.diffuse;
    if(enabled0!=0){c=stage(color0,alpha0,i.diffuse,c,texture0.Sample(sampler0,color0.w==0?i.uv.xy:i.uv.zw));
        if(enabled1!=0)c=stage(color1,alpha1,i.diffuse,c,texture1.Sample(sampler1,color1.w==0?i.uv.xy:i.uv.zw));}
    if(specular_enable!=0)c.rgb=saturate(c.rgb+i.specular.rgb);
    if(alpha_enable!=0&&!compare_alpha((uint)round(saturate(c.a)*255.0),alpha_ref))discard;
    return c;
}
)";
inline constexpr char gamma[] = R"(
Texture2D<float4> image : register(t0);
cbuffer Gamma : register(b0) { uint4 words[192]; };
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 p=float2((id<<1)&2,id&2);
    return float4(p*float2(2,-2)+float2(-1,1),0,1);
}
uint entry(uint index) { return words[index>>2][index&3]; }
float4 ps(float4 position : SV_Position) : SV_Target {
    float4 pixel=image.Load(int3(int2(position.xy),0));
    uint3 index=(uint3)floor(saturate(pixel.rgb)*255.0+0.5);
    float3 rgb=float3(entry(index.r),entry(256+index.g),entry(512+index.b))/65535.0;
    return float4(rgb,pixel.a);
}
)";
inline constexpr char fxaa[] = R"(
Texture2D<float4> image : register(t0);
SamplerState bilinear : register(s0);
cbuffer Gamma : register(b0) { uint4 words[192]; };
cbuffer Frame : register(b1) { float2 rcp_frame; float2 unused; };
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 p=float2((id<<1)&2,id&2);
    return float4(p*float2(2,-2)+float2(-1,1),0,1);
}
uint entry(uint index) { return words[index>>2][index&3]; }
float luma(float3 rgb) { return dot(rgb,float3(0.299,0.587,0.114)); }
float luma_at(float2 p) { return luma(image.SampleLevel(bilinear,p,0).rgb); }
static const float steps[8]={1.0,1.5,2.0,2.0,2.0,2.0,4.0,8.0};
float3 fxaa(float2 posM,float3 rgbM) {
    float lumaM=luma(rgbM);
    float lumaS=luma(image.SampleLevel(bilinear,posM,0,int2( 0, 1)).rgb);
    float lumaE=luma(image.SampleLevel(bilinear,posM,0,int2( 1, 0)).rgb);
    float lumaN=luma(image.SampleLevel(bilinear,posM,0,int2( 0,-1)).rgb);
    float lumaW=luma(image.SampleLevel(bilinear,posM,0,int2(-1, 0)).rgb);
    float rangeMax=max(max(lumaN,lumaW),max(lumaE,max(lumaS,lumaM)));
    float rangeMin=min(min(lumaN,lumaW),min(lumaE,min(lumaS,lumaM)));
    float range=rangeMax-rangeMin;
    if(range<max(0.0833,rangeMax*0.166)) return rgbM;
    float lumaNW=luma(image.SampleLevel(bilinear,posM,0,int2(-1,-1)).rgb);
    float lumaSE=luma(image.SampleLevel(bilinear,posM,0,int2( 1, 1)).rgb);
    float lumaNE=luma(image.SampleLevel(bilinear,posM,0,int2( 1,-1)).rgb);
    float lumaSW=luma(image.SampleLevel(bilinear,posM,0,int2(-1, 1)).rgb);
    float lumaNS=lumaN+lumaS;
    float lumaWE=lumaW+lumaE;
    float lumaNESE=lumaNE+lumaSE;
    float lumaNWNE=lumaNW+lumaNE;
    float lumaNWSW=lumaNW+lumaSW;
    float lumaSWSE=lumaSW+lumaSE;
    float edgeHorz=abs(-2.0*lumaW+lumaNWSW)+abs(-2.0*lumaM+lumaNS)*2.0+abs(-2.0*lumaE+lumaNESE);
    float edgeVert=abs(-2.0*lumaS+lumaSWSE)+abs(-2.0*lumaM+lumaWE)*2.0+abs(-2.0*lumaN+lumaNWNE);
    bool horzSpan=edgeHorz>=edgeVert;
    float subpixA=(lumaNS+lumaWE)*2.0+lumaNWSW+lumaNESE;
    if(!horzSpan) { lumaN=lumaW; lumaS=lumaE; }
    float lengthSign=horzSpan?rcp_frame.y:rcp_frame.x;
    float subpixB=subpixA*(1.0/12.0)-lumaM;
    float gradientN=lumaN-lumaM;
    float gradientS=lumaS-lumaM;
    float lumaNN=lumaN+lumaM;
    float lumaSS=lumaS+lumaM;
    bool pairN=abs(gradientN)>=abs(gradientS);
    float gradient=max(abs(gradientN),abs(gradientS));
    if(pairN) lengthSign=-lengthSign;
    float subpixC=saturate(abs(subpixB)/range);
    float2 posB=posM;
    float2 offNP=horzSpan?float2(rcp_frame.x,0.0):float2(0.0,rcp_frame.y);
    if(horzSpan) posB.y+=lengthSign*0.5; else posB.x+=lengthSign*0.5;
    if(!pairN) lumaNN=lumaSS;
    float gradientScaled=gradient*0.25;
    float lumaMM=lumaM-lumaNN*0.5;
    bool lumaMLTZero=lumaMM<0.0;
    float2 posN=posB-offNP*steps[0];
    float2 posP=posB+offNP*steps[0];
    float lumaEndN=luma_at(posN)-lumaNN*0.5;
    float lumaEndP=luma_at(posP)-lumaNN*0.5;
    bool doneN=abs(lumaEndN)>=gradientScaled;
    bool doneP=abs(lumaEndP)>=gradientScaled;
    if(!doneN) posN-=offNP*steps[1];
    if(!doneP) posP+=offNP*steps[1];
    [unroll] for(uint i=2;i<8;++i) {
        if(!doneN) { lumaEndN=luma_at(posN)-lumaNN*0.5; doneN=abs(lumaEndN)>=gradientScaled; }
        if(!doneP) { lumaEndP=luma_at(posP)-lumaNN*0.5; doneP=abs(lumaEndP)>=gradientScaled; }
        if(!doneN) posN-=offNP*steps[i];
        if(!doneP) posP+=offNP*steps[i];
    }
    float dstN=horzSpan?posM.x-posN.x:posM.y-posN.y;
    float dstP=horzSpan?posP.x-posM.x:posP.y-posM.y;
    bool goodSpanN=(lumaEndN<0.0)!=lumaMLTZero;
    bool goodSpanP=(lumaEndP<0.0)!=lumaMLTZero;
    float spanLength=dstP+dstN;
    bool directionN=dstN<dstP;
    float dst=min(dstN,dstP);
    bool goodSpan=directionN?goodSpanN:goodSpanP;
    float subpixF=(-2.0*subpixC+3.0)*subpixC*subpixC;
    float pixelOffset=0.5-dst/spanLength;
    float pixelOffsetSubpix=max(goodSpan?pixelOffset:0.0,subpixF*subpixF*0.75);
    float2 pos=posM;
    if(horzSpan) pos.y+=pixelOffsetSubpix*lengthSign; else pos.x+=pixelOffsetSubpix*lengthSign;
    return image.SampleLevel(bilinear,pos,0).rgb;
}
float4 ps(float4 position : SV_Position) : SV_Target {
    float4 pixel=image.Load(int3(int2(position.xy),0));
    float3 smoothed=fxaa(position.xy*rcp_frame,pixel.rgb);
    uint3 index=(uint3)floor(saturate(smoothed)*255.0+0.5);
    float3 rgb=float3(entry(index.r),entry(256+index.g),entry(512+index.b))/65535.0;
    return float4(rgb,pixel.a);
}
)";
inline constexpr char linear_resolve[] = R"(
Texture2DMS<float4> image : register(t0);
cbuffer Resolve : register(b0) { uint samples; uint3 unused; };
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 p=float2((id<<1)&2,id&2);
    return float4(p*float2(2,-2)+float2(-1,1),0,1);
}
float3 to_linear(float3 c) { return c<=0.04045?c/12.92:pow(abs((c+0.055)/1.055),2.4); }
float3 to_display(float3 l) { return l<=0.0031308?l*12.92:1.055*pow(abs(l),1.0/2.4)-0.055; }
float4 ps(float4 position : SV_Position) : SV_Target {
    int2 p=int2(position.xy);
    float4 first=image.Load(p,0);
    bool identical=true;
    float3 light=to_linear(first.rgb);
    float alpha=first.a;
    for(uint i=1;i<samples;++i) {
        float4 s=image.Load(p,i);
        identical=identical&&all(s==first);
        light+=to_linear(s.rgb);
        alpha+=s.a;
    }
    if(identical) return first;
    return float4(saturate(to_display(light/(float)samples)),alpha/(float)samples);
}
)";

// NEW HOST (R23) alpha-to-coverage PS variant: the same shader text with only
// the alpha-test discard replaced. For the ordered comparisons (LESS, LESSEQUAL,
// GREATER, GREATEREQUAL) the output alpha becomes the pass coverage, sharpened
// around the exact byte threshold of the D3D7 test (half coverage there, full
// or none one screen-space alpha gradient away), and the PSO enables
// AlphaToCoverage. NEVER/EQUAL/NOTEQUAL/ALWAYS keep the exact discard. The
// default PS above is compiled from its unchanged bytes.
inline void apply_alpha_to_coverage_text(std::string &text)
{
    const std::string test =
        "    if(alpha_enable!=0&&!compare_alpha((uint)round(saturate(c.a)*255.0),alpha_ref))discard;";
    const auto at = text.find(test);
    if (at == std::string::npos || text.find(test, at + 1) != std::string::npos)
        throw std::logic_error("polygon alpha-to-coverage PS test text");
    // Embedded HLSL: one shader line per string literal, kept unsplit.
    // clang-format off
    text.replace(at, test.size(),
        "    float coverage_alpha=saturate(c.a)*255.0;float coverage_edge=max(fwidth(coverage_alpha),0.0625);\n"
        "    if(alpha_enable!=0){\n"
        "        if(alpha_func==2||alpha_func==4||alpha_func==5||alpha_func==7){\n"
        "            float threshold=(float)alpha_ref+((alpha_func==4||alpha_func==5)?0.5:-0.5);\n"
        "            c.a=saturate(((alpha_func>=5)?coverage_alpha-threshold:threshold-coverage_alpha)/coverage_edge+0.5);\n"
        "        }else if(!compare_alpha((uint)round(saturate(c.a)*255.0),alpha_ref))discard;\n"
        "    }");
    // clang-format on
}
// NEW HOST (R28) smooth magnification PS variant (opt-in): the same shader text
// with only the two stage Sample calls replaced. Where the texture is
// magnified (screen-space UV derivatives under one texel on both axes) the
// stage is reconstructed with a Catmull-Rom bicubic (9 bilinear taps at level
// 0, the separable weights folded into bilinear positions); elsewhere it is
// sampled with SampleGrad and the pixel's own UV gradients (same filtering as
// Sample). The recorder selects this variant only for draws whose enabled
// stages all request LINEAR min and mag filtering and whose vertices are not
// all at one RHW (screen-flat 2D art such as the HUD, text and menus keeps the
// default PS; point-sampled stages never get it). Composable with A2C.
inline void apply_smooth_magnification_text(std::string &text)
{
    const auto replace_once = [&text](const std::string &from, const std::string &to) {
        const auto at = text.find(from);
        if (at == std::string::npos || text.find(from, at + 1) != std::string::npos)
            throw std::logic_error("polygon smooth magnification PS text");
        text.replace(at, from.size(), to);
    };
    replace_once("texture0.Sample(sampler0,", "smooth_sample(texture0,sampler0,");
    replace_once("texture1.Sample(sampler1,", "smooth_sample(texture1,sampler1,");
    // Embedded HLSL: one shader line per string literal, kept unsplit.
    // clang-format off
    replace_once("float4 ps(Output i):SV_TARGET {",
        "float4 catmull_rom(Texture2D t,SamplerState s,float2 uv,float2 size){\n"
        "    float2 p=uv*size;float2 t1=floor(p-0.5)+0.5;float2 f=p-t1;\n"
        "    float2 w0=f*(-0.5+f*(1.0-0.5*f));float2 w1=1.0+f*f*(-2.5+1.5*f);\n"
        "    float2 w2=f*(0.5+f*(2.0-1.5*f));float2 w3=f*f*(-0.5+0.5*f);float2 w12=w1+w2;\n"
        "    float2 c0=(t1-1.0)/size;float2 c12=(t1+w2/w12)/size;float2 c3=(t1+2.0)/size;\n"
        "    float4 r=t.SampleLevel(s,float2(c0.x,c0.y),0)*(w0.x*w0.y)+t.SampleLevel(s,float2(c12.x,c0.y),0)*(w12.x*w0.y)+t.SampleLevel(s,float2(c3.x,c0.y),0)*(w3.x*w0.y);\n"
        "    r+=t.SampleLevel(s,float2(c0.x,c12.y),0)*(w0.x*w12.y)+t.SampleLevel(s,float2(c12.x,c12.y),0)*(w12.x*w12.y)+t.SampleLevel(s,float2(c3.x,c12.y),0)*(w3.x*w12.y);\n"
        "    r+=t.SampleLevel(s,float2(c0.x,c3.y),0)*(w0.x*w3.y)+t.SampleLevel(s,float2(c12.x,c3.y),0)*(w12.x*w3.y)+t.SampleLevel(s,float2(c3.x,c3.y),0)*(w3.x*w3.y);\n"
        "    return saturate(r);\n"
        "}\n"
        "float4 smooth_sample(Texture2D t,SamplerState s,float2 uv){\n"
        "    float2 gx=ddx(uv);float2 gy=ddy(uv);uint w,h,levels;t.GetDimensions(0,w,h,levels);\n"
        "    float2 size=float2(w,h);float2 tx=gx*size;float2 ty=gy*size;\n"
        "    float4 result;\n"
        "    [branch] if(max(dot(tx,tx),dot(ty,ty))<1.0) result=catmull_rom(t,s,uv,size); else result=t.SampleGrad(s,uv,gx,gy);\n"
        "    return result;\n"
        "}\n"
        "float4 ps(Output i):SV_TARGET {");
    // clang-format on
}
// NEW HOST (R27) smooth gradients: the dithered variant of a gamma pass is the
// same shader text with only the final store replaced (the plain and FXAA
// passes above are compiled from their unchanged bytes).
//  - Full scale: the game builds its ramp as 8-bit value x step with step 255
//    for the neutral ramp (retail_lighting.cpp set_light_gamma: entry i = i*255,
//    top 65025), while an identity D3D ramp is i*257 (top 65535). Dividing by
//    65535 turns the neutral game white into 253.02 (the audit's "white = 253").
//    The dithered pass divides each channel by its own top entry clamped to
//    [65025, 65535]: the neutral game ramp becomes the exact identity (white
//    255), an i*257 ramp is unchanged, a lifted ramp is rescaled by at most
//    1/65025 * its lift share (< 1 %) so its top also reaches 255.
//  - Dither: static interleaved-gradient noise n in [0,1) per pixel (a low-
//    discrepancy, blue-noise-like pattern), the same for R, G and B (luma-only,
//    no colour noise). code = floor(v*255 + n) is an unbiased +-0.5 LSB dither
//    (its mean is exactly v*255), so the 16-bit ramp precision survives the
//    8-bit store as fine noise instead of bands. Values that already sit on an
//    8-bit code (within 1/1000 LSB) are snapped first and NEVER change: black
//    stays 0, white stays 255, every exact code of an identity image stays
//    exact. The pattern depends only on the pixel position, never on time, so
//    it is temporally stable (no shimmer on static or interpolated frames).
inline std::string dithered_text(const char *text, bool has_frame_cbuffer)
{
    std::string result(text);
    const auto replace_once = [&result](const std::string &from, const std::string &to) {
        const auto at = result.find(from);
        if (at == std::string::npos || result.find(from, at + 1) != std::string::npos)
            throw std::logic_error("gamma dither variant: shader text anchor");
        result.replace(at, from.size(), to);
    };
    const std::string frame_cbuffer = "cbuffer Frame : register(b1) { float2 rcp_frame; float2 unused; };";
    const std::string smooth_cbuffer =
        "cbuffer Frame : register(b1) { float2 rcp_frame; float2 unused; float4 full_scale; };";
    const std::string entry = "uint entry(uint index) { return words[index>>2][index&3]; }";
    const std::string store =
        "float3 smooth_store(float3 rgb,float2 position) {\n"
        "    float noise=frac(52.9829189*frac(dot(floor(position),float2(0.06711056,0.00583715))));\n"
        "    float3 x=saturate(rgb)*255.0;\n"
        "    float3 nearest=round(x);\n"
        "    x=abs(x-nearest)<0.001?nearest:x;\n"
        "    return min(floor(x+noise),255.0)/255.0;\n"
        "}";
    if (has_frame_cbuffer)
    {
        replace_once(frame_cbuffer, smooth_cbuffer);
        replace_once(entry, entry + "\n" + store);
    }
    else
        replace_once(entry, entry + "\n" + smooth_cbuffer + "\n" + store);
    replace_once("    float3 rgb=float3(entry(index.r),entry(256+index.g),entry(512+index.b))/65535.0;\n"
                 "    return float4(rgb,pixel.a);",
                 "    float3 rgb=float3(entry(index.r),entry(256+index.g),entry(512+index.b))/full_scale.rgb;\n"
                 "    return float4(smooth_store(rgb,position.xy),pixel.a);");
    return result;
}
} // namespace sgn::host_shader_text
