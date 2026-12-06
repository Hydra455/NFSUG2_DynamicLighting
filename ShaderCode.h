#pragma once
#include <cstdint>
#include <vector>
#include <cstddef>
using Word = std::uint32_t;
inline unsigned Operands(Word op) {
    switch(op & 0xffff) {
    case 0: return 0;
    case 1: case 6: case 7: case 14: case 15: case 16: case 19: case 31: return 2;
    case 2: case 3: case 5: case 8: case 9: case 10: case 11: case 12: case 13:
    case 17: case 20: case 21: case 22: case 23: case 24: return 3;
    case 4: case 18: return 4;
    case 0x40: case 0x41: case 0x42: return 1;
    case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: case 0x48:
    case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e:
    case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: return 2;
    case 0x50: return 4;
    case 0x51: return 5;
    default: return 999;
    }
}
inline bool Normalize(const Word* p, size_t n, std::vector<Word>& out) {
    out.clear();
    if(n < 2 || (p[0]!=0xfffe0101 && p[0]!=0xffff0101)) return false;
    out.push_back(p[0]);
    for(size_t i=1;i<n;) {
        Word op=p[i]; unsigned id=op&0xffff;
        if(id==0xfffe) { size_t k=1+((op>>16)&0x7fff); if(k>n-i)return false; i+=k; continue; }
        if(id==0xffff) {out.push_back(op);return true;}
        unsigned k=Operands(op);if(k==999 || k+1>n-i)return false;
        out.insert(out.end(),p+i,p+i+k+1);i+=k+1;
    }
    return false;
}
inline std::uint64_t Hash(const std::vector<Word>& a) {
    std::uint64_t h=14695981039346656037ull;
    for(Word x:a)for(int j=0;j<4;++j){h^=(x>>(8*j))&255;h*=1099511628211ull;}
    return h;
}
inline bool WorldCode(std::vector<Word>& a) {
    for(size_t i=1;i+2<a.size();) {
        if(a[i]==1 && a[i+1]==0xd00f0000 && a[i+2]==0x90e40001) {
            const Word replacement[]={5,0x8007000b,0x90e40001,0xa0e4005a,
                2,0xd0070000,0x80e4000b,0xa0e4005b,1,0xd0080000,0x90ff0001};
            a.erase(a.begin()+i,a.begin()+i+3);
            a.insert(a.begin()+i,replacement,replacement+11);return true;
        }
        unsigned k=Operands(a[i]); if(k==999)return false;i+=k+1;
    }
    return false;
}
inline void SkyCode(std::vector<Word>& a) {
    const Word add[]={4,0x80070000,0x80e40000,0xa0e40006,0xa0e40007};
    a.insert(a.end()-1,add,add+5);
}
