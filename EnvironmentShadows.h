#pragma once
#include <d3d9.h>
#include <d3dcompiler.h>
#include <array>
#include <vector>
#include <cmath>
#include <cstring>
#include <atomic>
#include <algorithm>
#include <unordered_map>
#include <cstdint>
#include "SunShader.h"
#include "ShaderCatalog.h"

namespace Shadows {
inline bool enabled=true;
inline bool worldFallback=true;
inline UINT resolution=1024, maxCasters=2200,maxReceivers=3000;
inline float extent=110, depthRange=280, strength=.48f,bias=.0060f;
inline UINT retentionMs=8000, minimumVisible=8;
inline UINT updateMs=120;
inline float edgeFade=.18f, filterRadius=.75f, depthSoftness=.0025f;
inline std::atomic<unsigned long> queued{},maps{},replayed{},receivers{},failures{},skipped{},alphaCasters{};
inline std::atomic<unsigned long> cached{},reused{},retainedReplays{},heldMaps{},anchorHits{},anchorFallbacks{},receiverShaders{},evictions{},sceneRejects{};
inline std::atomic<unsigned long> throttledMaps{},compactState{},stationaryMaps{},referenceRejects{};
inline std::atomic<unsigned long> directDraws{},unsupportedWorld{},duplicateRejected{},nativeViewAnchors{},unanchoredDraws{},instanceCasters{},referenceResets{};
inline std::atomic<long> lastError{};
using Mat=std::array<float,16>;
inline Mat Identity(){return {1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};}
inline Mat Mul(const Mat& a,const Mat& b) {
    Mat out{};for(int r=0;r<4;r++)for(int c=0;c<4;c++){double v=0;for(int k=0;k<4;k++)v+=double(a[r*4+k])*b[k*4+c];out[r*4+c]=float(v);}return out;
}
inline bool Inverse(const Mat& a,Mat& result) {
    double m[4][8]{};
    for(int r=0;r<4;r++){for(int c=0;c<4;c++){if(!std::isfinite(a[r*4+c]))return false;m[r][c]=a[r*4+c];}m[r][r+4]=1;}
    for(int c=0;c<4;c++){
        int p=c;for(int r=c+1;r<4;r++)if(std::abs(m[r][c])>std::abs(m[p][c]))p=r;
        if(std::abs(m[p][c])<1e-10)return false;
        for(int k=0;k<8;k++)std::swap(m[p][k],m[c][k]);
        double scale=m[c][c];for(int k=0;k<8;k++)m[c][k]/=scale;
        for(int r=0;r<4;r++)if(r!=c){double f=m[r][c];for(int k=0;k<8;k++)m[r][k]-=f*m[c][k];}
    }
    for(int r=0;r<4;r++)for(int c=0;c<4;c++)result[r*4+c]=float(m[r][c+4]);return true;
}
inline bool Matrix(IDirect3DDevice9* d,UINT reg,Mat& m){
    if(FAILED(d->GetVertexShaderConstantF(reg,m.data(),4)))return false;
    for(float x:m)if(!std::isfinite(x))return false;return true;
}
inline Mat MakeLight(const Mat& invView) {
    float dir[4],shape[4];Sun::Constants(1,dir,shape);
    float cx=invView[3],cy=invView[7],cz=invView[11];
    float horizontal=std::sqrt(dir[0]*dir[0]+dir[1]*dir[1]);
    float x[3]={-dir[1]/horizontal,dir[0]/horizontal,0};
    float z[3]={-dir[0],-dir[1],-dir[2]};
    float y[3]={z[1]*x[2]-z[2]*x[1],z[2]*x[0]-z[0]*x[2],z[0]*x[1]-z[1]*x[0]};
    auto dot=[&](const float* a){return a[0]*cx+a[1]*cy+a[2]*cz;};
    float texel=2*extent/float(resolution);
    float sx=std::floor(dot(x)/texel+.5f)*texel,sy=std::floor(dot(y)/texel+.5f)*texel;
    float sz=std::floor(dot(z)/texel+.5f)*texel;
    return {x[0]/extent,x[1]/extent,x[2]/extent,-sx/extent,
            y[0]/extent,y[1]/extent,y[2]/extent,-sy/extent,
            z[0]/depthRange,z[1]/depthRange,z[2]/depthRange,.5f-sz/depthRange,
            0,0,0,1};
}
template<class T> void Release(T*& p){if(p){p->Release();p=nullptr;}}
struct Mesh {
    IDirect3DVertexBuffer9* vb{};IDirect3DIndexBuffer9* ib{};IDirect3DVertexDeclaration9* decl{};IDirect3DBaseTexture9* texture{};
    UINT offset{},stride{},minVertex{},vertices{},start{},count{};INT baseVertex{};
    D3DPRIMITIVETYPE type{};
    Mat local{};float uv[4]{};float alpha{};
    ULONGLONG lastSeen{};unsigned long scene{};
    void Clear(){Release(vb);Release(ib);Release(decl);Release(texture);}
};
inline std::unordered_multimap<std::uint64_t,Mesh> meshes;
inline IDirect3DDevice9* device{};
inline IDirect3DTexture9* mapTexture[2]{};
inline IDirect3DSurface9* mapSurface[2]{},*mapDepth{},*sceneTarget{};
inline unsigned readMap=0;
inline IDirect3DVertexShader9* casterVS{},*receiverVS{},*paletteReceiverVS{};
inline IDirect3DPixelShader9* depthPS{},*alphaPS{},*shadowPS{};
inline constexpr unsigned directModeCount=11;
inline IDirect3DPixelShader9* directPS[directModeCount]{};
inline std::atomic<unsigned long> directModeCounts[directModeCount]{},fallbackWorldDraws{},unknownMaterial{},unsupportedFixed{},unsupportedProjection{},unsupportedTexture{},unsupportedVertex{},unsupportedState{},headlightReceivers{};
inline std::atomic<unsigned long long> lastUnknownPS{};
inline std::unordered_map<void*,IDirect3DVertexShader9*> litReceivers;
inline IDirect3DStateBlock9* mapState{},*overlayState{};
inline bool resourceAttempted{},paletteAttempted{},mapReady{},referenceReady{};
inline std::unordered_map<void*,IDirect3DVertexShader9*> exactReceivers;
inline unsigned long sceneNumber=1,sceneVisible=0;
inline Mat lastCamera{};
inline bool cameraReady=false;
inline Mat referenceInverse{},referenceViewInverse{},currentLight{},previousLight{},olderLight{},mapCamera{};
inline bool olderReady=false;
inline ULONGLONG lastReferenceTime{};
inline constexpr unsigned blendMs=100;
inline ULONGLONG lastMapTime{};
inline void BlendParams(float* p){
    p[0]=(olderLight[3]-previousLight[3])*.5f;p[1]=(previousLight[7]-olderLight[7])*.5f;
    p[2]=olderLight[11]-previousLight[11];p[3]=olderReady?std::min(1.f,float(GetTickCount64()-lastMapTime)/blendMs):1.f;
    if(!olderReady)p[0]=p[1]=p[2]=0;
}
inline unsigned newSinceMap{},jumpCount{};
inline unsigned long jumpScene{},nativeAttemptScene{};
inline UINT frameReceivers{},backWidth{},backHeight{};
inline void ClearMeshes(){for(auto& entry:meshes)entry.second.Clear();meshes.clear();cached=0;}
inline void EndCapture(){Release(sceneTarget);referenceReady=false;sceneVisible=0;frameReceivers=0;++sceneNumber;}
inline void Reset() {
    ClearMeshes();EndCapture();for(int i=0;i<2;i++){Release(mapSurface[i]);Release(mapTexture[i]);}Release(mapDepth);
    for(auto& entry:exactReceivers)Release(entry.second);exactReceivers.clear();
    for(auto& entry:litReceivers)Release(entry.second);litReceivers.clear();
    for(auto& p:directPS)Release(p);
    Release(casterVS);Release(receiverVS);Release(paletteReceiverVS);Release(depthPS);Release(alphaPS);Release(shadowPS);
    Release(mapState);Release(overlayState);olderReady=mapReady=referenceReady=resourceAttempted=paletteAttempted=cameraReady=false;readMap=0;lastMapTime=lastReferenceTime=0;newSinceMap=jumpCount=0;nativeAttemptScene=0;frameReceivers=0;device=nullptr;
}
inline void CaptureDevice(IDirect3DDevice9* d) {
    if(device==d)return;Reset();device=d;
    IDirect3DSurface9* bb=nullptr;if(SUCCEEDED(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&bb))&&bb){
        D3DSURFACE_DESC desc{};if(SUCCEEDED(bb->GetDesc(&desc))){backWidth=desc.Width;backHeight=desc.Height;}bb->Release();
    }
}
inline const char* CasterSource=R"(
float4 R0:register(c0);float4 R1:register(c1);float4 R2:register(c2);float4 R3:register(c3);
float4 UV:register(c4);
struct O {float4 p:POSITION;float2 uv:TEXCOORD0;float depth:TEXCOORD1;};
O main(float4 p:POSITION0,float2 uv:TEXCOORD0) {
 O o;o.p=float4(dot(R0,p),dot(R1,p),dot(R2,p),dot(R3,p));o.depth=o.p.z;o.uv=uv+UV.xy;return o;
})";
inline const char* DepthSource=R"(float4 main(float d:TEXCOORD1):COLOR0{return float4(d,d,d,1);})";
inline const char* AlphaSource=R"(
sampler2D A:register(s0);float4 Cut:register(c0);
float4 main(float2 uv:TEXCOORD0,float d:TEXCOORD1):COLOR0{clip(tex2D(A,uv).a-Cut.x);return float4(d,d,d,1);}
)";
inline const char* ReceiverSource=R"(
float4 C0:register(c0);float4 C1:register(c1);float4 C2:register(c2);float4 C3:register(c3);
float4 L0:register(c4);float4 L1:register(c5);float4 L2:register(c6);float4 L3:register(c7);
struct O {float4 p:POSITION;float3 light:TEXCOORD4;};
O main(float4 p:POSITION0){O o;o.p=float4(dot(C0,p),dot(C1,p),dot(C2,p),dot(C3,p));
o.light=float3(dot(L0,p)*.5+.5,-dot(L1,p)*.5+.5,dot(L2,p));return o;}
)";
inline const char* ShadowSource=R"(
sampler2D Shadow:register(s0);float4 Params:register(c0);
float4 Fade:register(c1);
sampler2D OldShadow:register(s1);float4 Transition:register(c2);
float4 main(float3 l:TEXCOORD4):COLOR0{
 float2 uv=l.xy;
 float2 t=Params.zw;
 float4 samples=float4(tex2D(Shadow,uv+float2(-t.x,-t.y)).r,tex2D(Shadow,uv+float2(t.x,-t.y)).r,
                      tex2D(Shadow,uv+float2(-t.x,t.y)).r,tex2D(Shadow,uv+t).r);
 float hi=max(max(samples.x,samples.y),max(samples.z,samples.w));
 float lo=min(min(samples.x,samples.y),min(samples.z,samples.w));
 float d=l.z-Params.x-min((hi-lo)*.75,Params.x);
 float4 visibility=saturate((d-samples)*Fade.z);
 float sum=dot(visibility,float4(1,1,1,1));
 float edge=saturate(min(min(uv.x,uv.y),min(1-uv.x,1-uv.y))*Fade.x);
 float valid=saturate(min(l.z,1-l.z)*Fade.y);
 float3 old=l+Transition.xyz;
 float oldEdge=saturate(min(min(old.x,old.y),min(1-old.x,1-old.y))*Fade.x);
 float oldValid=saturate(min(old.z,1-old.z)*Fade.y);
 float oldShade=saturate((old.z-Params.x-tex2D(OldShadow,old.xy).r)*Fade.z)*oldEdge*oldValid;
 return float4(0,0,0,lerp(oldShade,sum*.25*edge*valid,Transition.w)*Params.y);}
)";
// Direct world receiver: preserve the native diffuse/texture operation and
// apply shadow visibility before the original draw reaches the framebuffer.
inline const char* DirectSource=R"(
sampler2D Diffuse:register(s0);
sampler2D Reflection:register(s1);
sampler2D HeadlightReflection:register(s3);
sampler2D Shadow:register(s4);
sampler2D OldShadow:register(s5);float4 Transition:register(c12);
float4 Params:register(c8);float4 Fade:register(c9);
float4 Material:register(c10);float4 Alpha:register(c11);
float visibility(float3 l){
 float2 uv=l.xy;float2 t=Params.zw;
 float4 s=float4(tex2D(Shadow,uv+float2(-t.x,-t.y)).r,tex2D(Shadow,uv+float2(t.x,-t.y)).r,
                 tex2D(Shadow,uv+float2(-t.x,t.y)).r,tex2D(Shadow,uv+t).r);
 float hi=max(max(s.x,s.y),max(s.z,s.w)),lo=min(min(s.x,s.y),min(s.z,s.w));
 float d=l.z-Params.x-min((hi-lo)*.75,Params.x);
 float edge=saturate(min(min(uv.x,uv.y),min(1-uv.x,1-uv.y))*Fade.x);
 float valid=saturate(min(l.z,1-l.z)*Fade.y);
 float3 old=l+Transition.xyz;
 float oldEdge=saturate(min(min(old.x,old.y),min(1-old.x,1-old.y))*Fade.x);
 float oldValid=saturate(min(old.z,1-old.z)*Fade.y);
 float oldShade=saturate((old.z-Params.x-tex2D(OldShadow,old.xy).r)*Fade.z)*oldEdge*oldValid;
 return 1-lerp(oldShade,dot(saturate((d-s)*Fade.z),float4(.25,.25,.25,.25))*edge*valid,Transition.w)*Params.y;
}
float4 main(float4 c:COLOR0,float4 secondary:COLOR1,float2 uv:TEXCOORD0,float3 l:TEXCOORD4
#if MODE == 1 || MODE == 2
 ,float4 uv1:TEXCOORD1
#endif
#if MODE == 9 || MODE == 10
 ,float4 uv3:TEXCOORD3
#endif
):COLOR0{
 float4 tex=tex2D(Diffuse,uv);
#if MODE == 0
 float3 rgb=saturate(tex.rgb*c.rgb*Material.x+tex.rgb*Material.y+c.rgb*Material.z);
 float a=saturate(tex.a*c.a*Alpha.x+tex.a*Alpha.y+c.a*Alpha.z);
#elif MODE == 1 || MODE == 2
 float2 ruv=uv1.xy;
 float3 r=tex2D(Reflection,ruv).rgb;
 float4 b=tex*c;
 #if MODE == 1
 float3 rgb=saturate(b.rgb*2+r*b.a);float a=1;
 #else
 float3 rgb=saturate(b.rgb)+r*b.a;float a=secondary.x;
 #endif
#elif MODE == 3 || MODE == 7
 float3 rgb=saturate(tex.rgb*c.rgb*2);float a=tex.a*c.a;
#elif MODE == 8
 float3 rgb=saturate(tex.rgb*c.rgb*2);float a=saturate(tex.a*c.a*2);
#elif MODE == 9 || MODE == 10
 float3 rgb=saturate(tex.rgb*c.rgb*2)+tex2D(HeadlightReflection,uv3.xy).rgb*saturate(tex.a*c.a);
 #if MODE == 9
 float a=1;
 #else
 float a=secondary.x;
 #endif
#elif MODE == 4 || MODE == 5
 float3 rgb=saturate(tex.rgb*c.rgb);float a=tex.a*c.a;
#else
 float3 rgb=saturate(tex.rgb*c.rgb);float a=secondary.x;
#endif
 return float4(rgb*visibility(l),a);
}
)";
inline bool Resources(IDirect3DDevice9* d) {
    if(resourceAttempted)return mapTexture[0]&&mapTexture[1]&&mapDepth&&casterVS&&receiverVS&&depthPS&&alphaPS&&shadowPS&&mapState&&overlayState;
    resourceAttempted=true;
    HRESULT hr=S_OK;
    for(int i=0;i<2&&SUCCEEDED(hr);i++){
        hr=d->CreateTexture(resolution,resolution,1,D3DUSAGE_RENDERTARGET,D3DFMT_R32F,D3DPOOL_DEFAULT,&mapTexture[i],nullptr);
        if(SUCCEEDED(hr))hr=mapTexture[i]->GetSurfaceLevel(0,&mapSurface[i]);
    }
    if(SUCCEEDED(hr)){hr=d->CreateDepthStencilSurface(resolution,resolution,D3DFMT_D24X8,D3DMULTISAMPLE_NONE,0,TRUE,&mapDepth,nullptr);
        if(FAILED(hr))hr=d->CreateDepthStencilSurface(resolution,resolution,D3DFMT_D16,D3DMULTISAMPLE_NONE,0,TRUE,&mapDepth,nullptr);}
    HMODULE lib=SUCCEEDED(hr)?LoadLibraryW(L"d3dcompiler_47.dll"):nullptr;
    auto compile=lib?reinterpret_cast<decltype(&D3DCompile)>(GetProcAddress(lib,"D3DCompile")):nullptr;
    if(SUCCEEDED(hr)&&!compile)hr=E_NOTIMPL;
    auto build=[&](const char* source,bool vertex,void** out){
        if(FAILED(hr))return;
        ID3DBlob* code=nullptr,*errors=nullptr;
        hr=compile(source,std::strlen(source),"UG2Shadow",nullptr,nullptr,"main",vertex?"vs_2_0":"ps_2_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if(SUCCEEDED(hr)&&code){
            auto* p=static_cast<const DWORD*>(code->GetBufferPointer());
            hr=vertex?d->CreateVertexShader(p,reinterpret_cast<IDirect3DVertexShader9**>(out)):d->CreatePixelShader(p,reinterpret_cast<IDirect3DPixelShader9**>(out));
        }
        Release(code);Release(errors);
    };
    build(CasterSource,true,reinterpret_cast<void**>(&casterVS));build(ReceiverSource,true,reinterpret_cast<void**>(&receiverVS));
    build(DepthSource,false,reinterpret_cast<void**>(&depthPS));build(AlphaSource,false,reinterpret_cast<void**>(&alphaPS));
    build(ShadowSource,false,reinterpret_cast<void**>(&shadowPS));
    if(SUCCEEDED(hr))for(unsigned mode=0;mode<directModeCount;mode++){
        const char* numbers[]={"0","1","2","3","4","5","6","7","8","9","10"};D3D_SHADER_MACRO macros[]={{"MODE",numbers[mode]},{nullptr,nullptr}};
        ID3DBlob* code=nullptr,*errors=nullptr;
        HRESULT result=compile(DirectSource,std::strlen(DirectSource),"UG2DirectShadow",macros,nullptr,"main","ps_2_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if(SUCCEEDED(result)&&code)result=d->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),&directPS[mode]);
        if(FAILED(result)){lastError=result;++failures;}
        Release(code);Release(errors);
    }
    if(lib)FreeLibrary(lib);
    if(SUCCEEDED(hr))hr=d->CreateStateBlock(D3DSBT_ALL,&mapState);
    // Use the known-working v0.8 full-state capture. Recording a partial
    // state block on a live game device can interfere with its state cache.
    if(SUCCEEDED(hr))hr=d->CreateStateBlock(D3DSBT_ALL,&overlayState);
    if(FAILED(hr)){lastError=hr;++failures;return false;}return true;
}
inline bool PaletteReceiver(IDirect3DDevice9* d) {
    if(paletteAttempted)return paletteReceiverVS!=nullptr;
    paletteAttempted=true;
    IDirect3DVertexShader9* source=nullptr;
    if(FAILED(d->GetVertexShader(&source))||!source)return false;
    UINT bytes=0;std::vector<Word> code;
    if(SUCCEEDED(source->GetFunction(nullptr,&bytes))&&bytes>=8&&bytes<=65536&&bytes%4==0) {
        std::vector<Word> raw(bytes/4);
        if(SUCCEEDED(source->GetFunction(raw.data(),&bytes)))Normalize(raw.data(),bytes/4,code);
    }
    source->Release();
    if(Classify(Hash(code))!=Kind::CarPalette)return false;
    // r0 contains the blended position immediately before the native WVP multiply.
    for(size_t i=1;i+3<code.size();) {
        if(code[i]==9&&code[i+1]==0xc0010000&&code[i+2]==0x80e40000&&code[i+3]==0xa0e4004a) {
            const Word extra[]={9,0xe0010004,0x80e40000,0xa0e4005c,
                9,0xe0020004,0x80e40000,0xa0e4005d,
                9,0xe0040004,0x80e40000,0xa0e4005e};
            code.insert(code.begin()+i,extra,extra+12);
            HRESULT hr=d->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()),&paletteReceiverVS);
            if(FAILED(hr)){lastError=hr;++failures;}return SUCCEEDED(hr);
        }
        unsigned k=Operands(code[i]);if(k==999)break;i+=k+1;
    }
    return false;
}
inline bool MainViewport(IDirect3DDevice9* d) {
    D3DVIEWPORT9 vp{};if(FAILED(d->GetViewport(&vp)))return false;
    return backWidth&&backHeight&&vp.Width>=backWidth*3/4&&vp.Height>=backHeight*3/4;
}
inline bool SameTarget(IDirect3DDevice9* d,bool world) {
    IDirect3DSurface9* target=nullptr;
    if(FAILED(d->GetRenderTarget(0,&target))||!target)return false;
    if(!sceneTarget&&world){sceneTarget=target;return true;}
    bool same=target==sceneTarget;target->Release();return same;
}
inline IDirect3DVertexShader9* ExactReceiver(IDirect3DDevice9* d,Kind kind) {
    IDirect3DVertexShader9* src=nullptr;
    if(FAILED(d->GetVertexShader(&src))||!src)return nullptr;
    auto it=exactReceivers.find(src);
    if(it!=exactReceivers.end()){src->Release();return it->second;}
    IDirect3DVertexShader9* result=nullptr;
    UINT bytes=0;std::vector<Word> code;
    if(SUCCEEDED(src->GetFunction(nullptr,&bytes))&&bytes>=8&&bytes<=65536&&bytes%4==0) {
        std::vector<Word> raw(bytes/4);
        if(SUCCEEDED(src->GetFunction(raw.data(),&bytes)))Normalize(raw.data(),bytes/4,code);
    }
    if(Classify(Hash(code))==kind&&!code.empty()) {
        size_t insert=code.size()-1;Word position=0x90e40000;
        if(kind==Kind::CarPalette) {
            insert=0;position=0x80e40000;
            for(size_t i=1;i+3<code.size();) {
                if(code[i]==9&&code[i+1]==0xc0010000&&code[i+2]==0x80e40000&&code[i+3]==0xa0e4004a){insert=i;break;}
                unsigned k=Operands(code[i]);if(k==999)break;i+=k+1;
            }
        }
        if(insert) {
            const Word extra[]={9,0xe0010004,position,0xa0e4005c,9,0xe0020004,position,0xa0e4005d,9,0xe0040004,position,0xa0e4005e};
            code.insert(code.begin()+insert,extra,extra+12);
            HRESULT hr=d->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()),&result);
            if(SUCCEEDED(hr))++receiverShaders;else{++failures;lastError=hr;}
        }
    }
    exactReceivers.emplace(src,result);src->Release();return result;
}
inline IDirect3DVertexShader9* LitReceiver(IDirect3DDevice9* d,IDirect3DVertexShader9* src) {
    auto it=litReceivers.find(src);if(it!=litReceivers.end())return it->second;
    IDirect3DVertexShader9* result=nullptr;
    UINT bytes=0;std::vector<Word> code;
    if(src&&SUCCEEDED(src->GetFunction(nullptr,&bytes))&&bytes>=8&&bytes<=65536&&bytes%4==0){
        std::vector<Word> raw(bytes/4);
        if(SUCCEEDED(src->GetFunction(raw.data(),&bytes)))Normalize(raw.data(),bytes/4,code);
    }
    if(Classify(Hash(code))==Kind::World&&WorldCode(code)){
        const Word extra[]={9,0xe0010004,0x90e40000,0xa0e4005c,9,0xe0020004,0x90e40000,0xa0e4005d,9,0xe0040004,0x90e40000,0xa0e4005e};
        code.insert(code.end()-1,extra,extra+12);
        HRESULT hr=d->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()),&result);
        if(FAILED(hr)){++failures;lastError=hr;}
    }
    litReceivers.emplace(src,result);return result;
}
inline bool Combine(DWORD op,DWORD a,DWORD b,float* coeff) {
    if(a==D3DTA_CURRENT)a=D3DTA_DIFFUSE;if(b==D3DTA_CURRENT)b=D3DTA_DIFFUSE;
    coeff[0]=coeff[1]=coeff[2]=coeff[3]=0;
    if(op==D3DTOP_MODULATE||op==D3DTOP_MODULATE2X||op==D3DTOP_MODULATE4X){
        if(!((a==D3DTA_TEXTURE&&b==D3DTA_DIFFUSE)||(b==D3DTA_TEXTURE&&a==D3DTA_DIFFUSE)))return false;
        coeff[0]=op==D3DTOP_MODULATE?1.f:op==D3DTOP_MODULATE2X?2.f:4.f;return true;
    }
    if(op==D3DTOP_SELECTARG1||op==D3DTOP_SELECTARG2){
        DWORD selected=op==D3DTOP_SELECTARG1?a:b;
        if(selected==D3DTA_TEXTURE){coeff[1]=1;return true;}
        if(selected==D3DTA_DIFFUSE){coeff[2]=1;return true;}
    }return false;
}
inline bool Material(IDirect3DDevice9* d,float* color,float* alpha) {
    DWORD second=0,op=0,a=0,b=0;
    if(FAILED(d->GetTextureStageState(1,D3DTSS_COLOROP,&second))||second!=D3DTOP_DISABLE)return false;
    d->GetTextureStageState(0,D3DTSS_COLOROP,&op);d->GetTextureStageState(0,D3DTSS_COLORARG1,&a);d->GetTextureStageState(0,D3DTSS_COLORARG2,&b);
    if(!Combine(op,a,b,color))return false;
    d->GetTextureStageState(0,D3DTSS_ALPHAOP,&op);d->GetTextureStageState(0,D3DTSS_ALPHAARG1,&a);d->GetTextureStageState(0,D3DTSS_ALPHAARG2,&b);
    return Combine(op,a,b,alpha);
}
struct DirectScope {
    IDirect3DDevice9* d;
    IDirect3DVertexShader9* vs{};IDirect3DPixelShader9* ps{};IDirect3DBaseTexture9* tex{},*oldTex{};
    float v[12]{},p[20]{};DWORD sampler[6]{},oldSampler[6]{};
    bool saved=false,active=false;
    static constexpr D3DSAMPLERSTATETYPE types[]={D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV,D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER,D3DSAMP_MIPFILTER,D3DSAMP_SRGBTEXTURE};
    explicit DirectScope(IDirect3DDevice9* device):d(device){}
    bool Begin(IDirect3DVertexShader9* native,IDirect3DPixelShader9* nativePS,Kind pk,Mat local,float daylight){
        int mode=!nativePS?0:pk==Kind::RoadReflect?1:pk==Kind::RoadReflectDepth?2:
            pk==Kind::WorldDouble?3:pk==Kind::WorldMultiply?4:pk==Kind::WorldMultiplySat?5:pk==Kind::WorldMultiplyDepth?6:
            pk==Kind::Headlight?7:pk==Kind::HeadlightDoubleAlpha?8:pk==Kind::HeadlightReflect?9:pk==Kind::HeadlightReflectDepth?10:-1;
        if(mode<0){
            ++unknownMaterial;
            if(nativePS&&lastUnknownPS.load()==0){UINT bytes=0;std::vector<Word> code;
                if(SUCCEEDED(nativePS->GetFunction(nullptr,&bytes))&&bytes>=8&&bytes<=65536&&bytes%4==0){
                    std::vector<Word> raw(bytes/4);
                    if(SUCCEEDED(nativePS->GetFunction(raw.data(),&bytes))&&Normalize(raw.data(),bytes/4,code))lastUnknownPS=Hash(code);
                }}
            return false;
        }
        if(!directPS[mode]){++unsupportedState;return false;}
        // The near-camera materials combine the base texture and headlight
        // projection in one opaque draw. Only replace their zero-projection variants.
        if(IsHeadlight(pk)){
            float color[4]{};if(FAILED(d->GetPixelShaderConstantF(0,color,1))||
                std::abs(color[0])>0.0001f||std::abs(color[1])>0.0001f||std::abs(color[2])>0.0001f)return false;
        }
        float material[4]{},alpha[4]{};
        if(mode==0&&!Material(d,material,alpha)){++unsupportedFixed;return false;}
        IDirect3DBaseTexture9* diffuse=nullptr;
        if(FAILED(d->GetTexture(0,&diffuse))||!diffuse){++unsupportedTexture;return false;}
        bool textureOK=diffuse->GetType()==D3DRTYPE_TEXTURE;diffuse->Release();if(!textureOK){++unsupportedTexture;return false;}
        if(mode==1||mode==2||mode==9||mode==10){
            DWORD flags=0;d->GetTextureStageState(mode>=9?3:1,D3DTSS_TEXTURETRANSFORMFLAGS,&flags);
            if(flags&D3DTTFF_PROJECTED){++unsupportedProjection;return false;}
        }
        auto* shader=LitReceiver(d,native);if(!shader){++unsupportedVertex;return false;}
        if(FAILED(d->GetVertexShader(&vs))||FAILED(d->GetPixelShader(&ps))||FAILED(d->GetTexture(4,&tex))||
           FAILED(d->GetTexture(5,&oldTex))||FAILED(d->GetVertexShaderConstantF(92,v,3))||FAILED(d->GetPixelShaderConstantF(8,p,5))){++unsupportedState;return false;}
        for(int i=0;i<6;i++)if(FAILED(d->GetSamplerState(4,types[i],&sampler[i]))||FAILED(d->GetSamplerState(5,types[i],&oldSampler[i]))){++unsupportedState;return false;}
        saved=true;
        for(int i=0;i<4;i++){local[i]=local[i]*.5f+local[12+i]*.5f;local[4+i]=-local[4+i]*.5f+local[12+i]*.5f;}
        float params[20]={bias,strength*daylight,filterRadius/resolution,filterRadius/resolution,1.f/edgeFade,12,1.f/depthSoftness,0,
            material[0],material[1],material[2],material[3],alpha[0],alpha[1],alpha[2],alpha[3]};
        BlendParams(params+16);
        HRESULT hr=d->SetVertexShaderConstantF(92,local.data(),3);
        if(SUCCEEDED(hr))hr=d->SetPixelShaderConstantF(8,params,5);
        if(SUCCEEDED(hr))hr=d->SetTexture(4,mapTexture[readMap]);
        if(SUCCEEDED(hr))hr=d->SetTexture(5,mapTexture[olderReady?readMap^1u:readMap]);
        const DWORD values[]={D3DTADDRESS_CLAMP,D3DTADDRESS_CLAMP,D3DTEXF_POINT,D3DTEXF_POINT,D3DTEXF_NONE,FALSE};
        for(int i=0;i<6&&SUCCEEDED(hr);i++)hr=d->SetSamplerState(4,types[i],values[i]);
        for(int i=0;i<6&&SUCCEEDED(hr);i++)hr=d->SetSamplerState(5,types[i],values[i]);
        if(SUCCEEDED(hr))hr=d->SetVertexShader(shader);
        if(SUCCEEDED(hr))hr=d->SetPixelShader(directPS[mode]);
        if(FAILED(hr)){++failures;lastError=hr;Restore();return false;}
        active=true;++directModeCounts[mode];return true;
    }
    void Restore(){
        if(saved){
            d->SetVertexShader(vs);d->SetPixelShader(ps);d->SetVertexShaderConstantF(92,v,3);d->SetPixelShaderConstantF(8,p,5);
            d->SetTexture(4,tex);d->SetTexture(5,oldTex);for(int i=0;i<6;i++){d->SetSamplerState(4,types[i],sampler[i]);d->SetSamplerState(5,types[i],oldSampler[i]);}saved=false;
        }
        Release(vs);Release(ps);Release(tex);Release(oldTex);active=false;
    }
    ~DirectScope(){Restore();}
};
inline std::uint64_t Key(const Mesh& m) {
    std::uint64_t h=14695981039346656037ull;
    auto add=[&](std::uint64_t v){h^=v;h*=1099511628211ull;};
    add(reinterpret_cast<std::uintptr_t>(m.vb));add(reinterpret_cast<std::uintptr_t>(m.ib));
    add(reinterpret_cast<std::uintptr_t>(m.decl));add(reinterpret_cast<std::uintptr_t>(m.texture));
    add(m.offset);add(m.stride);add(m.baseVertex);add(m.minVertex);add(m.vertices);add(m.start);add(m.count);
    return h;
}
inline bool SameTransform(const Mat& a,const Mat& b) {
    for(int i=0;i<16;i++)if(std::abs(a[i]-b[i])>((i==3||i==7||i==11)?.5f:.025f))return false;
    return true;
}
inline float CameraDistance(const Mat& a,const Mat& b) {
    float x=a[3]-b[3],y=a[7]-b[7],z=a[11]-b[11];return std::sqrt(x*x+y*y+z*z);
}
inline float RotationDifference(const Mat& a,const Mat& b){
    float v=0;for(int r=0;r<3;r++)for(int c=0;c<3;c++)v=std::max(v,std::abs(a[r*4+c]-b[r*4+c]));return v;
}
inline Mat TransposeD3D(const D3DMATRIX& m){Mat a{};for(int r=0;r<4;r++)for(int c=0;c<4;c++)a[r*4+c]=m.m[c][r];return a;}
inline bool NativeCamera(IDirect3DDevice9* d,const Mat& view,const Mat& wvp,Mat& camera){
    D3DMATRIX v{},p{};
    if(FAILED(d->GetTransform(D3DTS_VIEW,&v))||FAILED(d->GetTransform(D3DTS_PROJECTION,&p)))return false;
    Mat native=TransposeD3D(v),proj=TransposeD3D(p);
    // Fixed-function mirrors are only usable when their projection agrees with the active shader.
    if(!Inverse(native,camera)||(RotationDifference(native,Identity())<.001f&&CameraDistance(native,Identity())<.001f))return false;
    Mat expected=Mul(proj,view);
    for(unsigned i=0;i<16;i++)if(!std::isfinite(expected[i])||std::abs(expected[i]-wvp[i])> .005f*std::max(1.f,std::abs(wvp[i])))return false;
    return true;
}
inline UINT WorldViewRegister(std::uint64_t hash){
    switch(hash){
    case 0xc18a1a191ab69a2dull:case 0xc9259f0ceb1efce9ull:
    case 0x6bc128e581b3d871ull:case 0xb7b3c09614a58383ull:return 8;
    default:return 4;
    }
}
inline bool Reference(IDirect3DDevice9* d,const Mat& wvp,const Mesh* mesh,UINT viewReg) {
    if(referenceReady)return true;
    Mat view=Identity(),invView{},invWvp{};
    if(FAILED(d->GetVertexShaderConstantF(viewReg,view.data(),3))||!Inverse(view,invView)||!Inverse(wvp,invWvp))return false;
    auto now=GetTickCount64();
    float elapsed=lastReferenceTime?float(now-lastReferenceTime)*.001f:0.f;
    float maxMove=std::clamp(3.f+elapsed*90.f,5.f,35.f);
    auto plausible=[&](const Mat& c){return !cameraReady||(CameraDistance(c,lastCamera)<maxMove&&RotationDifference(c,lastCamera)<.65f);};
    Mat anchor=Identity(),camera{};bool matched=false;
    float best=maxMove;
    if(mesh) {
        auto range=meshes.equal_range(Key(*mesh));
        for(auto it=range.first;it!=range.second;++it){
            Mat candidate=Mul(it->second.local,invView);float dist=CameraDistance(candidate,lastCamera);
            if(plausible(candidate)&&(!matched||dist<best)){anchor=it->second.local;camera=candidate;matched=true;best=dist;}
        }
    }
    if(!matched&&nativeAttemptScene!=sceneNumber){nativeAttemptScene=sceneNumber;Mat native{};if(NativeCamera(d,view,wvp,native)&&plausible(native)){
        camera=native;anchor=Mul(camera,view);matched=true;++nativeViewAnchors;
    }}
    if(!matched){
        // A new draw identity is not evidence that its local origin is the world origin.
        // Wait for a known anchor rather than moving the whole shadow map to that object.
        if(cameraReady){
            if(jumpScene!=sceneNumber){jumpScene=sceneNumber;++jumpCount;}
            if(jumpCount<45){++unanchoredDraws;++referenceRejects;return false;}
            ClearMeshes();olderReady=mapReady=false;++referenceResets;
        }
        camera=invView;anchor=Identity();
    }
    jumpCount=0;
    if(matched)++anchorHits;else ++anchorFallbacks;
    referenceInverse=Mul(anchor,invWvp);
    referenceViewInverse=Mul(anchor,invView);
    lastCamera=camera;cameraReady=true;lastReferenceTime=now;
    currentLight=MakeLight(camera);referenceReady=true;return true;
}
inline bool Opaque(IDirect3DDevice9* d,bool& alpha,float& cutoff) {
    DWORD blend=0,z=0,write=0,test=0,func=0,ref=0;
    if(FAILED(d->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend))||blend||
       FAILED(d->GetRenderState(D3DRS_ZENABLE,&z))||!z||
       FAILED(d->GetRenderState(D3DRS_ZWRITEENABLE,&write))||!write)return false;
    d->GetRenderState(D3DRS_ALPHATESTENABLE,&test);alpha=test!=0;cutoff=0;
    if(alpha){d->GetRenderState(D3DRS_ALPHAFUNC,&func);d->GetRenderState(D3DRS_ALPHAREF,&ref);
        if(func!=D3DCMP_GREATER&&func!=D3DCMP_GREATEREQUAL)return false;cutoff=float(ref&255)/255.f+(func==D3DCMP_GREATER?.001f:0);}
    return true;
}
inline bool DeclValid(IDirect3DVertexDeclaration9* decl,bool alpha) {
    D3DVERTEXELEMENT9 e[MAXD3DDECLLENGTH+1]{};UINT count=MAXD3DDECLLENGTH+1;
    if(!decl||FAILED(decl->GetDeclaration(e,&count)))return false;
    bool pos=false,uv=false;
    for(UINT i=0;i<count&&e[i].Stream!=0xff;i++){
        if(e[i].Stream!=0)return false;
        if(e[i].Usage==D3DDECLUSAGE_POSITION&&e[i].UsageIndex==0&&
           (e[i].Type==D3DDECLTYPE_FLOAT3||e[i].Type==D3DDECLTYPE_FLOAT4))pos=true;
        if(e[i].Usage==D3DDECLUSAGE_TEXCOORD&&e[i].UsageIndex==0)uv=true;
    }return pos&&(!alpha||uv);
}
inline bool ReadMesh(IDirect3DDevice9* d,Mesh& m,D3DPRIMITIVETYPE type,INT base,UINT min,UINT vertices,UINT start,UINT count,bool alpha,float cutoff) {
    if(type!=D3DPT_TRIANGLELIST||!count||!vertices)return false;
    m.type=type;m.baseVertex=base;m.minVertex=min;m.vertices=vertices;m.start=start;m.count=count;m.alpha=cutoff;
    if(FAILED(d->GetStreamSource(0,&m.vb,&m.offset,&m.stride))||!m.vb||
       FAILED(d->GetIndices(&m.ib))||!m.ib||FAILED(d->GetVertexDeclaration(&m.decl))||!DeclValid(m.decl,alpha)){m.Clear();++skipped;return false;}
    D3DVERTEXBUFFER_DESC vbDesc{};D3DINDEXBUFFER_DESC ibDesc{};
    if(FAILED(m.vb->GetDesc(&vbDesc))||FAILED(m.ib->GetDesc(&ibDesc))||
       (vbDesc.Usage&D3DUSAGE_DYNAMIC)||(ibDesc.Usage&D3DUSAGE_DYNAMIC)){m.Clear();++skipped;return false;}
    if(alpha) {
        if(FAILED(d->GetTexture(0,&m.texture))||!m.texture||m.texture->GetType()!=D3DRTYPE_TEXTURE){m.Clear();++skipped;return false;}
        ++alphaCasters;
    }
    return true;
}
inline void Queue(Mesh& m,const Mat& local) {
    m.local=local;m.lastSeen=GetTickCount64();m.scene=sceneNumber;
    auto key=Key(m);auto range=meshes.equal_range(key);
    for(auto it=range.first;it!=range.second;++it)if(SameTransform(it->second.local,m.local)){
        if(it->second.scene!=sceneNumber)++sceneVisible;
        it->second.lastSeen=m.lastSeen;it->second.scene=sceneNumber;m.Clear();++reused;return;
    }
    // A verified reference permits repeated geometry at distinct world positions.
    // Bound the number of instances per draw identity and reject near-transform drift.
    if(range.first!=range.second){
        unsigned instances=0;bool simultaneous=false,nearTransform=false;
        for(auto it=range.first;it!=range.second;++it){++instances;
            simultaneous|=it->second.scene==sceneNumber;
            nearTransform|=CameraDistance(it->second.local,m.local)<2.f&&RotationDifference(it->second.local,m.local)<.1f;
        }
        if(nearTransform||!simultaneous||instances>=4){m.Clear();++duplicateRejected;return;}
        ++instanceCasters;
    }
    if(meshes.size()>=maxCasters) {
        auto victim=meshes.end();
        for(auto it=meshes.begin();it!=meshes.end();++it)if(it->second.scene!=sceneNumber&&
           (victim==meshes.end()||it->second.lastSeen<victim->second.lastSeen))victim=it;
        if(victim==meshes.end()){m.Clear();++skipped;return;}
        victim->second.Clear();meshes.erase(victim);++evictions;
    }
    meshes.emplace(key,m);++queued;++sceneVisible;++newSinceMap;cached=static_cast<unsigned long>(meshes.size());
}
inline void Prune() {
    auto now=GetTickCount64();
    for(auto it=meshes.begin();it!=meshes.end();){
        if(now-it->second.lastSeen>retentionMs){it->second.Clear();it=meshes.erase(it);++evictions;}else ++it;
    }
    cached=static_cast<unsigned long>(meshes.size());
}
inline void SetStates(IDirect3DDevice9* d,bool overlay) {
    d->SetRenderState(D3DRS_ZENABLE,TRUE);d->SetRenderState(D3DRS_ZWRITEENABLE,overlay?FALSE:TRUE);
    d->SetRenderState(D3DRS_ZFUNC,overlay?D3DCMP_EQUAL:D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);d->SetRenderState(D3DRS_ALPHABLENDENABLE,overlay?TRUE:FALSE);
    d->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    d->SetRenderState(D3DRS_FOGENABLE,FALSE);d->SetRenderState(D3DRS_STENCILENABLE,FALSE);
    if(!overlay)d->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);d->SetRenderState(D3DRS_COLORWRITEENABLE,overlay?7:15);
    d->SetRenderState(D3DRS_DEPTHBIAS,0);d->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS,0);
    if(!overlay)d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
}
inline void Finish(IDirect3DDevice9* d,float daylight) {
    if(!enabled||daylight<.01f){ClearMeshes();olderReady=mapReady=cameraReady=false;EndCapture();return;}
    if(!referenceReady||sceneVisible<minimumVisible||meshes.empty()){if(mapReady)++heldMaps;EndCapture();return;}
    auto now=GetTickCount64();
    if(mapReady&&CameraDistance(lastCamera,mapCamera)<4.0f&&
       (newSinceMap<24||now-lastMapTime<600)){
        ++stationaryMaps;EndCapture();return;
    }
    if(mapReady&&now-lastMapTime<updateMs&&CameraDistance(lastCamera,mapCamera)<extent*.10f){
        ++throttledMaps;EndCapture();return;
    }
    if(mapReady&&now-lastMapTime<blendMs){++throttledMaps;EndCapture();return;}
    Prune();
    if(!Resources(d)){EndCapture();return;}
    unsigned writeMap=readMap^1u;
    IDirect3DSurface9* target=nullptr,*depth=nullptr;D3DVIEWPORT9 vp{};
    HRESULT hr=d->GetRenderTarget(0,&target);
    if(SUCCEEDED(hr))d->GetDepthStencilSurface(&depth);
    if(SUCCEEDED(hr))hr=d->GetViewport(&vp);
    if(SUCCEEDED(hr))hr=mapState->Capture();
    if(SUCCEEDED(hr)){
        d->SetTexture(0,nullptr);d->SetDepthStencilSurface(nullptr);
        hr=d->SetRenderTarget(0,mapSurface[writeMap]);
        if(SUCCEEDED(hr))hr=d->SetDepthStencilSurface(mapDepth);
        D3DVIEWPORT9 shadowVP{0,0,resolution,resolution,0,1};
        if(SUCCEEDED(hr))hr=d->SetViewport(&shadowVP);
        if(SUCCEEDED(hr))hr=d->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xffffffff,1,0);
        if(SUCCEEDED(hr)){
            SetStates(d,false);d->SetVertexShader(casterVS);
            d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP);d->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP);
            d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
            d->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE);d->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE);
            unsigned successful=0;
            for(auto& entry:meshes){
                auto& m=entry.second;
                Mat local=Mul(currentLight,m.local);
                d->SetVertexShaderConstantF(0,local.data(),4);d->SetVertexShaderConstantF(4,m.uv,1);
                d->SetVertexDeclaration(m.decl);d->SetStreamSource(0,m.vb,m.offset,m.stride);d->SetIndices(m.ib);
                d->SetPixelShader(m.texture?alphaPS:depthPS);d->SetTexture(0,m.texture);
                float cut[4]={m.alpha,0,0,0};if(m.texture)d->SetPixelShaderConstantF(0,cut,1);
                if(SUCCEEDED(d->DrawIndexedPrimitive(m.type,m.baseVertex,m.minVertex,m.vertices,m.start,m.count))){
                    ++replayed;++successful;if(m.scene!=sceneNumber)++retainedReplays;
                }else ++failures;
            }
            if(successful){olderReady=mapReady;olderLight=previousLight;previousLight=currentLight;readMap=writeMap;mapReady=true;lastMapTime=now;mapCamera=lastCamera;newSinceMap=0;++maps;}else{olderReady=false;++heldMaps;}
        }
        d->SetDepthStencilSurface(nullptr);d->SetRenderTarget(0,target);d->SetDepthStencilSurface(depth);
        HRESULT restored=mapState->Apply();d->SetViewport(&vp);
        if(FAILED(restored)){++failures;lastError=restored;mapReady=false;}
    }
    if(FAILED(hr)){++failures;lastError=hr;}
    Release(target);Release(depth);EndCapture();
}
template<class F> void Process(IDirect3DDevice9* d,Kind vk,Kind pk,F f,D3DPRIMITIVETYPE type,INT base,UINT min,UINT vertices,UINT start,UINT count,float daylight,
    DirectScope* direct=nullptr,IDirect3DVertexShader9* nativeVS=nullptr,IDirect3DPixelShader9* nativePS=nullptr,bool lit=false,UINT viewReg=4) {
    if(!enabled||daylight<.05f||!MainViewport(d)||type!=D3DPT_TRIANGLELIST)return;
    bool world=vk==Kind::World,car=vk==Kind::Car||vk==Kind::CarPalette;
    if(!world&&!car)return;
    if(!SameTarget(d,world)){++sceneRejects;return;}
    bool alpha=false;float cutoff=0;
    if(!Opaque(d,alpha,cutoff))return;
    Mat wvp{};if(!Matrix(d,world?0:vk==Kind::CarPalette?74:10,wvp))return;
    Mat localWorld{};
    if(world) {
        Mesh mesh{};bool captured=direct&&ReadMesh(d,mesh,type,base,min,vertices,start,count,alpha,cutoff);
        if(!Reference(d,wvp,captured?&mesh:nullptr,viewReg)){mesh.Clear();return;}
        Mat worldView=Identity();
        if(FAILED(d->GetVertexShaderConstantF(viewReg,worldView.data(),3))){mesh.Clear();return;}
        localWorld=Mul(referenceViewInverse,worldView);
        if(captured)Queue(mesh,localWorld);
    }
    if(!mapReady||!referenceReady||!overlayState)return;
    if(direct){
        if(world&&lit&&direct->Begin(nativeVS,nativePS,pk,Mul(previousLight,localWorld),daylight)){
            ++directDraws;++receivers;if(IsHeadlight(pk))++headlightReceivers;
        }else if(world)++unsupportedWorld;
        return;
    }
    if(alpha||frameReceivers>=maxReceivers)return;
    auto* exact=ExactReceiver(d,vk);
    if(vk==Kind::CarPalette&&!exact&&!PaletteReceiver(d))return;
    if(FAILED(overlayState->Capture()))return;
    Mat local=Mul(previousLight,world?localWorld:Mul(referenceInverse,wvp));
    float p[4]={bias,strength*daylight,filterRadius/resolution,filterRadius/resolution};
    float fade[4]={1.0f/edgeFade,12,1.0f/depthSoftness,0};
    SetStates(d,true);
    HRESULT hr=d->SetVertexShader(exact?exact:vk==Kind::CarPalette?paletteReceiverVS:receiverVS);
    if(SUCCEEDED(hr))hr=d->SetPixelShader(shadowPS);
    if(exact||vk==Kind::CarPalette) {
        for(int i=0;i<4;i++){local[i]=local[i]*.5f+local[12+i]*.5f;local[4+i]=-local[4+i]*.5f+local[12+i]*.5f;}
        if(SUCCEEDED(hr))hr=d->SetVertexShaderConstantF(92,local.data(),4);
    }else{
        if(SUCCEEDED(hr))hr=d->SetVertexShaderConstantF(0,wvp.data(),4);
        if(SUCCEEDED(hr))hr=d->SetVertexShaderConstantF(4,local.data(),4);
    }
    if(SUCCEEDED(hr))hr=d->SetPixelShaderConstantF(0,p,1);
    if(SUCCEEDED(hr))hr=d->SetPixelShaderConstantF(1,fade,1);
    if(SUCCEEDED(hr))hr=d->SetTexture(0,mapTexture[readMap]);
    float transition[4];BlendParams(transition);
    if(SUCCEEDED(hr))hr=d->SetPixelShaderConstantF(2,transition,1);
    if(SUCCEEDED(hr))hr=d->SetTexture(1,mapTexture[olderReady?readMap^1u:readMap]);
    d->SetSamplerState(1,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);d->SetSamplerState(1,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    d->SetSamplerState(1,D3DSAMP_MINFILTER,D3DTEXF_POINT);d->SetSamplerState(1,D3DSAMP_MAGFILTER,D3DTEXF_POINT);d->SetSamplerState(1,D3DSAMP_MIPFILTER,D3DTEXF_NONE);d->SetSamplerState(1,D3DSAMP_SRGBTEXTURE,FALSE);
    d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);d->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_POINT);d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_POINT);d->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
    d->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE);
    if(SUCCEEDED(hr)){hr=f(d,type,base,min,vertices,start,count);if(SUCCEEDED(hr)){++receivers;++frameReceivers;if(world)++fallbackWorldDraws;}}
    if(FAILED(hr)){++failures;lastError=hr;}
    HRESULT restored=overlayState->Apply();
    if(FAILED(restored)){++failures;lastError=restored;mapReady=false;}
}
}
