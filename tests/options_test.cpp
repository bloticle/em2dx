#include "../src/ui/options_movie.hpp"
#include "../src/ui/title_movie.hpp"
#include "../src/ui/multiplayer.hpp"
#include "../src/ui/updates.hpp"
#include "../src/ui/multiplayer_movie.hpp"
#include "../src/fixes/cloth_pose.hpp"
#include <cstdio>
#include "cloth_contacts.hpp"
#include <io.h>
#include <fcntl.h>
#include "../src/ui/visual_options.hpp"
#include "quake_options_test.hpp"
#include "remark_options_test.hpp"
#include <string>
#include <vector>

// The Python AVM1 check sends the same id/value pairs as the movie and
// consumes the same member names as GFxValue::SetMember. Its config is
// an isolated temporary file. A second mapping observes the preview.
struct MovieProbe {
    void number(const char* name,unsigned value) {printf("%s=%u\n",name,value);}
    void string(const char* name,const char* text) {printf("%s=%s\n",name,text);}
    void boolean(const char* name,bool value) {number(name,value?1:0);}
};
static int optionsSession() {
    using namespace em2dx::ui;
    VisualMenu menu;
    updates::Session update;
    if(_wgetenv(L"EM2DX_TEST_UPDATE")) {update.phase=updates::Available;update.version=0x010203;}
    multiplayer::Lobby lobby;
    multiplayer::available=true;
    multiplayer::pads=3;
    if(_wgetenv(L"EM2DX_TEST_PINS")) {
        auto& board=em2dx::pins::menu;
        board.visible=true;
        board.desk.w.owner=1;board.desk.w.linked=1;board.desk.w.day=12345;
        board.desk.w.issued=3;board.desk.w.copies[0]=3;
        board.desk.connect(2);
    }
    if(_wgetenv(L"EM2DX_TEST_ARCADE")) {
        auto& arcade=em2dx::arcade::menu;
        arcade.inside=true;arcade.host=true;arcade.unlocked=2;
        arcade.records.best[3].add(62345);
    }
    VisualPreview helper;
    const DWORD pid=GetCurrentProcessId();
    menu.preview.open(pid);
    helper.open(pid);
    unsigned id,n;
    const wchar_t* path=_wgetenv(L"EM2DX_TEST_INI");
    if(!path || !*path) return 10;
    if(auto app=_wgetenv(L"EM2DX_TEST_DISPLAY")) {
        menu.display.path=app;
        menu.display.outputs={{0,{2560,1440},{{1280,720},{1920,1080},{2560,1440}}},
                              {1,{1920,1080},{{1024,768},{1920,1080}}}};
        if(_wgetenv(L"EM2DX_TEST_REAL_OUTPUTS")) menu.display.query=DisplayOptions::enumerate;
        if(_wgetenv(L"EM2DX_TEST_UNPLUG")) {
            menu.display.query=[]() {
                static bool connected=true;
                std::vector<DisplayOptions::Output> devices{{0,{2560,1440},{{1280,720},{1920,1080},{2560,1440}}}};
                if(connected) devices.push_back({1,{1920,1080},{{1024,768},{1920,1080}}});
                connected=false;
                return devices;
            };
        }
    }
    menu.allowLens=!_wgetenv(L"EM2DX_TEST_NO_LENS");
    menu.allowVibration=_wgetenv(L"EM2DX_TEST_NO_VIBRATION")==nullptr;
    menu.allowSticks=_wgetenv(L"EM2DX_TEST_NO_STICKS")==nullptr;
    menu.allowQuakes=_wgetenv(L"EM2DX_TEST_NO_QUAKES")==nullptr;
    menu.allowRemarks=menu.allowQuakes && !_wgetenv(L"EM2DX_TEST_NO_REMARKS");
    menu.allowVoices=menu.allowQuakes && !_wgetenv(L"EM2DX_TEST_NO_VOICES");
    menu.saved=VisualOptions::read(path);
    for(;;) {
        MovieProbe output;
        if(lobby.open) lobby.populate(output);
        else if(update.open) update.populate(output);
        else {
            output.boolean("exit",lobby.exit);output.boolean("v15",false);menu.populate(output);
            update.status(output,!menu.page,menu.page==VisualMenu::categories);
        }
        output.number("queued",multiplayer::request.load());
        output.number("target",unsigned(multiplayer::target.load()));
        output.number("splash",helper.readSplash());
        output.number("remarks",menu.activeRemarks());
        output.number("voices",menu.activeVoices());
        output.number("quakes",menu.activeQuakes());
        printf("bits=%llu\n.\n",static_cast<unsigned long long>(helper.read()));
        fflush(stdout);
        if(scanf_s("%u %u",&id,&n)!=2) break;
        if(id==150 && update.route(n,!lobby.open && !menu.page)) continue;
        if(id==150 && (lobby.open || n==9 || n==23 || n==24)) {
            lobby.select(n,[](auto& list){
                for(unsigned i=1;i<=9;++i) {
                    multiplayer::Partner p{i,{}};
                    sprintf_s(p.label,"Test %u",i);
                    list.push_back(p);
                }
            });
            if(multiplayer::request==multiplayer::Leave) multiplayer::request=multiplayer::None;
        } else if(id==150) menu.changePage(n,path);
        else if(!menu.edit(id,n)) return 11;
        if(helper.read()!=(menu.page?menu.pending.pack():0)) return 12;
        if(menu.page) {
            const auto preview=VisualOptions::unpack(helper.read(),helper.readSplash());
            if(preview.pack()!=menu.pending.pack() || preview.packSplash()!=menu.pending.packSplash()) return 13;
        }
    }
    return 0;
}
int main(int argc,char** argv){
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
    if (argc==2 && !strcmp(argv[1],"--options-session")) return optionsSession();
    if (argc==2 && !strcmp(argv[1],"--display-probe")) {
        em2dx::ui::DisplayOptions data;
        data.detect();
        data.open();
        for(const auto& o:data.outputs)
            printf("D3D9 adapter %u desktop %ux%u with %zu resolutions\n",
                   o.index,o.desktop.w,o.desktop.h,o.resolutions.size());
        if(!data.available || data.query()!=data.outputs) return 1;
        for(auto value:data.saved) printf("%u ",value);
        puts("");
        return 0;
    }
#if defined(_M_IX86)
    if (argc==2 && !strcmp(argv[1],"--remark-sites")) return checkRemarkSites();
    if (argc==2 && !strcmp(argv[1],"--reaction-sites")) {
        using namespace em2dx::ui::reaction;
        char name[256];
        while(scanf_s("%255s",name,unsigned(sizeof(name)))==1) {
            unsigned mask=0;
            for(unsigned i=0;i<Count;++i)
                if(muted(all^(1u<<i),name)) mask|=1u<<i;
            if(muted(all,name) || muted(0,name)!=(mask!=0)) return 67;
            printf("%s %u\n",name,mask);
        }
        return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--quake-sites")) return checkQuakeSites();
#endif
    if (argc==2 && !strcmp(argv[1],"--contacts")) return cloth_test::contacts();
    const bool frame=argc==2 && !strcmp(argv[1],"--cloth-frame");
    const bool packed=frame || (argc==2 && !strcmp(argv[1],"--cloth-packed"));
    if (packed || (argc==2 && !strcmp(argv[1],"--cloth"))) {
        using C=em2dx::skin::ClothPose;
        C cloth;
        uint16_t ib[C::indices];
        C::Point p[C::count];
        if (fread(ib,sizeof(ib),1,stdin)!=1 || !cloth.bind(ib,C::indices)) return 4;
        if (packed) {
            static float v[C::count][14];
            while (fread(v,sizeof(v),1,stdin)==1) {
                for (int i=0;i<C::count;++i) memcpy(&p[i],v[i],12);
                if (frame) {
                    // The capture already includes the position solve and
                    // tangent transport. Apply only the corner correction.
                    if (!cloth.mapped) {
                        if (!cloth.map(p) || !cloth.shoulder.map(p)) return 6;
                        cloth.shoulder.valid=true;
                    }
                    cloth.orientJoints(&v[0][0]);
                    if (fwrite(v,sizeof(v),1,stdout)!=1) return 9;
                    continue;
                }
                if (!cloth.apply(p,C::count)) return 5;
                for (int i=0;i<C::count;++i) memcpy(v[i],&p[i],12);
                if (!cloth.updateBasis(&v[0][0]) || fwrite(v,sizeof(v),1,stdout)!=1) return 9;
            }
            return 0;
        }
        while (fread(p,sizeof(p),1,stdin)==1) {
            if (!cloth.apply(p,C::count) || fwrite(p,sizeof(p),1,stdout)!=1) return 5;
        }
        return 0;
    }
    uint8_t movie[110000];
    const auto n=unsigned(fread(movie,1,sizeof(movie),stdin));
    if(n==103722 && (!em2dx::ui::extendTitle(movie,n) || em2dx::ui::extendTitle(movie,n))) return 1;
    if (n>90000) return (em2dx::ui::extendTop(movie,n) || em2dx::ui::extendPause(movie,n)) && fwrite(movie,1,n,stdout)==n?0:1;
    if (!em2dx::ui::extendOptions(movie,n)) return 1;
    if (em2dx::ui::extendOptions(movie,n)) return 2;
    return fwrite(movie,1,n,stdout)==n?0:3;
}
