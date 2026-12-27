#include "vehicle_photo_finish.hpp"
#include "model.hpp"
#include <algorithm>
#include <cmath>
#include <glm/common.hpp>

namespace viewer {
namespace {
// Pixel edges in the published 512 px atlases, origin at the first stored row.
// The Volvo, Vitara and Mercedes mirror one half of the nose. Keep each
// plate, badge, coloured turn signal and the outline of the original grille.
struct Box {
    int x0,y0,x1,y1;
    bool contains(int x, int y) const { return x>=x0 && x<x1 && y>=y0 && y<y1; }
};
// In the side islands +Y points up the doors, +X towards the front.
// The two pairs of X bounds trace the glass at the belt and roof.
struct Side {
    int sill, belt, roof;
    int rear, front, rearTop, frontTop;
    int post, quarterPost; // Zero for cars without a rear quarter window.
    int nose;
};
struct Pane {
    int bottom, top, left, right, leftTop, rightTop;
};
struct Photo {
    std::string_view id;
    Box plate, secondPlate, grille;
    Box lamps[2];
    int spokes;
    Side side;
    Pane windshield, rear;
};
constexpr Photo photos[] = {
    {"toyota_corolla_1999", {76,195,173,229}, {}, {328,171,427,185},
        {{261,174,308,204},{449,174,496,204}}, 8, {369,451,508,70,340,104,255,170,0,410},
        {268,326,286,469,323,432}, {246,317,27,224,61,191}},
    {"volkswagen_golf_v_2006", {70,20,164,50}, {330,17,419,41}, {317,51,435,73},
        {{263,55,313,94},{438,55,487,94}}, 10, {340,444,501,63,347,85,250,182,0,409},
        {137,193,289,465,323,432}, {125,176,26,215,48,193}},
    {"volvo_v70", {271,110,370,163}, {}, {171,112,271,162},
        {{38,113,159,165},{}}, 5, {377,456,505,21,353,34,275,229,133,424},
        {266,341,98,271,148,271}, {204,341,273,492,273,430}},
    {"suzuki_grand_vitara_2000", {286,29,334,52}, {}, {285,69,346,110},
        {{196,79,265,121},{}}, 5, {321,422,490,24,363,52,280,218,101,402},
        {192,256,247,348,280,348}, {161,245,350,490,350,449}},
    {"mercedes_benz_s_500_1995", {172,110,265,164}, {260,16,351,53}, {269,91,375,155},
        {{392,106,492,164},{}}, 8, {380,458,505,119,355,159,280,242,0,418},
        {244,324,264,427,264,370}, {239,322,73,264,138,264}},
};

glm::vec3 read(const std::uint8_t* p) { return {p[0],p[1],p[2]}; }
void write(std::uint8_t* p, glm::vec3 rgb) {
    for (int c=0; c<3; ++c) p[c] = static_cast<std::uint8_t>(glm::clamp(rgb[c]+.5f,0.f,255.f));
}

// A vertical edge in these islands is a mirror seam through the middle of
// the windshield. Only paint a seal along the actual edge of the glass.
void pane(ImageData& image, const Pane& pane) {
    for (int y=pane.bottom; y<pane.top; ++y) {
        const float t=float(y-pane.bottom)/(pane.top-pane.bottom);
        const int left=pane.left+int(t*(pane.leftTop-pane.left));
        const int right=pane.right+int(t*(pane.rightTop-pane.right));
        for (int x=left; x<right; ++x) {
            const bool seal=y<pane.bottom+3 || y>=pane.top-2 ||
                (pane.left!=pane.leftTop && x<left+2) || (pane.right!=pane.rightTop && x>=right-2);
            auto* p=&image.rgba[4*(y*image.width+x)];
            write(p,seal ? glm::vec3(34,40,47) : glm::vec3(49,69,89)+21.f*t);
            p[3]=0;
        }
    }
}

void golfBumpers(ImageData& image, const Photo& photo) {
    // Both bumpers share the dark part of the photograph above the lamps.
    for (int y=0; y<52; ++y) for (int x=0; x<495; ++x) {
        if (photo.plate.contains(x,y) || photo.secondPlate.contains(x,y)) continue;
        auto* p=&image.rgba[4*(y*image.width+x)];
        const int edge=x<250 ? 46 : 39;
        write(p,y<edge ? glm::vec3(40,44,49) : y<edge+3 ?
              glm::vec3(100,105,106) : glm::vec3(59,64,69));
        p[3]=0;
    }
}

// Two broad reflector planes, a clear top lip and a dark gasket. The moving
// reflection and the on/off state still come from the lighting pass.
void lamp(ImageData& image, Box box, float tilt) {
    for (int y=box.y0; y<box.y1; ++y) for (int x=box.x0; x<box.x1; ++x) {
        const float u = (x+.5f-box.x0)/(box.x1-box.x0);
        const float v = (y+.5f-box.y0)/(box.y1-box.y0) + tilt*(u-.5f);
        const float edge = std::min({u,1-u,v,1-v,.74f*(.86f-std::abs(u-.5f)-std::abs(v-.5f))});
        if (edge<0) continue;
        auto* p = &image.rgba[4*(y*image.width+x)];
        glm::vec3 color = v < .52f ? glm::vec3(139,156,165) : glm::vec3(188,196,192);
        if (u+.26f*v>.69f) color *= .79f;
        if (v>.78f || std::abs(u+.34f*v-.48f)<.048f) color = {217,217,200};
        if (edge<.046f) color = {50,56,62};
        write(p,color);
    }
}

void grille(ImageData& image, const Photo& photo) {
    const auto& box = photo.grille;
    for (int y=box.y0; y<box.y1; ++y) for (int x=box.x0; x<box.x1; ++x) {
        const float u = (x+.5f-box.x0)/(box.x1-box.x0);
        const float v = (y+.5f-box.y0)/(box.y1-box.y0);
        if (photo.id=="volkswagen_golf_v_2006" && std::abs(u-.5f)<.11f) continue;
        const bool vertical = photo.id=="volvo_v70";
        const float t = vertical ? (u-.16f*v+1.f)*7 : v*(box.y1-box.y0>30 ? 4 : 2);
        const float stripe = t-std::floor(t);
        const bool bright = stripe<.17f || (vertical && std::abs(u+v*.52f-1.1f)<.035f);
        write(&image.rgba[4*(y*image.width+x)],bright ? glm::vec3(124,133,141) :
              stripe<.38f ? glm::vec3(55,63,69) : glm::vec3(24,28,34));
    }
}

// Replace reflections of the photographed street with a few fixed planes of
// colour. The in-game sky can then move across clean, uninterrupted windows.
void sidePanels(ImageData& image, const Photo& photo, glm::vec3 base,
                std::initializer_list<WheelFace> wheels) {
    const auto& s = photo.side;
    const bool twoTone = photo.id=="suzuki_grand_vitara_2000";
    const int rearDoor = s.quarterPost ? s.quarterPost : s.rear;
    for (int y=s.sill; y<=s.roof+3 && y<image.height; ++y) {
        const float t=glm::clamp(float(y-s.belt)/(s.roof-s.belt),0.f,1.f);
        const float left=glm::mix(float(s.rear),float(s.rearTop),t);
        const float right=glm::mix(float(s.front),float(s.frontTop),t);
        for (int x=19; x<499; ++x) {
            auto* p=&image.rgba[4*(y*image.width+x)];
            if (y>=s.belt) {
                const float frame=std::min({float(y-s.belt), float(s.roof-y), x-left, right-x});
                if (frame< -4) continue;
                const bool post=std::abs(x-s.post)<=4 || std::abs(x-s.quarterPost)<=3;
                const bool body=frame<0;
                const float light=18*t + (x+32*t>s.post+36 ? 5.f : 0.f);
                const auto glass=glm::vec3(46,68,92)+light;
                write(p,body ? base+4.f : post || frame<2 ? glm::vec3(34,40,47) : glass);
                p[3]=body ? 255 : 0;
                continue;
            }
            const float bonnet=glm::clamp(float(x-s.front)/(499-s.front),0.f,1.f);
            if (y>s.belt+(s.nose-s.belt)*bonnet+3) continue;
            // Tail lights and front indicators remain in their own islands.
            if (x<31 && p[0]>p[1]+24) continue;
            float radius=2.f;
            for (const auto& w:wheels) {
                const float dx=(x+.5f-2*w.x)/(2*w.rx), dy=(y+.5f-2*w.y)/(2*w.ry);
                radius=std::min(radius,dx*dx+dy*dy);
            }
            if (radius<.91f) continue;
            const float height=float(y-s.sill)/(s.belt-s.sill);
            const bool seam=x==s.post || x==rearDoor || x==s.front;
            const int handle = (x<s.post ? rearDoor : s.post)+11;
            const bool latch=x>=handle && x<handle+16 && y>=s.belt-15 && y<s.belt-11;
            const bool skirt=twoTone && (height<.41f || radius<1.46f);
            const bool rubber=radius<1.03f || height<.05f;
            const float bevel=glm::smoothstep(.72f,.96f,height)*12.f - (height<.28f ? 12.f : 0.f);
            auto color=skirt ? glm::vec3(154,158,155) : base+bevel;
            if (seam) color*=.67f;
            if (radius<1.14f || (height>.69f && height<.72f)) color+=12.f;
            if (rubber) color={41,43,47};
            if (latch) color=y==s.belt-12 ? glm::vec3(174,172,166) : glm::vec3(57,61,65);
            write(p,color);
            p[3]=(skirt || rubber || latch) ? 0 : 255;
        }
    }
}

// Wheel faces share their UVs between the parked shell and rolling mesh.
// Radial shading avoids a painted shadow revolving with the spokes.
void wheelFace(ImageData& image, WheelFace wheel, int spokes) {
    const float sx=image.width/256.f, sy=image.height/256.f;
    const float cx=sx*wheel.x, cy=sy*wheel.y, rx=sx*wheel.rx, ry=sy*wheel.ry;
    const int top=std::max(0,int(cy-ry)), left=std::max(0,int(cx-rx));
    const int bottom=std::min(image.height,int(cy+ry)), right=std::min(image.width,int(cx+rx));
    for (int y=top; y<bottom; ++y) for (int x=left; x<right; ++x) {
        const float u=(x+.5f-cx)/rx, v=(y+.5f-cy)/ry;
        const float r=std::sqrt(u*u+v*v);
        if (r>.88f) continue;
        const float a=std::atan2(v,u);
        const float ray=std::cos(spokes*a);
        glm::vec3 color(41,42,44);
        if (r<.64f) {
            if (r>.58f) color={161,159,150};
            else if (r<.11f) color={81,85,87};
            else if (r<.245f) color = std::cos(5*a)>.55f && r>.155f ? glm::vec3(48,50,51) : glm::vec3(143,142,137);
            else if (ray>-.1f+r*.8f) color = ray>.75f ? glm::vec3(169,171,163) : glm::vec3(113,119,122);
            else color = r>.5f ? glm::vec3(34,37,42) : glm::vec3(56,60,63);
        } else if (r>.73f && r<.79f) color={56,56,55};
        auto* p=&image.rgba[4*(y*image.width+x)];
        write(p,glm::mix(color,read(p),glm::smoothstep(.80f,.88f,r)));
    }
}

// These two models have small photographic inserts in otherwise flat artwork.
// Keep the edits inside the inserts. In particular, most of the Focus atlas
// is unrelated to the body, even though its texels have similar colours.
void focusInserts(ImageData& image) {
    pane(image,{690,707,172,231,182,221});
    pane(image,{690,709,96,154,102,148});
    pane(image,{785,804,129,238,156,228});
    for (int y=787; y<803; ++y) {
        const int rearPost=207-(y-787)/2;
        for (int x : {169,170,171,rearPost,rearPost+1})
            write(&image.rgba[4*(y*image.width+x)],{33,39,45});
    }
    lamp(image,{168,671,185,683},.38f);
    lamp(image,{219,671,237,683},-.38f);
}

void keiInserts(ImageData& image) {
    pane(image,{39,61,9,119,24,103});
    pane(image,{102,121,136,174,155,175});
    lamp(image,{4,22,32,29},0.f);
    lamp(image,{95,22,123,29},0.f);
}
}

bool paintVehiclePhoto(ImageData& atlas, std::string_view type, glm::vec3 base,
                       std::initializer_list<WheelFace> wheels) {
    if (type=="ford_focus_2005" && atlas.width==1024 && atlas.height==1024) {
        focusInserts(atlas);
        for (const auto& wheel:wheels) wheelFace(atlas,wheel,5);
        return true;
    }
    if (type=="japanese_kei_truck_1990s" && atlas.width==256 && atlas.height==128) {
        keiInserts(atlas);
        for (const auto& wheel:wheels) wheelFace(atlas,wheel,8);
        return true;
    }
    if (atlas.width!=512 || atlas.height!=512) return false;
    const auto* photo=std::find_if(std::begin(photos),std::end(photos),
                                  [&](const Photo& p){return p.id==type;});
    if (photo==std::end(photos)) return false;
    const auto original=atlas.rgba;
    const int stride=atlas.width*4;
    for (int y=2; y<atlas.height-2; ++y) for (int x=2; x<atlas.width-2; ++x) {
        if (photo->plate.contains(x,y) || photo->secondPlate.contains(x,y)) continue;
        const int offset=y*stride+4*x;
        const auto* src=original.data()+offset;
        const auto rgb=read(src);
        // Keep seams and lamp boundaries. Consolidate small reflections into
        // broad steps of light, without bleeding paint into adjacent glass.
        glm::vec3 sum=rgb*2.f;
        float weight=2.f;
        for (int d : {-8,8,-2*stride,2*stride}) {
            const auto* tap=src+d;
            if (std::abs(int(src[3])-int(tap[3]))>60 || std::abs(int(src[1])-int(tap[1]))>44) continue;
            sum+=read(tap);
            weight+=1;
        }
        auto color=sum/weight;
        if (src[3]) {
            const float light=glm::dot(color-base,glm::vec3(.25f,.6f,.15f));
            const float step=std::round(light/14.f)*14.f;
            const auto tone=base+glm::clamp(.24f*step+.32f*light,-31.f,33.f);
            color=glm::mix(color,tone,src[3]/255.f);
        } else if (color.b-color.r>22 && color.b-color.g>5 && color.b<172) {
            const float band=std::round((color.g-83.f)/23.f);
            color=glm::mix(color,glm::vec3(54,79,103)+band*12.f,.68f);
        }
        write(atlas.rgba.data()+offset,color);
    }
    sidePanels(atlas,*photo,base,wheels);
    pane(atlas,photo->windshield);
    pane(atlas,photo->rear);
    if (type=="volkswagen_golf_v_2006") golfBumpers(atlas,*photo);
    for (const auto& wheel:wheels) wheelFace(atlas,wheel,photo->spokes);
    // The Vitara's close wheel caps sample the tailgate spare.
    if (type=="suzuki_grand_vitara_2000") wheelFace(atlas,{61,33,30,30},photo->spokes);
    grille(atlas,*photo);
    const float tilt=type=="volkswagen_golf_v_2006" ? .27f : .07f;
    lamp(atlas,photo->lamps[0],tilt);
    lamp(atlas,photo->lamps[1],-tilt);
    return true;
}
}
