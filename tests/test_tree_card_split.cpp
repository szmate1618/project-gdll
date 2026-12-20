#include "tree_card_split.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
viewer::Model fixture() {
    viewer::Model model;viewer::ImageData image;image.width=image.height=128;image.rgba.resize(128*128*4);
    const auto paint=[&](int x,int y,bool green) {
        const auto i=(y*128+x)*4;image.rgba[i]=green?40:90;image.rgba[i+1]=green?120:75;
        image.rgba[i+2]=40;image.rgba[i+3]=255;
    };
    for(int y=4;y<80;++y)for(int x=8;x<120;++x)paint(x,y,true);
    for(int y=80;y<124;++y)for(int x=60;x<68;++x)paint(x,y,false);
    // Asymmetric root flare: all source alpha must survive the narrower card.
    for(int y=120;y<124;++y)for(int x=48;x<72;++x)paint(x,y,false);
    model.images.push_back(image);viewer::Texture texture;texture.image=0;model.textures.push_back(texture);
    viewer::Material material;material.alphaMode="MASK";material.baseColorTexture=0;material.doubleSided=material.unlit=true;
    model.materials.push_back(material);viewer::Primitive mesh;mesh.material=0;
    for(const auto uv:{glm::vec2(0,0),glm::vec2(0,1),glm::vec2(1,1),glm::vec2(1,0)}) {
        viewer::Vertex vertex;vertex.uv=uv;vertex.position={uv.x*4-2,8*(1-uv.y),0};vertex.normal={0,0,1};mesh.vertices.push_back(vertex);
    }
    mesh.indices={0,1,2,0,2,3};model.primitives.push_back(mesh);return model;
}
float cross(glm::vec2 a,glm::vec2 b) { return a.x*b.y-a.y*b.x; }

bool covers(const viewer::Primitive& mesh, viewer::TreeCardRange range, glm::vec2 point) {
    for (auto i=range.first; i<range.first+range.count; i+=3) {
        const auto a=mesh.vertices.at(mesh.indices.at(i)).uv;
        const auto b=mesh.vertices.at(mesh.indices.at(i+1)).uv;
        const auto c=mesh.vertices.at(mesh.indices.at(i+2)).uv;
        if (cross(b-a,point-a)<=1e-6f && cross(c-b,point-b)<=1e-6f && cross(a-c,point-c)<=1e-6f)
            return true;
    }
    return false;
}

float area(const viewer::Primitive& mesh,viewer::TreeCardRange range) {
    float result=0;
    for (auto i=range.first; i<range.first+range.count; i+=3) {
        const auto a=mesh.vertices.at(mesh.indices.at(i)).uv;
        const auto b=mesh.vertices.at(mesh.indices.at(i+1)).uv;
        const auto c=mesh.vertices.at(mesh.indices.at(i+2)).uv;
        const float signedArea=cross(b-a,c-a)*.5f;
        require(signedArea<0,"Fitted triangle flipped or collapsed");
        result-=signedArea;
    }
    return result;
}

void checkOutlines(bool pine,bool horizontal) {
    auto model=fixture();
    auto& pixels=model.images.front().rgba;
    for (int y=0;y<80;++y) for (int x=0;x<128;++x) {
        const float u=(x-63.5f)/50, v=(y-41.5f)/37;
        if (u*u+v*v>1) pixels[(128*y+x)*4+3]=0;
    }
    if (horizontal) {
        for (auto& vertex:model.primitives[0].vertices) std::swap(vertex.position.y,vertex.position.z);
        for (int i=128*80;i<128*128;++i) pixels[4*i+3]=0;
    }
    auto mesh=model.primitives[0];
    const auto ranges=viewer::prepareTreeCard(model,mesh,pine);
    const auto baseline=ranges.split;
    require(baseline.count==(horizontal?6u:12u),"Wrong baseline card size");
    require(ranges.rectangle.count==baseline.count,"Cropping added triangles");
    require(ranges.outline.count==baseline.count+(pine?6u:12u),"Wrong number of fitted corners");
    require(area(mesh,ranges.outline)<area(mesh,ranges.rectangle) &&
            area(mesh,ranges.rectangle)<area(mesh,baseline),"Fitted card saved no area");
    using Mode=viewer::TreeBillboardMode;
    using Shape=viewer::TreeCardShape;
    const auto distant=horizontal ? Mode::Top : Mode::Side;
    for (const auto shape:{Shape::Outline,Shape::Rectangle}) {
        const auto card=ranges.select(shape,distant);
        require(card.count==baseline.count,"Distant card acquired extra corners");
        require(card.first==(horizontal ? ranges.rectangle.first : baseline.first),
                "Only the distant top card should use the cropped rectangle");
    }
    require(ranges.select(Shape::Split,distant).first==baseline.first,"Lost uncropped billboard comparison");
    require(ranges.select(Shape::Original,distant).first==0,"Lost original billboard");
    require(ranges.select(Shape::Original,Mode::Full).first==0,"Lost original card");
    require(ranges.select(Shape::Outline,Mode::Full).first==ranges.outline.first,"Lost full-detail outline");
    for (const auto range:{ranges.rectangle,ranges.outline}) {
        for (int y=0;y<128;++y) for (int x=0;x<128;++x) {
            if (!pixels[(y*128+x)*4+3]) continue;
            // Check entire texels including their outer corners.
            for (int dy:{0,1}) for (int dx:{0,1})
                require(covers(mesh,range,glm::vec2(x+dx,y+dy)/128.f),"Fitted mesh clipped painted texel");
        }
        if (!horizontal) for (unsigned i=0;i<6;++i)
            require(mesh.indices[range.first+range.count-6+i]==mesh.indices[baseline.first+6+i],
                    "Fitted canopy moved a trunk vertex");
    }
    for (const auto& vertex:mesh.vertices) {
        glm::vec3 expected(vertex.uv.x*4-2,8*(1-vertex.uv.y),0);
        if (horizontal) std::swap(expected.y,expected.z);
        require(glm::length(vertex.position-expected)<1e-6f,"Fitted UV mapping changed");
    }
    auto bad=model.primitives[0];
    bad.vertices[0].color.a=.25f;
    const auto fallback=viewer::prepareTreeCard(model,bad,pine);
    require(fallback.outline.first==0 && bad.vertices.size()==4 && bad.indices.size()==6,
            "Non-affine card must keep its original geometry");
}

void check() {
    for (const bool pine : {false,true}) for (const bool top : {false,true}) checkOutlines(pine,top);
    auto model=fixture();const auto split=viewer::splitTreeCard(model,model.primitives[0]);
    require(bool(split),"Bare-trunk card not recognized");
    require(split->mesh.vertices.size()==12 && split->mesh.indices.size()==18,"Original and replacement ranges missing");
    require(split->canopyV>=80.f/128 && split->canopyV<90.f/128,"Wrong canopy boundary/image orientation");
    require(split->trunkU.x<=48.f/128 && split->trunkU.y>=72.f/128,"Root flare clipped");
    require(split->areaRatio<.8f,"Transparent trunk space not removed");
    for(int y=0;y<128;++y)for(int x=0;x<128;++x)if(model.images[0].rgba[(y*128+x)*4+3]) {
        const glm::vec2 uv((x+.5f)/128,(y+.5f)/128);
        require(uv.y<=split->canopyV || (uv.x>=split->trunkU.x && uv.x<=split->trunkU.y),"Visible texel clipped");
    }
    for(std::size_t i=6;i<split->mesh.indices.size();i+=3) {
        const auto a=split->mesh.vertices[split->mesh.indices[i]].position;
        const auto b=split->mesh.vertices[split->mesh.indices[i+1]].position;
        const auto c=split->mesh.vertices[split->mesh.indices[i+2]].position;
        require(glm::cross(b-a,c-a).z>0,"Replacement winding flipped");
    }
    for(const auto& v:split->mesh.vertices)
        require(glm::length(v.position-glm::vec3(v.uv.x*4-2,8*(1-v.uv.y),0))<1e-6f,"UV/position interpolation changed");
    // Almost invisible paint residue must not stretch the trunk to card width.
    model.images[0].rgba[(120*128+2)*4+3]=1;
    const auto residue=viewer::splitTreeCard(model,model.primitives[0]);
    require(residue && residue->trunkU==split->trunkU && residue->canopyV==split->canopyV,"Faint residue widened trunk");
    // A low-cutoff material can make that same source texel visible.
    model.materials[0].alphaCutoff=1.f/255;
    const auto lowCutoff=viewer::splitTreeCard(model,model.primitives[0]);
    require(!lowCutoff || lowCutoff->trunkU.x<=2.f/128,"Low-cutoff source pixel clipped");
    model.materials[0].alphaCutoff=.5f;
    // A low dangling leaf moves the split down instead of being cropped away.
    auto& pixels=model.images[0].rgba;const auto leaf=(92*128+64)*4;
    pixels[leaf]=20;pixels[leaf+1]=130;pixels[leaf+2]=40;pixels[leaf+3]=255;
    require(viewer::splitTreeCard(model,model.primitives[0])->canopyV>92.f/128,"Low leaf left in trunk region");
    auto horizontal=model.primitives[0];for(auto& v:horizontal.vertices)std::swap(v.position.y,v.position.z);
    require(!viewer::splitTreeCard(model,horizontal),"Horizontal card split");
    for(std::size_t i=0;i<pixels.size();i+=4)pixels[i+1]=pixels[i];
    require(!viewer::splitTreeCard(model,model.primitives[0]),"Bare asset split without foliage evidence");
}
}
int main(){try{check();std::cout<<"Tree card split regressions passed\n";}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
