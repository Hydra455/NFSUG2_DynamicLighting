#pragma once
#include <d3d9.h>
#include <atomic>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include "ShaderCatalog.h"
#include "SunShader.h"
#include "ShadowAudit.h"
#include "EnvironmentShadows.h"

namespace Lighting {
inline float worldGain=.55f,worldAmbient=.48f,carGain=1.35f,carAmbient=.18f,reflection=.65f;
inline float carHarmonicAmbient=.55f,carDirectional=.32f;
inline bool fadeHeadlights=true,disableWorldAdditive=true;
inline std::atomic<float> weight{},daySky{},headlightOff{};
inline std::atomic<unsigned long> emissiveSkipped{};
inline std::atomic<unsigned long> captures{},hooked{},failures{},draws{},worldMatches{},worldDraws{},carMatches{},carDraws{},skyMatches{},skyDraws{},unknown{};
inline std::atomic<unsigned long> harmonicDraws{},headlightDraws{};
inline std::atomic<IDirect3DDevice9*> active{};
inline std::atomic<DWORD> renderThread{};
struct ShaderEntry { Kind kind=Kind::Unknown; std::uint64_t fingerprint{}; IUnknown* source{}; IUnknown* replacement{}; bool tried{}; IUnknown* sunReplacement{}; bool sunTried{}; };
inline std::unordered_map<void*,ShaderEntry> vsCache,psCache;
template<class S> bool ReadCode(S* shader,std::vector<Word>& code) {
    UINT bytes=0;
    if(FAILED(shader->GetFunction(nullptr,&bytes))||bytes<8||bytes>65536||bytes%4)return false;
    std::vector<Word> raw(bytes/4);
    return SUCCEEDED(shader->GetFunction(raw.data(),&bytes))&&Normalize(raw.data(),bytes/4,code);
}
template<class S> ShaderEntry& Entry(std::unordered_map<void*,ShaderEntry>& cache,S* shader) {
    auto it=cache.find(shader);if(it!=cache.end())return it->second;
    ShaderEntry e;shader->AddRef();e.source=shader;
    std::vector<Word> code;if(ReadCode(shader,code)){e.fingerprint=Hash(code);e.kind=Classify(e.fingerprint);}
    return cache.emplace(shader,e).first->second;
}
inline void ClearCache(std::unordered_map<void*,ShaderEntry>& cache) {
    for(auto& item:cache){if(item.second.sunReplacement)item.second.sunReplacement->Release();if(item.second.replacement)item.second.replacement->Release();if(item.second.source)item.second.source->Release();}
    cache.clear();
}
struct Constant { bool vertex; UINT reg; float v[4]; };
struct Pass {
    IDirect3DDevice9* d;
    IDirect3DVertexShader9* vs{};
    IDirect3DPixelShader9* ps{};
    Constant saved[8]{};unsigned used{};
    bool changedVS{},changedPS{},skipDraw{},harmonicSaved{};
    UINT harmonicReg{};float harmonicOriginal[40]{};
    Kind vertexKind=Kind::Unknown,pixelKind=Kind::Unknown;
    UINT worldViewRegister=4;
    explicit Pass(IDirect3DDevice9* device):d(device) {
        ++draws;
        const float w=weight.load();
        if(w<=.0001f)return;
        d->GetVertexShader(&vs);d->GetPixelShader(&ps);
        auto* v=vs?&Entry(vsCache,vs):nullptr;auto* p=ps?&Entry(psCache,ps):nullptr;
        Kind vk=v?v->kind:Kind::Unknown,pk=p?p->kind:Kind::Unknown;
        vertexKind=vk;pixelKind=pk;
        if(disableWorldAdditive&&daySky.load()>=.95f&&vk==Kind::World&&!IsHeadlight(pk)&&pk!=Kind::Sky){
            DWORD blend=0,dest=0,src=0,depth=1,op=0;
            if(SUCCEEDED(d->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend))&&blend&&
               SUCCEEDED(d->GetRenderState(D3DRS_DESTBLEND,&dest))&&dest==D3DBLEND_ONE&&
               SUCCEEDED(d->GetRenderState(D3DRS_SRCBLEND,&src))&&(src==D3DBLEND_ONE||src==D3DBLEND_SRCALPHA)&&
               SUCCEEDED(d->GetRenderState(D3DRS_ZWRITEENABLE,&depth))&&!depth&&
               SUCCEEDED(d->GetRenderState(D3DRS_BLENDOP,&op))&&op==D3DBLENDOP_ADD){skipDraw=true;++emissiveSkipped;return;}
        }
        if(v&&vk==Kind::World)worldViewRegister=Shadows::WorldViewRegister(v->fingerprint);
        if(vk==Kind::Unknown&&pk==Kind::Unknown)++unknown;
        if(vk==Kind::World&&pk!=Kind::Sky) {
            auto sequence=++worldMatches;
            ShadowAudit::Inspect(d,sequence);
            if(!v->tried) {
                v->tried=true;std::vector<Word> code;IDirect3DVertexShader9* replacement=nullptr;
                if(ReadCode(vs,code)&&WorldCode(code)&&SUCCEEDED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()),&replacement)))v->replacement=replacement;
                else ++failures;
            }
            float gain=1+(worldGain-1)*w,ambient=worldAmbient*w;
            const float a[4]={gain,gain,gain,1},b[4]={ambient,ambient,ambient,0};
            if(v->replacement&&Set(true,90,a)&&Set(true,91,b)) {
                if(SUCCEEDED(d->SetVertexShader(static_cast<IDirect3DVertexShader9*>(v->replacement)))){changedVS=true;++worldDraws;}else ++failures;
            }
        }
        if(vk==Kind::Car||vk==Kind::CarPalette) {
            ++carMatches;
            UINT reg=vk==Kind::Car?18:82;
            bool a=Scale(true,reg,1+(carGain-1)*w,carAmbient*w);
            bool b=Scale(true,reg+1,1+(carGain-1)*w,0);
            if(a||b)++carDraws;
            // Both native car shaders evaluate c0 as the constant harmonic term,
            // and c9 as the linear normal-Z term (palette variant starts at c64).
            UINT harmonic=vk==Kind::Car?0:64;
            const float s=daySky.load();
            if(s>.0001f) {
                if(SUCCEEDED(d->GetVertexShaderConstantF(harmonic,harmonicOriginal,10))){
                    float values[40];std::copy_n(harmonicOriginal,40,values);bool valid=true;
                    for(unsigned j=0;j<10;j++)for(unsigned k=0;k<3;k++){
                        float target=j==0?(.55f+carHarmonicAmbient):j==9?carDirectional*(k==0?1.f:k==1?.94f:.82f):0.f;
                        float& x=values[j*4+k];if(!std::isfinite(x))valid=false;x+=(target-x)*s;
                    }
                    if(valid&&SUCCEEDED(d->SetVertexShaderConstantF(harmonic,values,10))){harmonicReg=harmonic;harmonicSaved=true;++harmonicDraws;}
                }
            }
        }
        if(pk==Kind::Reflection) {
            Scale(false,0,1+(reflection-1)*w,0);Scale(false,1,1+(reflection-1)*w,0);
        }
        if(IsHeadlight(pk)&&fadeHeadlights) {
            if(Scale(false,0,1-headlightOff.load(),0))++headlightDraws;
        }
        if(pk==Kind::Sky) {
            ++skyMatches;
            float s=daySky.load();
            if(s>.0001f) {
                if(Sun::enabled && vk==Kind::SkyVertex) {
                    ++Sun::pairs;
                    if(!v->sunTried) {
                        v->sunTried=true;std::vector<Word> code;IDirect3DVertexShader9* shader=nullptr;
                        if(ReadCode(vs,code)&&Sun::ExtendVertex(code)&&SUCCEEDED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()),&shader)))v->sunReplacement=shader;
                        else ++failures;
                    }
                    if(!p->sunTried) {
                        p->sunTried=true;IDirect3DPixelShader9* shader=nullptr;
                        if(Sun::BuildPixel(d,&shader))p->sunReplacement=shader;
                    }
                    float direction[4],shape[4];Sun::Constants(s,direction,shape);
                    if(v->sunReplacement&&p->sunReplacement&&Set(false,8,direction)&&Set(false,9,shape)) {
                        if(SUCCEEDED(d->SetVertexShader(static_cast<IDirect3DVertexShader9*>(v->sunReplacement)))) {
                            if(SUCCEEDED(d->SetPixelShader(static_cast<IDirect3DPixelShader9*>(p->sunReplacement)))) {
                                changedVS=changedPS=true;++Sun::draws;return;
                            }
                            d->SetVertexShader(vs);++failures;
                        }else ++failures;
                    }
                    ++Sun::fallbacks;
                }
                if(!p->tried) {
                    p->tried=true;std::vector<Word> code;IDirect3DPixelShader9* replacement=nullptr;
                    if(ReadCode(ps,code)){SkyCode(code);if(SUCCEEDED(d->CreatePixelShader(reinterpret_cast<const DWORD*>(code.data()),&replacement)))p->replacement=replacement;else ++failures;}
                }
                float g=1-.45f*s;
                const float a[4]={g,g,g,1},b[4]={.33f*s,.48f*s,.68f*s,0};
                if(p->replacement&&Set(false,6,a)&&Set(false,7,b)) {
                    if(SUCCEEDED(d->SetPixelShader(static_cast<IDirect3DPixelShader9*>(p->replacement)))){changedPS=true;++skyDraws;}else ++failures;
                }
            }
        }
    }
    bool Get(bool vertex,UINT reg,float* out) {
        return SUCCEEDED(vertex?d->GetVertexShaderConstantF(reg,out,1):d->GetPixelShaderConstantF(reg,out,1));
    }
    bool Set(bool vertex,UINT reg,const float* value) {
        if(used>=8)return false;
        auto& s=saved[used];s.vertex=vertex;s.reg=reg;
        if(!Get(vertex,reg,s.v)){++failures;return false;}
        HRESULT h=vertex?d->SetVertexShaderConstantF(reg,value,1):d->SetPixelShaderConstantF(reg,value,1);
        if(FAILED(h)){++failures;return false;}++used;return true;
    }
    bool Scale(bool vertex,UINT reg,float gain,float floor) {
        float a[4];if(!Get(vertex,reg,a))return false;
        for(int i=0;i<3;i++){if(!std::isfinite(a[i]))return false;a[i]=a[i]*gain+floor;}
        return Set(vertex,reg,a);
    }
    bool AddRGB(bool vertex,UINT reg,float r,float g,float b) {
        float a[4];if(!Get(vertex,reg,a))return false;
        for(int i=0;i<3;i++)if(!std::isfinite(a[i]))return false;
        a[0]+=r;a[1]+=g;a[2]+=b;return Set(vertex,reg,a);
    }
    ~Pass() {
        if(harmonicSaved)d->SetVertexShaderConstantF(harmonicReg,harmonicOriginal,10);
        if(changedVS)d->SetVertexShader(vs);
        if(changedPS)d->SetPixelShader(ps);
        while(used){auto& s=saved[--used];if(s.vertex)d->SetVertexShaderConstantF(s.reg,s.v,1);else d->SetPixelShaderConstantF(s.reg,s.v,1);}
        if(vs)vs->Release();if(ps)ps->Release();
    }
};
using Draw = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,UINT);
using Indexed = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT);
using UP = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,const void*,UINT);
using IndexedUP = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,UINT,UINT,const void*,D3DFORMAT,const void*,UINT);
using EndScene = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*);
using ResetDevice = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
struct Table { Draw draw{};Indexed indexed{};UP up{};IndexedUP indexedUP{};EndScene end{};ResetDevice reset{}; };
inline std::mutex tableMutex;
inline std::unordered_map<void**,Table> tables;
inline thread_local bool inside=false;
inline Table GetTable(IDirect3DDevice9* d) {
    std::lock_guard<std::mutex> lock(tableMutex);
    auto it=tables.find(*reinterpret_cast<void***>(d));return it==tables.end()?Table{}:it->second;
}
template<class F,class... Args> HRESULT Dispatch(F f,IDirect3DDevice9* d,Args... args) {
    if(!f)return D3DERR_INVALIDCALL;
    if(inside||d!=active.load()||GetCurrentThreadId()!=renderThread.load())return f(d,args...);
    inside=true;HRESULT result;
    {Pass pass(d);result=pass.skipDraw?D3D_OK:f(d,args...);}
    inside=false;return result;
}
inline HRESULT STDMETHODCALLTYPE OnDraw(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT s,UINT n){return Dispatch(GetTable(d).draw,d,t,s,n);}
inline HRESULT STDMETHODCALLTYPE OnIndexed(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,INT b,UINT m,UINT v,UINT s,UINT n){
    auto f=GetTable(d).indexed;if(!f)return D3DERR_INVALIDCALL;
    if(inside||d!=active.load()||GetCurrentThreadId()!=renderThread.load())return f(d,t,b,m,v,s,n);
    inside=true;HRESULT hr;Kind vk,pk;bool integrated=false;UINT viewReg=4;
    {Pass pass(d);vk=pass.vertexKind;pk=pass.pixelKind;
        if(pass.skipDraw){inside=false;return D3D_OK;}
        Shadows::DirectScope direct(d);
        viewReg=pass.worldViewRegister;
        if(vk==Kind::World)Shadows::Process(d,vk,pk,f,t,b,m,v,s,n,daySky.load(),&direct,pass.vs,pass.ps,pass.changedVS,viewReg);
        integrated=direct.active;hr=f(d,t,b,m,v,s,n);
    }
    if(SUCCEEDED(hr)&&(!integrated&&(vk!=Kind::World||Shadows::worldFallback)))
        Shadows::Process(d,vk,pk,f,t,b,m,v,s,n,daySky.load(),nullptr,nullptr,nullptr,false,viewReg);
    inside=false;return hr;
}
inline HRESULT STDMETHODCALLTYPE OnEndScene(IDirect3DDevice9* d) {
    auto f=GetTable(d).end;if(!f)return D3DERR_INVALIDCALL;
    if(!inside&&d==active.load()&&GetCurrentThreadId()==renderThread.load()){
        inside=true;Shadows::Finish(d,daySky.load());inside=false;
    }
    return f(d);
}
inline HRESULT STDMETHODCALLTYPE OnReset(IDirect3DDevice9* d,D3DPRESENT_PARAMETERS* p) {
    auto f=GetTable(d).reset;if(!f)return D3DERR_INVALIDCALL;
    if(d==active.load()){Shadows::Reset();ClearCache(vsCache);ClearCache(psCache);}
    return f(d,p);
}
inline HRESULT STDMETHODCALLTYPE OnUP(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT n,const void* p,UINT stride){return Dispatch(GetTable(d).up,d,t,n,p,stride);}
inline HRESULT STDMETHODCALLTYPE OnIndexedUP(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT m,UINT v,UINT n,const void* i,D3DFORMAT f,const void* p,UINT stride){return Dispatch(GetTable(d).indexedUP,d,t,m,v,n,i,f,p,stride);}
template<class F> void Hook(void** slot,F replacement,F& original) {
    if(*slot==reinterpret_cast<void*>(replacement))return;
    DWORD old;if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)){++failures;return;}
    original=reinterpret_cast<F>(*slot);
    InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(slot),reinterpret_cast<void*>(replacement));
    DWORD ignored;VirtualProtect(slot,sizeof(void*),old,&ignored);++hooked;
}
inline void Capture(IDirect3DDevice9* d) {
    if(!d)return;
    if(d!=active.load()){ClearCache(vsCache);ClearCache(psCache);active=d;++captures;}
    renderThread=GetCurrentThreadId();
    if(Shadows::enabled)Shadows::CaptureDevice(d);
    auto** table=*reinterpret_cast<void***>(d);
    std::lock_guard<std::mutex> lock(tableMutex);
    if(tables.find(table)!=tables.end())return;
    auto& h=tables[table];
    Hook(table+81,OnDraw,h.draw);Hook(table+82,OnIndexed,h.indexed);
    Hook(table+83,OnUP,h.up);Hook(table+84,OnIndexedUP,h.indexedUP);
    Hook(table+42,OnEndScene,h.end);Hook(table+16,OnReset,h.reset);
}
}
