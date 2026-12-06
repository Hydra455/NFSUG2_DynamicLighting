#pragma once
#include <d3d9.h>
#include <atomic>
#include <cmath>

namespace ShadowAudit {
inline bool enabled=true;
inline std::atomic<unsigned long> samples{},positionStream{},indexedMeshes{},validMatrices{};
// Probe the actual world draw inputs at low frequency; no buffers are modified or locked.
inline void Inspect(IDirect3DDevice9* d,unsigned long sequence) {
    if(!enabled||(sequence&63u)!=1u)return;
    ++samples;
    IDirect3DVertexDeclaration9* decl=nullptr;
    if(SUCCEEDED(d->GetVertexDeclaration(&decl))&&decl) {
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH+1]{};UINT count=MAXD3DDECLLENGTH+1;
        if(SUCCEEDED(decl->GetDeclaration(elements,&count))) {
            for(UINT i=0;i<count&&elements[i].Stream!=0xff;i++) {
                auto& e=elements[i];
                if(e.Usage==D3DDECLUSAGE_POSITION&&e.UsageIndex==0&&
                    (e.Type==D3DDECLTYPE_FLOAT3||e.Type==D3DDECLTYPE_FLOAT4)){++positionStream;break;}
            }
        }
        decl->Release();
    }
    IDirect3DIndexBuffer9* indices=nullptr;
    if(SUCCEEDED(d->GetIndices(&indices))&&indices){++indexedMeshes;indices->Release();}
    float m[16]{};
    if(SUCCEEDED(d->GetVertexShaderConstantF(0,m,4))) {
        bool finite=true,nonzero=false;
        for(float x:m){finite=finite&&std::isfinite(x);nonzero=nonzero||std::abs(x)>1e-6f;}
        if(finite&&nonzero)++validMatrices;
    }
}
}
