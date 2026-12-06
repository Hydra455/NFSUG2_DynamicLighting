#pragma once
#include "ShaderCode.h"
enum class Kind { Unknown, World, Sky, SkyVertex, CarPalette, Car, Reflection, Headlight, RoadReflect, RoadReflectDepth, WorldDouble, WorldMultiply, WorldMultiplySat, WorldMultiplyDepth, HeadlightDoubleAlpha, HeadlightReflect, HeadlightReflectDepth };
inline bool IsHeadlight(Kind k){return k==Kind::Headlight||k==Kind::HeadlightDoubleAlpha||k==Kind::HeadlightReflect||k==Kind::HeadlightReflectDepth;}
inline Kind Classify(std::uint64_t h) { switch(h) {
case 0xe4bc2364a9f7b9d2ull: return Kind::World;
case 0xc18a1a191ab69a2dull: return Kind::World;
case 0xfbd72aa1c0af090eull: return Kind::World;
case 0xc9259f0ceb1efce9ull: return Kind::World;
case 0x0962bd2e6568eaacull: return Kind::World;
case 0x6bc128e581b3d871ull: return Kind::World;
case 0xa2fa0a88d5bfe5c9ull: return Kind::World;
case 0xb7b3c09614a58383ull: return Kind::World;
case 0x8e223a078827115aull: return Kind::Sky;
case 0x15527b731ae02ac7ull: return Kind::SkyVertex;
case 0x8ed7aecff41cd6a4ull: return Kind::CarPalette;
case 0x30fb17a86bf77f14ull: return Kind::Car;
case 0xf7e16a27d3d4f83eull: return Kind::Reflection;
case 0xded808b1cbed302dull: return Kind::RoadReflect;
case 0x2848cad86489fb3cull: return Kind::RoadReflectDepth;
case 0x2e49799b0014f387ull: return Kind::WorldDouble;
case 0x80503cb41db93538ull: return Kind::WorldMultiply;
case 0x142b45c50ec00546ull: return Kind::WorldMultiplySat;
case 0x59a63145cb1753f8ull: return Kind::WorldMultiplyDepth;
case 0x3a276e6c5f65b7cbull: return Kind::Headlight;
case 0x05b84f9bc947fa8full: return Kind::HeadlightReflect;
case 0xc4766839248e2a34ull: return Kind::HeadlightDoubleAlpha;
case 0xeed86545fbfdd52dull: return Kind::HeadlightReflectDepth;
default: return Kind::Unknown; } }
