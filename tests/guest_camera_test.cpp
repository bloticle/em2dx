#include "../src/fixes/guest_camera.hpp"
#include <cstdio>
#include <initializer_list>

using namespace em2dx;
using namespace em2dx::coop;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"failed %s at %d\n",#x,__LINE__);return 1;} } while (0)

int main(int argc,char** argv) {
    // Disney Gulch 07:59:42 through 07:59:44, with the measurements
    // held between samples. The original log only sampled every 1.5 s.
    constexpr net::Point feet{28.58f,12.97f,.06f},wide{31.6036f,14.1231f,-1.85228f};
    constexpr net::Point pinned{28.7831f,14.0117f,-.0674489f};
    constexpr uint32_t actor=0x3f8;
    if (argc==2 && !std::strcmp(argv[1],"--trace")) {
        GuestCamera view{};
        unsigned ms;
        net::Point p{},eye{};
        while (std::scanf("%u%f%f%f%f%f%f",&ms,&p.x,&p.y,&p.z,&eye.x,&eye.y,&eye.z)==7) {
            if (!ms) view.arm(0,actor,p);
            if (view.sample(ms,actor,p,eye,{})) std::printf("%u\n",ms);
        }
        return 0;
    }
    for (unsigned hz:{30,45,60,90,120}) {
        GuestCamera view{};
        view.arm(1000,actor,feet);
        unsigned count=0;
        for (unsigned n=0;n<6*hz;++n) {
            unsigned t=n*1000/hz;
            if (view.sample(1000+t,actor,feet,t<1505?wide:pinned,{})) {
                CHECK(t>=1825 && t<1825+2*1000/hz);
                ++count;
            }
        }
        CHECK(count==1);
    }
    // Close from the outset, transient, late, missing samples, actor
    // replacement, movement, deliberate controls and invalid data.
    for (int i=0;i<13;++i) {
        GuestCamera view{};
        view.arm(1000,actor,feet);
        for (unsigned t=0;t<5000;t+=20) {
            auto p=feet;
            auto eye=t<200?wide:pinned;
            net::Pad pad{};
            unsigned who=actor;
            if (!i) eye=pinned;
            if (i==1 && t>=500) eye=wide;
            if (i==2 && t<3300) eye=wide;
            if (i==3 && t>=300 && t<560) continue;
            if (i==4 && t==360) ++who;
            if (i==5 && t==300) p.z+=.25f;
            if (i==6 && t==400) pad.rx=-18000;
            if (i==7 && t==120) pad.left=100;
            if (i==8 && t==500) pad.buttons=1;
            if (i==9 && t==180) p.y=NAN;
            if (i==10 && t==320) pad.ly=32000;
            if (i==11 && t>=200) eye.y+=1;
            if (i==12 && t%300==0) eye=wide;
            CHECK(!view.sample(1000+t,who,p,eye,pad));
        }
    }
#if defined(_M_IX86)
    // Exercise the exact pointer checks used before the native request.
    players::Game g{0x400000};
    alignas(4) unsigned char pm[0x140]{},cc[0x190]{},pass[0x198]{};
    auto set=[](unsigned char* p,unsigned offset,auto v){std::memcpy(p+offset,&v,sizeof(v));};
    set(pm,0x124,actor);set(pm,0x12c,cc);
    set(cc,0,g.at(0x1308250));set(cc,0x160,g.at(0x12fd1c0));set(cc,0x10,1u);
    set(cc,0x18,pass);set(cc,0x188,pass);
    set(pass,0,g.at(0x130bd00));set(pass,0x14,cc);set(pass,0x40,actor);pass[0x10]=1;
    CHECK(guest_view::followPass(g,pm,actor)==pass);
    for (auto b:{pm+0x124,cc,cc+0x10,cc+0x160,cc+0x18,cc+0x24,cc+0x180,pass,pass+0x10,
                 pass+0x14,pass+0x40,pass+0x136}) {
        *b^=1;
        CHECK(!guest_view::followPass(g,pm,actor));
        *b^=1;
    }
    set(pm,0x1c,cc);
    CHECK(!guest_view::followPass(g,pm,actor));
#endif
    std::puts("Guest camera timing, player override and follow pass checks passed");
}
