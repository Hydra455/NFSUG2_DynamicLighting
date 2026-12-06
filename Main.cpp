#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <atomic>
#include <algorithm>
#include <string>
#include <cstdlib>
#include "Lighting.h"

namespace {
using NativeUpdate = int (__cdecl*)();
NativeUpdate original{};
unsigned char* base{};
HMODULE self{};
std::atomic<int> selected{0};
std::atomic<unsigned long> calls{},keys{},overrides{};
std::atomic<int> phase{},nativeIndex{},nativeState{},gameState{},ready{},quality{};
std::atomic<bool> installed{};
std::atomic<float> nativeBlend{};
std::string status,ini;
bool enabled=true,diagnostics=true;
const char* labels[]={"Original","Night","Sunrise","Sunset","Day"};
const int indices[]={0,2,0,4,0};
const float weights[]={0,0,.45f,.35f,1};
float transitionSeconds=2;
ULONGLONG previousFrame{};
std::atomic<unsigned long> daySelectedFrames{},dayFullyActiveFrames{};
bool lightingLayout{};
bool nightEffectsLayout{};
bool disableHeadlights=true,restoreVehicleFlares=true,disableWorldFlares=true;
std::atomic<unsigned long> worldFlaresSkipped{};
std::atomic<unsigned long> nightEffectFrames{};
struct EffectFlag { unsigned address; int saved; bool owned; };
EffectFlag flags[]={{0x870cc4,0,false},{0x870ce4,0,false},{0x870ce0,0,false}};
struct SkyState { int state,phase,index; float blend,elapsed; };
SkyState saved{},applied{};
bool pendingRestore{};

template<class T> T& At(unsigned va) {return *reinterpret_cast<T*>(base+va-0x400000);}
void RestoreEffects() {
    if(!nightEffectsLayout)return;
    for(auto& f:flags)if(f.owned) {
        if(At<int>(f.address)==0)At<int>(f.address)=f.saved;
        f.owned=false;
    }
}
void ApplyEffects() {
    if(!nightEffectsLayout||!restoreVehicleFlares)return;
    const unsigned capability[]={0x8764dc,0x8764fc,0x8764f8};
    bool changed=false;
    for(int i=0;i<3;i++)if(At<int>(capability[i])>0) {
        auto& f=flags[i];int value=At<int>(f.address);
        if(value==0){At<int>(f.address)=1;changed=true;}
    }
    if(changed)++nightEffectFrames;
}
bool Match(unsigned va,const unsigned char* bytes,size_t size) {
    return std::memcmp(base+va-0x400000,bytes,size)==0;
}
void __cdecl WorldFlares(void* view,int reflection) {
    if(disableWorldFlares&&Lighting::daySky.load()>=.95f){++worldFlaresSkipped;return;}
    reinterpret_cast<void(__cdecl*)(void*,int)>(base+0x91860)(view,reflection);
}
void InstallWorldFlares() {
    const unsigned char entry[]={0x55,0x8b,0xec,0x83,0xec,0x0c,0xa1,0x40,0x3d,0x7f,0};
    if(!Match(0x491860,entry,sizeof(entry)))return;
    const unsigned sites[]={0x5cac8c,0x5cadd0,0x5caee5,0x5cb5f6,0x5cbc68};
    for(unsigned va:sites){auto* p=base+va-0x400000;int rel;std::memcpy(&rel,p+1,4);
        if(*p!=0xe8||va+5+rel!=0x491860)return;}
    for(unsigned va:sites){auto* p=base+va-0x400000;DWORD old,ignored;
        if(!VirtualProtect(p,5,PAGE_EXECUTE_READWRITE,&old))continue;
        auto rel=std::uint32_t(reinterpret_cast<std::uintptr_t>(&WorldFlares)-reinterpret_cast<std::uintptr_t>(p+5));
        std::memcpy(p+1,&rel,4);FlushInstructionCache(GetCurrentProcess(),p,5);VirtualProtect(p,5,old,&ignored);}
}
unsigned Hash(const char* s) {
    unsigned h=0xffffffffu;
    for(;*s;++s)h=h*33+static_cast<unsigned char>(*s);
    return h;
}
bool TextureTableValid() {
    const char* names[]={"SKY_SUNRISE_A","SKY_SUNRISE_A_CAP","SKY_NIGHT_A","SKY_NIGHT_A_CAP",
                         "SKY_SUNSET_A","SKY_SUNSET_A_CAP","SKY_NIGHT_A","SKY_NIGHT_A_CAP"};
    for(unsigned i=0;i<8;i++)if(At<unsigned>(0x8a07a8+i*4)!=Hash(names[i]))return false;
    return true;
}
SkyState ReadState() {
    return {At<int>(0x8a1c8c),At<int>(0x8a1c90),At<int>(0x8a1c94),
        At<float>(0x8a1c88),At<float>(0x8a1c9c)};
}
void WriteState(const SkyState& s) {
    At<int>(0x8a1c94)=s.index;At<int>(0x8a1c90)=s.phase;
    At<float>(0x8a1c88)=s.blend;At<float>(0x8a1c9c)=s.elapsed;
    At<int>(0x8a1c8c)=s.state;
}
bool Equal(const SkyState& a,const SkyState& b) {
    return a.state==b.state&&a.phase==b.phase&&a.index==b.index&&a.blend==b.blend&&a.elapsed==b.elapsed;
}
bool Ready() {
    return At<int>(0x8654a4)==6 && At<int>(0x8a1c98)==1 &&
        At<int>(0x8a1c80)==1 && TextureTableValid() && At<int>(0x870d14)==1;
}
int __cdecl UpdateSky() {
    ++calls;
    RestoreEffects();
    const bool before=Ready();
    if(pendingRestore) {
        if(before&&Equal(ReadState(),applied))WriteState(saved);
        pendingRestore=false;
    }
    int result=original();
    auto s=ReadState();
    nativeIndex=s.index;nativeState=s.state;phase=s.phase;nativeBlend=s.blend;
    gameState=At<int>(0x8654a4);quality=At<int>(0x870d14);
    bool valid=Ready();ready=valid?1:0;
    int choice=selected.load();
    if(lightingLayout&&valid) {
        // This is the device used by the game's own indexed world draw, not the startup factory device.
        Lighting::Capture(At<IDirect3DDevice9*>(0x870974));
    }
    auto now=GetTickCount64();
    float dt=previousFrame?std::min(2.0f,float(now-previousFrame)*.001f):0.016f;previousFrame=now;
    float step=transitionSeconds>0?dt/transitionSeconds:1;
    float target=enabled&&valid&&choice>=0&&choice<5?weights[choice]:0;
    float current=Lighting::weight.load();
    Lighting::weight=valid?current+std::clamp(target-current,-step,step):0;
    current=Lighting::daySky.load();target=enabled&&valid&&choice==4?1.f:0.f;
    Lighting::daySky=valid?current+std::clamp(target-current,-step,step):0;
    if(valid&&choice==4){++daySelectedFrames;if(Lighting::daySky.load()>=.95f)++dayFullyActiveFrames;}
    Lighting::headlightOff=valid&&enabled&&choice>=2?1.f:0.f;
    if(valid&&enabled)ApplyEffects();
    if(enabled&&valid&&choice>0&&choice<5&&s.index>=0&&s.index<8&&s.phase>=0&&s.phase<2&&s.state>=0&&s.state<=4) {
        float duration=At<float>(0x802954);
        if(duration>0&&duration<600) {
            saved=s;
            applied={4,0,indices[choice],1.0f,duration};
            WriteState(applied);pendingRestore=true;++overrides;
        }
    }
    return result;
}
bool Install() {
    base=reinterpret_cast<unsigned char*>(GetModuleHandleA(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return false;
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC||
       nt->OptionalHeader.SizeOfImage<0x4a1ca8)return false;
    // Both the native update and its original render-thread call must match the verified layout.
    const unsigned char start[]={0x83,0x3d,0xa4,0x54,0x86,0,6,0x74,6,0xb8,0x80,0,0,0,0xc3,0xa1,0x78,0x1c,0x8a,0};
    const unsigned char site[]={0xe8,0xb5,0x3f,4,0,0x5f,0x5e,0x5b,0x8b,0xe5,0x5d,0xc3};
    const unsigned char renderer[]={0xa1,0x94,0x1c,0x8a,0,0x8b,0x0c,0x85,0xa8,7,0x8a,0};
    const unsigned char activeRenderer[]={0x8b,0x0d,0x74,0x09,0x87,0x00,0x8b,0x01,0x89,0x44,0x24,0x1c};
    const unsigned char headlightSetting[]={0x68,0xc4,0x0c,0x87,0x00,0x6a,0x04,0x6a,0x00,0x68,0x54,0x38,0x7a,0x00};
    const unsigned char streakSetting[]={0x68,0xe0,0x0c,0x87,0x00,0x6a,0x04,0x6a,0x00,0x68,0xcc,0x37,0x7a,0x00};
    const unsigned char glowSetting[]={0x68,0xe4,0x0c,0x87,0x00,0x6a,0x04,0x6a,0x00,0x68,0xb8,0x37,0x7a,0x00};
    if(reinterpret_cast<std::uintptr_t>(base)!=0x400000 ||
       !Match(0x60faa0,start,sizeof(start))||!Match(0x5cbae6,site,sizeof(site))||
       !Match(0x60f8ac,renderer,sizeof(renderer)))return false;
    lightingLayout=Match(0x5cf790,activeRenderer,sizeof(activeRenderer));
    nightEffectsLayout=Match(0x5bef78,headlightSetting,sizeof(headlightSetting))&&
        Match(0x5bf019,streakSetting,sizeof(streakSetting))&&Match(0x5bf030,glowSetting,sizeof(glowSetting));
    original=reinterpret_cast<NativeUpdate>(base+0x20faa0);
    auto* call=base+0x1cbae6;
    DWORD old;
    if(!VirtualProtect(call,5,PAGE_EXECUTE_READWRITE,&old))return false;
    std::uint32_t rel=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&UpdateSky)-reinterpret_cast<std::uintptr_t>(call+5));
    std::memcpy(call+1,&rel,4);
    FlushInstructionCache(GetCurrentProcess(),call,5);
    DWORD ignored;VirtualProtect(call,5,old,&ignored);
    InstallWorldFlares();
    return true;
}
void Report() {
    if(!diagnostics)return;
    FILE* f=nullptr;
    if(fopen_s(&f,status.c_str(),"w")!=0||!f)return;
    fprintf(f,"NFSUG2 Dynamic Lighting v0.14a - Stable World Reference\nNative layout matched: %d\nNative updates: %lu\nKey presses: %lu\nSelected: %s\nGame state: %d\nSky shader capability: %d\nNative sky ready: %d\nNative sky index: %d\nNative sky state: %d\nNative sky phase: %d\nNative sky blend: %.3f\nOverride frames: %lu\n",
        int(installed.load()),calls.load(),keys.load(),labels[selected.load()],gameState.load(),quality.load(),
        ready.load(),nativeIndex.load(),nativeState.load(),phase.load(),double(nativeBlend.load()),overrides.load());
    fprintf(f,"Day sky weight: %.3f\nDay selected frames: %lu\nDay fully active frames: %lu\n",
        double(Lighting::daySky.load()),daySelectedFrames.load(),dayFullyActiveFrames.load());
    fprintf(f,"Active renderer layout: %d\nActive device captures: %lu\nDraw hook installs: %lu\nDraws: %lu\nLighting weight: %.3f\nWorld shader matches: %lu\nWorld modified draws: %lu\nCar shader matches: %lu\nCar modified draws: %lu\nSky shader matches: %lu\nSky modified draws: %lu\nUnmatched draws: %lu\nShader/hook failures: %lu\n",
        int(lightingLayout),Lighting::captures.load(),Lighting::hooked.load(),Lighting::draws.load(),double(Lighting::weight.load()),Lighting::worldMatches.load(),Lighting::worldDraws.load(),
        Lighting::carMatches.load(),Lighting::carDraws.load(),Lighting::skyMatches.load(),Lighting::skyDraws.load(),Lighting::unknown.load(),Lighting::failures.load());
    fprintf(f,"World flare passes skipped: %lu\nWorld additive passes skipped: %lu\n",worldFlaresSkipped.load(),Lighting::emissiveSkipped.load());
    fprintf(f,"Night effects layout: %d\nVehicle effect restoration frames: %lu\nHarmonic daylight draws: %lu\nHeadlight fade draws: %lu\n",
        int(nightEffectsLayout),nightEffectFrames.load(),Lighting::harmonicDraws.load(),Lighting::headlightDraws.load());
    fprintf(f,"Sun shader pairs: %lu\nSun draws: %lu\nSun fallbacks: %lu\nSun compile failures: %lu\nSun compiler result: 0x%08lX\nSun azimuth: %.1f\nSun elevation: %.1f\n",
        Sun::pairs.load(),Sun::draws.load(),Sun::fallbacks.load(),Sun::compileFailures.load(),
        static_cast<unsigned long>(Sun::compileResult.load()),double(Sun::azimuth),double(Sun::elevation));
    fprintf(f,"Shadow geometry samples: %lu\nPosition declaration samples: %lu\nIndexed geometry samples: %lu\nFinite world projection samples: %lu\n",
        ShadowAudit::samples.load(),ShadowAudit::positionStream.load(),ShadowAudit::indexedMeshes.load(),ShadowAudit::validMatrices.load());
    fprintf(f,"Shadow maps rendered: %lu\nShadow caster queued: %lu\nShadow caster replayed: %lu\nAlpha-tested casters: %lu\nShadow receiver draws: %lu\nShadow skipped geometry: %lu\nShadow failures: %lu\nShadow last error: 0x%08lX\n",
        Shadows::maps.load(),Shadows::queued.load(),Shadows::replayed.load(),Shadows::alphaCasters.load(),Shadows::receivers.load(),Shadows::skipped.load(),Shadows::failures.load(),static_cast<unsigned long>(Shadows::lastError.load()));
    fprintf(f,"Cached caster count: %lu\nCached caster reuse: %lu\nRetained caster replays: %lu\nPrevious maps held: %lu\nReference anchor matches: %lu\nReference fallbacks: %lu\nExact receiver shaders: %lu\nCache evictions: %lu\nSecondary target rejects: %lu\n",
        Shadows::cached.load(),Shadows::reused.load(),Shadows::retainedReplays.load(),Shadows::heldMaps.load(),
        Shadows::anchorHits.load(),Shadows::anchorFallbacks.load(),Shadows::receiverShaders.load(),Shadows::evictions.load(),Shadows::sceneRejects.load());
    fprintf(f,"Throttled shadow maps: %lu\nCompact overlay state blocks: %lu\nStationary maps held: %lu\nTransient camera rejects: %lu\n",
        Shadows::throttledMaps.load(),Shadows::compactState.load(),Shadows::stationaryMaps.load(),Shadows::referenceRejects.load());
    fprintf(f,"Single-pass world receivers: %lu\nUnsupported world receivers: %lu\nDuplicate caster transforms rejected: %lu\n",
        Shadows::directDraws.load(),Shadows::unsupportedWorld.load(),Shadows::duplicateRejected.load());
    fprintf(f,"World fallback overlays: %lu\nUnknown material: %lu\nUnsupported fixed function: %lu\nUnsupported projection: %lu\nUnsupported texture: %lu\nUnsupported vertex: %lu\nUnsupported state: %lu\nFirst unknown pixel shader: %016llX\n",
        Shadows::fallbackWorldDraws.load(),Shadows::unknownMaterial.load(),Shadows::unsupportedFixed.load(),Shadows::unsupportedProjection.load(),
        Shadows::unsupportedTexture.load(),Shadows::unsupportedVertex.load(),Shadows::unsupportedState.load(),Shadows::lastUnknownPS.load());
    fprintf(f,"Near headlight-material shadow receivers: %lu\n",Shadows::headlightReceivers.load());
    fprintf(f,"Native view anchors: %lu\nUnanchored draws rejected: %lu\nShared geometry instances captured: %lu\nReference resets: %lu\n",
        Shadows::nativeViewAnchors.load(),Shadows::unanchoredDraws.load(),Shadows::instanceCasters.load(),Shadows::referenceResets.load());
    for(unsigned i=0;i<Shadows::directModeCount;i++)fprintf(f,"Direct material mode %u: %lu\n",i,Shadows::directModeCounts[i].load());
    fclose(f);
}
float ConfigFloat(const char* key,float fallback,float low,float high,const char* section="Lighting") {
    char value[64],def[32];std::snprintf(def,sizeof(def),"%.4f",fallback);
    GetPrivateProfileStringA(section,key,def,value,sizeof(value),ini.c_str());
    char* end=nullptr;float v=std::strtof(value,&end);
    return end!=value&&std::isfinite(v)?std::clamp(v,low,high):fallback;
}
DWORD WINAPI Worker(void*) {
    char path[MAX_PATH]{};GetModuleFileNameA(self,path,MAX_PATH);
    std::string folder(path);auto slash=folder.find_last_of("\\/");
    folder=slash==std::string::npos?"":folder.substr(0,slash+1);
    ini=folder+"NFSUG2DynamicLighting.ini";status=folder+"NFSUG2DynamicLighting.status.txt";
    enabled=GetPrivateProfileIntA("Main","Enabled",1,ini.c_str())!=0;
    diagnostics=GetPrivateProfileIntA("Main","Diagnostics",1,ini.c_str())!=0;
    selected=std::clamp(int(GetPrivateProfileIntA("Main","StartPreset",0,ini.c_str())),0,4);
    transitionSeconds=ConfigFloat("TransitionSeconds",2,0,20);
    Lighting::worldGain=ConfigFloat("WorldGain",.55f,0,3);
    Lighting::worldAmbient=ConfigFloat("WorldAmbient",.48f,0,1);
    Lighting::carGain=ConfigFloat("CarGain",1.35f,0,3);
    Lighting::carAmbient=ConfigFloat("CarAmbient",.18f,0,1);
    Lighting::reflection=ConfigFloat("CarReflection",.65f,0,2);
    Lighting::carHarmonicAmbient=ConfigFloat("CarHarmonicAmbient",.55f,0,2);
    Lighting::carDirectional=ConfigFloat("CarDirectional",.32f,0,2);
    disableHeadlights=GetPrivateProfileIntA("DayEffects","DisableHeadlights",1,ini.c_str())!=0;
    restoreVehicleFlares=GetPrivateProfileIntA("DayEffects","RestoreVehicleFlares",1,ini.c_str())!=0;
    disableWorldFlares=GetPrivateProfileIntA("DayEffects","DisableWorldFlares",1,ini.c_str())!=0;
    Lighting::disableWorldAdditive=GetPrivateProfileIntA("DayEffects","DisableWorldAdditive",1,ini.c_str())!=0;
    Lighting::fadeHeadlights=disableHeadlights;
    Sun::enabled=GetPrivateProfileIntA("Sun","Enabled",1,ini.c_str())!=0;
    Sun::azimuth=ConfigFloat("Azimuth",35,-360,360,"Sun");
    Sun::elevation=ConfigFloat("Elevation",28,3,85,"Sun");
    Sun::radius=ConfigFloat("Radius",1.2f,.2f,4,"Sun");
    Sun::halo=ConfigFloat("Halo",6,Sun::radius+.1f,20,"Sun");
    Sun::intensity=ConfigFloat("Intensity",.85f,0,3,"Sun");
    ShadowAudit::enabled=GetPrivateProfileIntA("Sun","ShadowDiagnostics",1,ini.c_str())!=0;
    Shadows::enabled=GetPrivateProfileIntA("Shadows","Enabled",1,ini.c_str())!=0;
    Shadows::resolution=GetPrivateProfileIntA("Shadows","Resolution",1024,ini.c_str())>=2048?2048:1024;
    Shadows::extent=ConfigFloat("Range",110,30,300,"Shadows");
    Shadows::depthRange=ConfigFloat("DepthRange",280,80,900,"Shadows");
    Shadows::strength=ConfigFloat("Strength",.48f,0,.9f,"Shadows");
    Shadows::bias=ConfigFloat("Bias",.0060f,.0001f,.02f,"Shadows");
    Shadows::maxCasters=std::clamp(UINT(GetPrivateProfileIntA("Shadows","MaxCasters",2200,ini.c_str())),100u,4000u);
    Shadows::maxReceivers=std::clamp(UINT(GetPrivateProfileIntA("Shadows","MaxReceivers",3000,ini.c_str())),100u,6000u);
    Shadows::retentionMs=std::clamp(UINT(GetPrivateProfileIntA("Shadows","RetentionMs",8000,ini.c_str())),250u,15000u);
    Shadows::worldFallback=GetPrivateProfileIntA("Shadows","WorldFallback",1,ini.c_str())!=0;
    Shadows::minimumVisible=std::clamp(UINT(GetPrivateProfileIntA("Shadows","MinimumVisible",8,ini.c_str())),1u,100u);
    Shadows::edgeFade=ConfigFloat("EdgeFade",.18f,.035f,.4f,"Shadows");
    Shadows::filterRadius=ConfigFloat("FilterRadius",.75f,0.5f,3,"Shadows");
    Shadows::updateMs=std::clamp(UINT(GetPrivateProfileIntA("Shadows","UpdateIntervalMs",120,ini.c_str())),33u,300u);
    Shadows::depthSoftness=ConfigFloat("DepthSoftness",.0025f,.0005f,.01f,"Shadows");
    if(enabled)installed=Install();
    Report();
    bool one=false,zero=false;auto last=GetTickCount64();
    for(;;) {
        DWORD pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        bool a=(GetAsyncKeyState('1')&0x8000)!=0,b=(GetAsyncKeyState('0')&0x8000)!=0;
        if(pid==GetCurrentProcessId()){
            if(a&&!one){selected=(selected.load()+1)%5;++keys;}
            if(b&&!zero){selected=(selected.load()+4)%5;++keys;}
        }
        one=a;zero=b;
        auto now=GetTickCount64();
        if(now-last>=1000){Report();last=now;}
        Sleep(15);
    }
}
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){
        self=module;DisableThreadLibraryCalls(module);
        HANDLE thread=CreateThread(nullptr,0,Worker,nullptr,0,nullptr);if(thread)CloseHandle(thread);
    }
    return TRUE;
}
