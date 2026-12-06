#include "ShaderCatalog.h"
#include <cassert>
int main() {
    std::vector<Word> original={0xfffe0101,0x0001fffe,0x12345678,1,0xd00f0000,0x90e40001,0xffff};
    std::vector<Word> a;
    assert(Normalize(original.data(),original.size(),a));
    assert(a.size()==5 && WorldCode(a));
    std::vector<Word> b;
    assert(Normalize(a.data(),a.size(),b)&&a==b);
    assert(a[2]==0x8007000b && a.back()==0xffff);
    std::vector<Word> sky={0xffff0101,1,0x800f0000,0x90e40000,0xffff};
    SkyCode(sky);assert(Normalize(sky.data(),sky.size(),b)&&sky==b);
    assert(Classify(0)==Kind::Unknown);
    assert(IsHeadlight(Classify(0x3a276e6c5f65b7cbull)));
    assert(Classify(0x05b84f9bc947fa8full)==Kind::HeadlightReflect);
    assert(Classify(0xc4766839248e2a34ull)==Kind::HeadlightDoubleAlpha);
    assert(Classify(0xeed86545fbfdd52dull)==Kind::HeadlightReflectDepth);
    assert(!IsHeadlight(Kind::WorldDouble));
}
