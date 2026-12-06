#pragma once
#include <d3d9.h>
#include <d3dcompiler.h>
#include <cmath>
#include <cstring>
#include <atomic>
#include <vector>
#include "ShaderCode.h"

namespace Sun {
inline bool enabled=true;
inline float azimuth=35,elevation=28,radius=1.2f,halo=6.0f,intensity=.85f;
inline std::atomic<unsigned long> pairs{},draws{},fallbacks{},compileFailures{};
inline std::atomic<long> compileResult{};
inline float Radians(float degrees){return degrees*.01745329251994329577f;}
inline void Constants(float weight,float direction[4],float shape[4]) {
    float a=Radians(azimuth),e=Radians(elevation);
    direction[0]=std::cos(a)*std::cos(e);
    direction[1]=std::sin(a)*std::cos(e);
    direction[2]=std::sin(e);
    direction[3]=weight;
    shape[0]=std::cos(Radians(radius));
    shape[1]=std::cos(Radians(halo));
    shape[2]=std::cos(Radians(radius*.65f));
    shape[3]=intensity;
}
inline bool ExtendVertex(std::vector<Word>& code) {
    // The verified sky VS only writes TEXCOORD0 and TEXCOORD1.
    // Supply the sky mesh's unprojected position as a third interpolator.
    if(code.size()<2||code.front()!=0xfffe0101||code.back()!=0xffff)return false;
    const Word add[]={1,0xe00f0002,0x90e40000};
    code.insert(code.end()-1,add,add+3);return true;
}
inline const char* Source=R"HLSL(
sampler2D Sky0 : register(s0);
sampler2D Sky1 : register(s1);
float4 Morph : register(c0);
float4 Direction : register(c8);
float4 Shape : register(c9);
float4 main(float4 color : COLOR0, float2 uv0 : TEXCOORD0,
            float2 uv1 : TEXCOORD1, float3 localPosition : TEXCOORD2) : COLOR0
{
    float4 base = saturate(lerp(tex2D(Sky1,uv1),tex2D(Sky0,uv0),Morph.x)*color);
    float blend = Direction.w;
    float3 sky = base.rgb*(1.0-0.45*blend) + float3(0.33,0.48,0.68)*blend;
    float alignment = dot(normalize(localPosition),Direction.xyz);
    float disc = smoothstep(Shape.x,Shape.z,alignment);
    float glow = smoothstep(Shape.y,Shape.x,alignment);
    sky += float3(1.0,0.70,0.32)*(disc+0.20*glow)*Shape.w*blend;
    return float4(saturate(sky),base.a);
}
)HLSL";
inline bool BuildPixel(IDirect3DDevice9* device,IDirect3DPixelShader9** out) {
    *out=nullptr;
    D3DCAPS9 caps{};
    if(FAILED(device->GetDeviceCaps(&caps))||caps.PixelShaderVersion<D3DPS_VERSION(2,0)){
        ++compileFailures;compileResult=D3DERR_NOTAVAILABLE;return false;
    }
    // Optional Windows system compiler; no additional redistributable is bundled.
    HMODULE compiler=LoadLibraryW(L"d3dcompiler_47.dll");
    if(!compiler){++compileFailures;compileResult=HRESULT_FROM_WIN32(GetLastError());return false;}
    auto compile=reinterpret_cast<decltype(&D3DCompile)>(GetProcAddress(compiler,"D3DCompile"));
    ID3DBlob* code=nullptr;ID3DBlob* errors=nullptr;
    HRESULT hr=compile?compile(Source,std::strlen(Source),"UG2Sun",nullptr,nullptr,"main","ps_2_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors):E_NOTIMPL;
    if(SUCCEEDED(hr)&&code)hr=device->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),out);
    if(errors)errors->Release();if(code)code->Release();FreeLibrary(compiler);
    compileResult=hr;if(FAILED(hr)||!*out){++compileFailures;return false;}return true;
}
}
