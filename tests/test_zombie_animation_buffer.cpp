#include "zombie_animation_buffer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }

// Independent IEEE binary16 decoder for checking the packed upload bytes.
float decoded(std::uint16_t bits) {
    const float sign=(bits&0x8000u) ? -1.f : 1.f;
    const int exponent=(bits>>10)&31;
    const auto fraction=bits&1023u;
    if (!exponent) return sign*std::ldexp(float(fraction),-24);
    if (exponent==31) return fraction ? std::numeric_limits<float>::quiet_NaN() :
                                      sign*std::numeric_limits<float>::infinity();
    return sign*std::ldexp(float(1024+fraction),exponent-25);
}

std::uint32_t floatBits(float value) {
    std::uint32_t bits=0;
    std::memcpy(&bits,&value,sizeof(bits));
    return bits;
}
void unchanged(const std::vector<viewer::AnimationVertex>& actual,
               const std::vector<viewer::AnimationVertex>& expected) {
    require(actual.size()==expected.size(),"Packing changed the source sample count");
    for (std::size_t sample=0;sample<actual.size();++sample) for (int axis=0;axis<4;++axis)
        require(floatBits(actual[sample].position[axis])==floatBits(expected[sample].position[axis]) &&
                floatBits(actual[sample].normal[axis])==floatBits(expected[sample].normal[axis]),
                "GPU packing must preserve every source float32 bit");
}

void knownEncodingsAndLayout() {
    struct Golden { float value;std::uint16_t bits;float result; };
    const auto midpoint=1.f+std::ldexp(1.f,-11);
    // The pinned GLM encoder rounds exact midpoints away from zero.
    for (const Golden sample:{Golden{0,0,0}, {-0.f,0x8000u,-0.f}, {1,0x3c00u,1},
                              {-2,0xc000u,-2}, {.5f,0x3800u,.5f}, {65504,0x7bffu,65504},
                              {-65504,0xfbffu,-65504}, {std::ldexp(1.f,-14),0x0400u,std::ldexp(1.f,-14)},
                              {std::ldexp(1.f,-24),0x0001u,std::ldexp(1.f,-24)},
                              {std::ldexp(1.f,-25),0x0001u,std::ldexp(1.f,-24)},
                              {std::ldexp(1.f,-26),0,0}, {midpoint,0x3c01u,1.f+std::ldexp(1.f,-10)},
                              {-midpoint,0xbc01u,-1.f-std::ldexp(1.f,-10)},
                              {std::nextafter(midpoint,1.f),0x3c00u,1},
                              {std::nextafter(midpoint,2.f),0x3c01u,1.f+std::ldexp(1.f,-10)}}) {
        const std::vector<viewer::AnimationVertex> source{{{sample.value,2,-3,1},{0,1,0,0}}};
        const auto before=source;
        const auto packed=viewer::packZombieAnimation(source);
        require(packed && packed->size()==1,"Finite representable samples must use half storage");
        const auto& bytes=packed->front().positionAndNormalX[0];
        require(bytes[0]==sample.bits && floatBits(decoded(bytes[0]))==floatBits(sample.result),
                "Binary16 encoding differs from the independent numerical fixture");
        require(bytes[1]==0x4000u && bytes[2]==0xc200u && bytes[3]==0 &&
                packed->front().normalYZ[0]==0x3c00u && packed->front().normalYZ[1]==0,
                "The first position texel must carry normal X and the shared texel must start with YZ");
        unchanged(source,before);
    }
    const auto empty=viewer::packZombieAnimation({});
    require(empty && empty->empty(),"Empty input must retain an empty packed result");
}

void pairsAcrossFrames() {
    // Three vertices per frame, three frames. The middle pair crosses a frame
    // boundary and the last sample has no partner.
    std::vector<viewer::AnimationVertex> source;
    for (int i=0;i<9;++i) {
        const float x=float(6*i+1);
        source.push_back({{x,x+1,x+2,1},{x+3,x+4,x+5,0}});
    }
    const auto packed=viewer::packZombieAnimation(source);
    const auto full=viewer::floatZombieAnimation(source);
    require(packed && packed->size()==5 && full.size()==5,"An odd final sample needs a complete pair");
    // Inspect the actual texel stream independently of its C++ field layout.
    std::array<std::uint16_t,60> halves{};
    std::array<float,60> floats{};
    std::memcpy(halves.data(),packed->data(),sizeof(halves));
    std::memcpy(floats.data(),full.data(),sizeof(floats));
    for (std::size_t i=0;i<9;++i) {
        const std::size_t pair=i/2*12;
        const std::size_t p=pair+(i%2)*4, yz=pair+8+(i%2)*2;
        int component=0;
        for (const auto offset:{p,p+1,p+2,p+3,yz,yz+1}) {
            const float expected=float(6*i+1+component++);
            require(decoded(halves[offset])==expected && floats[offset]==expected,
                    "Shader addressing must recover both samples in either precision");
        }
    }
}

void sharedPositionsKeepCornerNormals() {
    // Vertices 0 and 1 share a track across a hard edge. Vertex 2 touches it
    // in the first pose only. Odd vertex counts require padding in every frame.
    const std::vector<viewer::AnimationVertex> source{
        {{1,2,3,1},{0,0,1,0}}, {{1,2,3,1},{0,0,-1,0}}, {{1,2,3,1},{-1,0,0,0}},
        {{4,5,6,1},{0,-1,0,0}}, {{4,5,6,1},{1,0,0,0}}, {{7,8,9,1},{0,1,0,0}}};
    const auto original=source;
    const auto indexed=viewer::indexZombieAnimation(source,3);
    require(indexed && indexed->positionsPerFrame==2 && indexed->texels.size()==8 &&
            indexed->positionIndices==std::vector<std::uint16_t>{0,0,1},
            "Matching one pose must never weld diverging clips");
    const auto& t=indexed->texels;
    require(decoded(t[4][0])==4 && decoded(t[5][0])==7 && decoded(t[5][2])==9,
            "Shared and independent positions must advance with the frame");
    require(decoded(t[2][0])==0 && decoded(t[2][1])==0 && decoded(t[2][2])==1 && decoded(t[2][3])==1 &&
            decoded(t[3][0])==-1 && decoded(t[3][1])==0 && decoded(t[6][1])==-1 &&
            decoded(t[6][2])==1 && decoded(t[7][0])==0 && decoded(t[7][1])==1,
            "The two poles and four equatorial axes must have independent octahedral codes");
    unchanged(source,original);
    auto unsafe=source;
    unsafe[4].normal={0,0,0,0};
    require(!viewer::indexZombieAnimation(unsafe,3),"Zero normals must retain component storage");
    unsafe[4].normal={0,2,0,0};
    require(!viewer::indexZombieAnimation(unsafe,3),"Non-unit normals must preserve their interpolation weight");
    unsafe[4].normal={0,1,0,std::numeric_limits<float>::infinity()};
    require(!viewer::indexZombieAnimation(unsafe,3),"Duplicates must also check non-finite components");
    unsafe=source;
    unsafe[5].position.x=70000;
    require(!viewer::indexZombieAnimation(unsafe,3),"Large positions must reach the float32 fallback");
    require(!viewer::indexZombieAnimation(source,0) && !viewer::indexZombieAnimation(source,4) &&
            !viewer::indexZombieAnimation(source,1),"Invalid and unshared inputs cannot use indexed storage");
}

void foldedNormalCoordinates() {
    // On the L1 sphere these two directions have XY (-1/6, 2/6).
    // Reflecting across the lower hemisphere fold gives (-4/6, 5/6).
    const auto upper=glm::normalize(glm::vec3(-1,2,3));
    const auto lower=glm::normalize(glm::vec3(-1,2,-3));
    const std::vector<viewer::AnimationVertex> source{
        {{1,2,3,1},glm::vec4(upper,0)}, {{1,2,3,1},glm::vec4(lower,0)}};
    const auto indexed=viewer::indexZombieAnimation(source,2);
    require(indexed && indexed->texels.size()==2,"The shared position and two normals need two texels");
    const auto& oct=indexed->texels[1];
    require(std::abs(decoded(oct[0])+1.f/6)<.00025f && std::abs(decoded(oct[1])-2.f/6)<.00025f &&
            std::abs(decoded(oct[2])+4.f/6)<.00025f && std::abs(decoded(oct[3])-5.f/6)<.00025f,
            "Octahedral normal packing changed a sign or folded the wrong hemisphere");
}

void boundedErrorAndFallback() {
    const std::vector<viewer::AnimationVertex> source{
        {{-.987654f,.0000001f,1.7999f,1},{.5773503f,-.7071068f,.4082483f,0}},
        {{1.12345f,-1.65432f,-.3333333f,1},{-.8f,.6f,0,0}}};
    const auto before=source;
    const auto packed=viewer::packZombieAnimation(source);
    require(packed && packed->size()==1,"Ordinary meter-space positions must share a pair");
    for (std::size_t sample=0;sample<source.size();++sample) for (int axis=0;axis<3;++axis) {
        const auto& position=packed->front().positionAndNormalX[sample];
        require(std::abs(decoded(position[axis])-source[sample].position[axis])<.001f,
                "Ordinary animated positions must stay within one millimeter after packing");
        const auto normal=axis==0 ? position[3] : packed->front().normalYZ[2*sample+axis-1];
        require(std::abs(decoded(normal)-source[sample].normal[axis])<.0005f,
                "Packed normal components exceeded the independent error budget");
    }
    unchanged(source,before);
    for (int component=0;component<8;++component) for (const auto invalid:{65505.f,-70000.f,
            std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) {
        auto bad=source;
        (component<4 ? bad.back().position[component] : bad.back().normal[component-4])=invalid;
        const auto original=bad;
        require(!viewer::packZombieAnimation(bad),"Unsafe component must preserve the float32 upload fallback");
        unchanged(bad,original);
    }
    auto tiny=source;
    tiny[0].normal={std::ldexp(1.f,-26),-std::ldexp(1.f,-26),0,0};
    require(!viewer::packZombieAnimation(tiny),"A nonzero normal must not collapse to a zero vector");
    tiny[0].normal={-0.f,0,0,0};
    const auto zero=viewer::packZombieAnimation(tiny);
    require(zero && zero->front().positionAndNormalX[0][3]==0x8000u &&
            zero->front().normalYZ[0]==0 && zero->front().normalYZ[1]==0,
            "Originally zero normals, including signed zeros, must remain representable");
}

void boundsEncloseStoredEndpointsAndInterpolation() {
    const std::vector<viewer::AnimationVertex> source{
        {{-32.02f,-1.0006f,-.3334f,1},{0,0,1,0}}, {{32.02f,.3334f,1.0006f,1},{0,0,1,0}},
        {{-17.009f,2.001f,.00000003f,1},{0,0,1,0}}, {{31.99f,-2.001f,-1.0006f,1},{0,0,1,0}},
        {{-32.01f,.1f,0,1},{0,0,1,0}}, {{31.98f,.2f,.3f,1},{0,0,1,0}}};
    const auto before=source;
    viewer::VisibilityBounds original{glm::vec3(std::numeric_limits<float>::max()),
                                      glm::vec3(std::numeric_limits<float>::lowest())};
    for (const auto& sample:source) {
        original.minimum=glm::min(original.minimum,glm::vec3(sample.position));
        original.maximum=glm::max(original.maximum,glm::vec3(sample.position));
    }
    const auto bounds=viewer::zombieAnimationHalfBounds(original);
    require(bounds.minimum.x<=-32.03125f && bounds.maximum.x>=32.03125f,
            "Rounded endpoints extending outside the original box must enlarge it");
    require(glm::all(glm::lessThanEqual(bounds.minimum,original.minimum)) &&
            glm::all(glm::greaterThanEqual(bounds.maximum,original.maximum)),
            "Half bounds must retain every original float32 endpoint");
    const auto packed=viewer::packZombieAnimation(source);
    require(packed.has_value(),"Bounds fixture must use half storage");
    for (std::size_t frame=0;frame<3;++frame) for (std::size_t vertex=0;vertex<2;++vertex)
        for (const float fraction:{0.f,.125f,.25f,.5f,.75f,.875f,1.f}) for (int axis=0;axis<3;++axis) {
            const float first=decoded((*packed)[frame].positionAndNormalX[vertex][axis]);
            const float second=decoded((*packed)[(frame+1)%3].positionAndNormalX[vertex][axis]);
            const float value=first*(1-fraction)+second*fraction;
            require(value>=bounds.minimum[axis] && value<=bounds.maximum[axis],
                    "Bounds must enclose stored frame endpoints and interpolated wraparound poses");
        }
    unchanged(source,before);
    const viewer::VisibilityBounds overflow{{-70000,-1,-1},{70000,1,1}};
    const auto safe=viewer::zombieAnimationHalfBounds(overflow);
    require(safe.minimum.x==-70000 && safe.maximum.x==70000,"Float32 fallback bounds must retain large finite coordinates");
    const viewer::VisibilityBounds empty{glm::vec3(std::numeric_limits<float>::max()),
                                        glm::vec3(std::numeric_limits<float>::lowest())};
    const auto stillEmpty=viewer::zombieAnimationHalfBounds(empty);
    require(stillEmpty.minimum==empty.minimum && stillEmpty.maximum==empty.maximum,
            "Empty-bounds sentinels must survive half-bound preparation");
}
} // namespace

int main() {
    try {
        knownEncodingsAndLayout();
        pairsAcrossFrames();
        sharedPositionsKeepCornerNormals();
        foldedNormalCoordinates();
        boundedErrorAndFallback();
        boundsEncloseStoredEndpointsAndInterpolation();
        std::cout << "Zombie animation buffer tests passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
}
