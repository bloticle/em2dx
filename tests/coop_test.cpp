#include "../src/fixes/remote_light.hpp"
#include "../src/fixes/fire_light.hpp"
#include "../src/ui/multiplayer.hpp"
#include "../src/fixes/visibility_probe.hpp"
#include "../src/fixes/coop_camera.hpp"
#include <limits>
#include "../src/core/camera_fov.hpp"
#include <initializer_list>
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failed %s at %d\n", #x, __LINE__); return 1; } } while (0)

int main(int argc,char** argv) {
    using namespace em2dx::fov;
    if(argc==2 && !strcmp(argv[1],"--lenses")) {
        unsigned split,horizontal,degrees;
        float f[4];
        while(scanf_s("%u %u %u %f %f %f %f",&split,&horizontal,&degrees,f,f+1,f+2,f+3)==7) {
            project(f,split!=0,horizontal!=0,degrees);
            printf("%.9g %.9g %.9g %.9g\n",f[0],f[1],f[2],f[3]);
        }
        return 0;
    }
    publish({5,10,15,30});
    CHECK(extra(Solo)==5 && extra(Online)==10 && extra(SplitP1)==15 && extra(SplitP2)==30);
    publish({6,31,500,UINT32_MAX});
    CHECK(live.load()==0);
    for(float aspect:{4.f/3,16.f/10,16.f/9,21.f/9,32.f/9}) {
        for(unsigned mode=0;mode<3;++mode) {
            const float ratio=aspect*(mode==1?.5f:mode==2?2.f:1.f);
            const float w=mode?(std::min)(1.f,ratio*0.64278761f/1.2f):.8f;
            for(auto extraDeg:stops) {
                float f[]={-.8f,.8f,.8f/aspect,-.8f/aspect,.1f,8000.f};
                CHECK(project(f,mode!=0,mode==2,extraDeg)==bool(mode||extraDeg));
                CHECK(f[0]==-f[1] && f[2]==-f[3] && f[4]==.1f && f[5]==8000.f);
                CHECK(std::abs(f[1]/f[2]-ratio)<.00001f);
                if(!extraDeg) {
                    // Compare the same rounded input as the former split projection.
                    const auto actual=1.6f/(2.f*(.8f/aspect))*(mode==2?2.f:.5f);
                    const auto prior=(std::min)(1.f,actual*0.64278761f/1.2f);
                    CHECK(f[1]==(mode?prior:.8f) && f[2]==(mode?prior/actual:.8f/aspect));
                }
                const auto degrees=std::atan(f[1])*114.591559f;
                CHECK(std::abs(degrees-(std::atan(w)*114.591559f+extraDeg))<.0001f);
            }
        }
    }
    float offset[]={-.7f,.9f,.4f,-.5f};
    CHECK(project(offset,false,false,20) && std::abs(offset[0]/offset[1]+7.f/9)<1e-6f);
    float invalid[]={0,0,1,-1};
    CHECK(!project(invalid,true,false,25));
    float huge[]={-1.5f,1.5f,1,-1};
    CHECK(project(huge,false,false,30) && std::abs(huge[1]-1.73205f)<1e-5f);
    puts("Camera FOV: 105 lens cases, profile isolation, invalid values, aspect, clipping and offset passed.");

    em2dx::coop::CameraMode cameras;
    CHECK(!cameras.update(false,true,true));
    CHECK(cameras.overrideView(true,false));
    CHECK(cameras.update(true,false,true));
    CHECK(!cameras.overrideView(true,false) && !cameras.overrideView(false,true));
    CHECK(!cameras.update(true,true,true));
    CHECK(!cameras.update(true,true,false));
    CHECK(cameras.update(true,false,false));
    CHECK(cameras.overrideView(true,false) && cameras.overrideView(false,true));
    CHECK(cameras.update(true,true,false) && cameras.update(false,true,false));
    CHECK(!cameras.overrideView(false,false));
    for (int mask=0;mask<16;++mask) {
        cameras.update(true,mask&1,mask&2,mask&4,mask&8);
        CHECK(cameras.shared==(mask!=0));
        CHECK(cameras.overrideView(true,false)==!mask && cameras.overrideView(false,true)==!mask);
    }
    CHECK(!cameras.update(true,false,false,true,false));
    CHECK(!cameras.update(true,false,false,false,true));
    CHECK(cameras.update(true,false,false));
    struct Particle {float p[3];uint32_t color;};
    Particle fx[]={{{1,2,3},0xffff0000},{{3,4,5},0xffff0000},{{123,456,789},0xff0000ff}};
    const float transform[]={1,0,0,0,0,1,0,0,0,0,1,0,8,9,10,1},tint[]={2,.5f,.1f,1};
    em2dx::render_ipc::FluidSource flame{};
    auto sample=[&](unsigned stride) {
        return em2dx::scene::fire::sample(reinterpret_cast<unsigned char*>(fx),stride,3,0,12,
            D3DDECLTYPE_D3DCOLOR,transform,tint,flame);
    };
    CHECK(!sample(12) && sample(sizeof(Particle)));
    CHECK(flame.a[0]==10 && flame.b[2]==14 && flame.rgb[1]==.25f &&
          flame.a[1]<12 && flame.b[1]>12 && flame.gain>0);
    fx[0].color=fx[1].color=0x00ff0000;
    CHECK(!sample(sizeof(Particle)));
    namespace mp=em2dx::ui::multiplayer;
    mp::available=true;
    mp::pads=0;
    auto load=[](auto& list){list.push_back(mp::Partner{42,"Host",99});};
    for (unsigned page : {9u,23u}) {
        mp::Lobby lobby;
        lobby.select(page,load);
        lobby.select(mp::Host,load);
        CHECK(!lobby.missing && lobby.launch && mp::request==mp::Host);
        CHECK(mp::target==0 && mp::roomId==0);
        mp::request=mp::None;
    }
    struct Pause {
        char hint[192]{};
        unsigned third{};
        void boolean(const char*,bool) {}
        void number(const char* key,unsigned value) {if(!strcmp(key,"i11")) third=value;}
        void string(const char* key,const char* text) {
            if(!strcmp(key,"h0")) strcpy_s(hint,text);
        }
    } pause;
    mp::Lobby panel;
    panel.select(23,load);
    mp::state=mp::Mickey;
    panel.populate(pause);
    CHECK(strstr(pause.hint,"Playing as Mickey") && !strstr(pause.hint,"Hz"));
    mp::networkSample=mp::sample(45,78,.927f);
    panel.populate(pause);
    CHECK(strstr(pause.hint,"Mickey  45 Hz  78 ms  93% OK"));
    mp::state=mp::Waiting;
    panel.populate(pause);
    CHECK(strstr(pause.hint,"Waiting  45 Hz  78 ms"));
    CHECK(!pause.third && !panel.launch && mp::request==mp::None);
    mp::state=mp::Offline;
    panel.select(mp::HostPublic,load);
    CHECK(panel.launch && mp::request==mp::Host && mp::publicRoom);
    mp::request=mp::None;
    panel.select(9,load);
    panel.select(mp::Browse,load);
    mp::pads=0;
    panel.select(mp::Pick,load);
    CHECK(mp::publicRoom && panel.launch && mp::request==mp::Join && mp::roomId==99);
    mp::request=mp::None;mp::pads=0;
    panel.select(23,load);
    mp::state=mp::Oswald;
    mp::networkSample=mp::sample(60,-1,-1.f);
    panel.populate(pause);
    CHECK(strstr(pause.hint,"Oswald  60 Hz") && !strstr(pause.hint," ms") && !strstr(pause.hint,"%"));
    mp::state=mp::RaceDrift;
    panel.populate(pause);
    CHECK(panel.online() && strstr(pause.hint,"Retry race") && !strstr(pause.hint,"Hz"));
    mp::state=mp::Recovering;
    panel.populate(pause);
    CHECK(strstr(pause.hint,"Reconnecting") && !strstr(pause.hint,"Hz"));
    mp::networkSample=0;
    mp::state=mp::NeedOverlay;
    panel.populate(pause);
    CHECK(strstr(pause.hint,"Steam Overlay"));
    mp::state=mp::Offline;
    mp::Lobby guest;
    guest.select(9,load);
    guest.select(mp::Join,load);
    CHECK(!mp::pads);
    guest.select(mp::Pick,load);
    CHECK(!guest.missing && guest.launch && mp::request==mp::Join);
    CHECK(mp::target==42 && mp::roomId==99 && !mp::publicRoom);

    using namespace em2dx::scene;
    DWORD n=0;
    CHECK(!preserveSceneColor(S_FALSE,&n,sizeof(n)) && !n);
    CHECK(worldVisibilityBegin(0x97baaa,D3DISSUE_BEGIN,true,false));
    CHECK(!worldVisibilityBegin(0x97baaa,D3DISSUE_END,true,false));
    CHECK(!worldVisibilityBegin(0x97bb28,D3DISSUE_BEGIN,true,false));
    CHECK(!worldVisibilityBegin(0x97baaa,D3DISSUE_BEGIN,false,false));
    CHECK(!worldVisibilityBegin(0x97baaa,D3DISSUE_BEGIN,true,true));
    CHECK(worldVisibilityRead(0x97b730,0,4,true,false));
    CHECK(!worldVisibilityRead(0x97b730,0,0,true,false));
    CHECK(!worldVisibilityRead(0x97b730,D3DGETDATA_FLUSH,4,true,false));
    CHECK(!worldVisibilityRead(0x97b730,0,4,true,true));
    CHECK(!worldVisibilityRead(0x97b730,0,4,false,false));
    CHECK(!worldVisibilityRead(0x97b731,0,4,true,false));
    CHECK(!preserveSceneColor(E_FAIL,&n,sizeof(n)) && !n);
    CHECK(!preserveSceneColor(S_OK,&n,1) && !n);
    CHECK(!preserveSceneColor(S_OK,nullptr,0));
    CHECK(preserveSceneColor(S_OK,&n,sizeof(n)) && n==1);
    n=228;
    CHECK(!preserveSceneColor(S_OK,&n,sizeof(n)) && n==228);
    float vertices[590][4]{};
    const float world[]={0,1,0,0, -1,0,0,0, 0,0,1,0, 10,20,30,1};
    remote::Source s{};
    auto read=[&](unsigned count) {
        return remote::endpoints(reinterpret_cast<unsigned char*>(vertices),sizeof(vertices[0]),count,world,s);
    };
    CHECK(!read(0) && !read(3) && !read(181) && !read(592) && !read(182));
    for (unsigned count:{182u,206u,590u}) {
        vertices[count-1][0]=vertices[count-2][0]=4;
        vertices[count-1][1]=-1;
        vertices[count-2][1]=1;
        CHECK(read(count) && s.brush && s.gain>0);
        CHECK(s.a[0]==10 && s.a[1]==20 && s.a[2]==30);
        CHECK(s.b[0]==10 && s.b[1]==24 && s.b[2]==30);
        vertices[count-1][0]=std::numeric_limits<float>::quiet_NaN();
        CHECK(!read(count));
    }
    return 0;
}
