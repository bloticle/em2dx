// Only included by the checkpoint-suppressed Win32 travel build.
// Each requested contact uses handles freshly resolved on the game thread.
void allyTrial(unsigned char* app) {
    using namespace coop::players;
    static ULONGLONG next{};
    if(!app || GetTickCount64()<next) return;
    if(app[0x106c4]) {
        next=GetTickCount64()+200;
        return;
    }
    next=GetTickCount64()+200;
    if(!takeTestFlag(L"ally-request.flag")) return;
    const auto& g=game();
    FILE* file=fopen("ally-request.txt","r");
    if(!file) return;
    unsigned action=0,a=0,b=0;
    const int n=fscanf(file,"%u%u%u",&action,&a,&b);
    fclose(file);
    DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    log_line("ALLY_QA: command %u %u %u focused=%u paused=%u",action,a,b,unsigned(pid==GetCurrentProcessId()),unsigned(app[0x209e4]));
    if(n<1 || !g.base) return;
    // This file is compiled only into the save-suppressed QA game. Compare
    // an actual quest marker through GetGlobal before/after a socket retry.
    // Simulate a guest one step behind, without touching a save file.
    if(action>=8 && action<=13 && n==1) {
        wchar_t twin[2]{},guest[2]{};
        if(GetEnvironmentVariableW(L"EM2DX_QA_TWIN",twin,2)!=1 || twin[0]!='1' ||
           GetEnvironmentVariableW(L"EM2DX_QA_GUEST_LOCK",guest,2)!=1 ||
           !g.match(0xa0c0e0,"\x8b\x44\x24\x08\x83\xec\x10\x33\xd2") ||
           !g.match(0xa0c1c0,"\x8b\x44\x24\x04\x83\xec\x10\x56\x8b\xf1\x50\x8d\x4c\x24\x08\x51")) return;
        auto globals=g.get<Object>(0x1418260);
        auto key=action==13?"DBC_IntroMoviePlayed":"RF_CriticalPath";
        using Get=bool(__thiscall*)(Object,const char*,short*);
        auto get=reinterpret_cast<Get>(g.at(0xa0c1c0));
        short before{},after{};
        if(!globals || !get(globals,key,&before)) return;
        if(action==13) {
            // Simulate a mid-chapter host whose intro already played.
            // Only the isolated host gets the marker. The visiting copy
            // must acquire it from the introduction before level setup.
            if(guest[0]!='0' || before!=0) return;
            struct It {unsigned a,b;Object node;unsigned c;} found{};
            using Lookup=It*(__thiscall*)(Object,It*,const char*);
            reinterpret_cast<Lookup>(g.at(0xa0c0e0))(globals,&found,key);
            if(!found.node || field<short>(found.node,4)!=before) return;
            short one=1;
            memcpy(found.node+4,&one,2);
            if(get(globals,key,&after))
                log_line("TWIN_QUEST: %s=%d -> %d",key,before,after);
            return;
        }
        static bool injected{};
        if(action!=8) {
            const bool leader=action>=11;
            const bool restore=action==10 || action==12;
            if(guest[0]!=(leader?'0':'1') || injected!=restore ||
               before!=(restore?(leader?4:2):3)) return;
            struct It {unsigned a,b;Object node;unsigned c;} found{};
            using Lookup=It*(__thiscall*)(Object,It*,const char*);
            reinterpret_cast<Lookup>(g.at(0xa0c0e0))(globals,&found,key);
            if(!found.node || field<short>(found.node,4)!=before) return;
            short value=restore?3:(leader?4:2);
            memcpy(found.node+4,&value,2);
            injected=!restore;
        }
        if(get(globals,key,&after))
            log_line("TWIN_QUEST: action=%u RF_CriticalPath=%d -> %d",action,before,after);
        // Exercise distant mask words and a non-boolean counter in the same packet.
        static const char* extras[]={"NOS_BlotAlley_TeddyPiece3Collected",
            "NOS_BlotAlley_NumTeddyBearsCollected","Autotopia_QuestTires02","VTL_Oasis_TrainRestored"};
        static short saved[4]{};
        static bool modified[4]{};
        for(unsigned i=0;i<4;++i) {
            const auto name=extras[i];
            short old{},value{};
            if(!get(globals,name,&old)) continue;
            if(action==11 || (action==12 && modified[i])) {
                struct It {unsigned a,b;Object node;unsigned c;} found{};
                using Lookup=It*(__thiscall*)(Object,It*,const char*);
                reinterpret_cast<Lookup>(g.at(0xa0c0e0))(globals,&found,name);
                if(!found.node || field<short>(found.node,4)!=old) continue;
                if(action==11) saved[i]=old;
                short target=action==12?saved[i]:(old>0?0:(i==1?3:1));
                memcpy(found.node+4,&target,2);
                modified[i]=action==11;
            }
            if(get(globals,name,&value))
                log_line("TWIN_EXTRA: action=%u %s=%d -> %d",action,name,old,value);
        }
        for(auto name:{"EM2_EpisodeCheck","PlayerFirstTimeInZone","BWDragon_MusicState","MSS_HiddenHeroesQuest",
            "FTL_PrescottMechTurretDoorReprogram","FTL_PrescottMechTurretLoaderToon1",
            "TRT_DestroyedDioramas","RBF_AngelOrDevil","RF_CenterPanelOpen"}) {
            short observed{};
            if(get(globals,name,&observed))
                log_line("TWIN_MARKER: %s=%d",name,observed);
        }
        return;
    }
    if(action==1) {
        static const char* maps[]={"RBC_Falls.Caverns_Angel_V1","FTL_BlotworxDragon.Main","FTL_Gulch.Canyon_v1","FTL_Fort01a.V1_Docks_AltRees","DarkBeautyCastle_v1.Stream_1","FTL_FloatGraveyard.A1_v1","FTL_FloatGraveyard.A2_v1","MeanStreet_North.Visit_2","TCY_Autotopia_Visit2.State0","YenSidsLab.Observatory","DarkBeautyCastle_v1.Stream_2","DarkBeautyCastle_v1.Stream_3","DarkBeautyCastle_v1.Stream_4","DarkBeautyCastle_v1.Stream_6","FTL_PrescottsArena.Paint","MST_NewRide.upper","FTL_PrescottsArena.Thinner","FTL_PrescottsArena.OutsideV2","MST_NewRide.SecVLower","MST_NewRide.Lower"};
        if(n!=2 || a>=sizeof(maps)/sizeof(*maps)) return;
        using Load=bool(__thiscall*)(Object,const char*);
        log_line("ALLY_QA: loading %s",maps[a]);
        reinterpret_cast<Load>(g.at(0xec7ba0))(app,maps[a]);
        return;
    }
    coop::armor::Engine world{g,nullptr,g.get<Object>(0x1415928),g.get<Object>(0x1415dc4),nullptr};
    if(!world.models_ready() || !entity(0)) {log_line("ALLY_QA: waiting for player");return;}
    struct alignas(16) Pos {float x,y,z,w;};
    auto position=[&](Object actor){
        Pos v{};
        reinterpret_cast<void(__cdecl*)(Object,Pos*)>(g.at(0x96c480))(actor,&v);
        return v;
    };
    auto player=position(entity(0));
    if(action==14 && n==2 && a && world.resolve(a)) {
        auto v=position(world.resolve(a));
        log_line("ALLY_QA: body %u xyz=%.3f %.3f %.3f",a,v.x,v.y,v.z);
        return;
    }
    log_line("ALLY_QA: player %.2f %.2f %.2f",player.x,player.y,player.z);
    if(entity(1)) {
        auto ally=position(entity(1));
        log_line("ALLY_QA: ally %.3f %.3f %.3f",ally.x,ally.y,ally.z);
    }
    if(action==6) {
        if(a<=240) runtimeOptions.fps=a;
        log_line("ALLY_QA: rate %u",frameLimit());
        return;
    }
    if(action==7 && a<=1 && entity(a)) {
        Pos dest{};
        if(auto f=fopen("ally-pos.txt","r")) {
            if(fscanf(f,"%f%f%f",&dest.x,&dest.y,&dest.z)==3)
                reinterpret_cast<void(__cdecl*)(Object,const Pos*,unsigned,unsigned)>(g.at(0x96ea90))(entity(a),&dest,1,1);
            fclose(f);
        }
        return;
    }
    if(action==2) {
        // The Steam ID lookup at 985950 uses the same bucket and node layout.
        struct Entry {unsigned id;Object actor;Entry* next;};
        const auto buckets=field<Entry**>(world.entities,8);
        const auto count=field<unsigned>(world.entities,12);
        if(!buckets || count>1000000) return;
        unsigned seen=0,bodies=0;
        for(unsigned i=0;i<count;++i) for(auto e=buckets[i];e;e=e->next) {
            if(++seen>100000) return;
            if(!e->actor || !e->id || world.resolve(e->id)!=e->actor) continue;
            world.model(e->actor,[&](std::string_view path) {
                if(blotling::model(path)) {
                    auto v=position(e->actor);
                    log_line("ALLY_QA: id %u team %u xyz %.2f %.2f %.2f %.*s",e->id,hits::team(g,e->actor),v.x,v.y,v.z,int(path.size()),path.data());
                    ++bodies;
                }
                return 0;
            });
        }
        log_line("ALLY_QA: found %u bodies in %u entries",bodies,seen);
        return;
    }
    if(!a) return;
    auto victim=world.resolve(a);
    if(!victim || !world.model(victim,blotling::model)) return;
    auto center=position(victim);
    if(action==3 || action==4) {
        if(!g.match(0xb1bc50,"\x83\xec\x24\x56\x33\xf6\x8d\x44\x24\x2c")) return;
        Object source=entity(0);
        if(action==4) {
            if(!b || a==b) return;
            source=world.resolve(b);
            if(!source || !world.model(source,blotling::model)) return;
        }
        Pos axis{0,1,0,0};
        auto alias=g.get<const char*>(0x11fce7c);
        using Touch=void(__cdecl*)(unsigned,float,Pos*,Pos*,Object,Object,unsigned,const char**);
        log_line("ALLY_QA: send type=%u source=%u target=%u team=%u",action==3?1u:0u,b,a,hits::team(g,victim));
        reinterpret_cast<Touch>(g.at(0xb1bc50))(action==3?1:0,action==3?50.f:1.f,&center,&axis,source,victim,0,&alias);
        return;
    }
    if(action==5) {
        center.y+=1;center.z+=3;
        using Set=void(__cdecl*)(Object,const Pos*,unsigned,unsigned);
        reinterpret_cast<Set>(g.at(0x96ea90))(entity(0),&center,1,1);
    }
}
