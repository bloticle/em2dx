#pragma once
#include "reaction_options.hpp"
#include "display_options.hpp"
#include "pickup_options.hpp"
#include <windows.h>
#include <array>
#include "../core/stick_profile.hpp"
#include "../core/prompt_style.hpp"
#include "../core/tuning.hpp"
#include "../core/texture_options.hpp"
#include "../core/camera_fov.hpp"
#include "../net/recovery.hpp"
#include <cstdint>
#include <cstdio>
#include <cwchar>

// One schema for the original game's Scaleform callbacks and the live helper.
// The bit numbers are part of the shader ABI. Do not sort them by menu order.
namespace em2dx::ui {
inline constexpr const wchar_t* visualKeys[]={
    L"VolumetricFog",L"PointScattering",L"RimLight",L"Enamel",L"Bloom",L"AmbientOcclusion",
    L"InkContours",L"Detail",L"ColorGrade",L"ColorBleed",L"LightStreaks",L"LightShafts",
    L"WrapLighting",L"HemisphereBounce",L"StarGlints",L"EdgeSmoothing"};
inline constexpr const wchar_t* strengthKeys[]={L"Bloom",L"Contact",L"Detail",L"Shafts"};
inline constexpr const wchar_t* quakeKeys[]={L"QuakeRumble",L"QuakeSound",L"QuakeCameraShake",L"MickeyQuakeLines"};
inline constexpr const char* strengthNames[]={"Bloom  ","Contact Shadows  ","Detail  ","Light Shafts  "};
struct Switch { unsigned bit; const char* label; };
struct VisualPage {const char* name; Switch items[5];};
inline constexpr VisualPage remarkPage={"Pickups & Exits",{
    {remarks::Cloth,"Gus on Cloth Finds"},{remarks::Chest,"Gus on Chest Finds"},
    {remarks::MickeyExit,"Mickey Exit Calls"},{remarks::OswaldExit,"Oswald Exit Calls"},{}}};
inline constexpr VisualPage voicePage={"Oswald Chatter",{
    {reaction::Remarks,"Idle & Player Remarks"},{reaction::Combat,"Combat Quips"},
    {reaction::Travel,"Gliding & Tossing"},{reaction::Magic,"Magic Ink Remarks"},
    {reaction::Recovery,"Respawn & Revive"}}};
inline constexpr VisualPage pages[]={
    {"Lighting",{{16,"World Lighting"},{5,"Ambient Occlusion"},{12,"Wrap Lighting"},{13,"Sky Bounce"},{2,"Rim Light"}}},
    {"Atmosphere",{{0,"Volumetric Fog"},{1,"Light Scattering"},{4,"Bloom"},{11,"Light Shafts"},{10,"Light Streaks"}}},
    {"Materials",{{3,"Enamel"},{6,"Ink Contours"},{8,"Color Grading"},{9,"Color Bleed"},{14,"Star Glints"}}},
    {"Image",{{15,"Edge Smoothing"},{7,"Surface Detail"},{},{},{}}},
    {"Accessibility",{{0,"Quake Rumble"},{1,"Quake Sound"},{2,"Quake Camera Shake"},{3,"Mickey Quake Lines"},{}}}
};
inline constexpr const wchar_t* worldKeys[]={L"Reflections",L"ActorShadows",L"ContactShadows",L"VoxelLighting",L"WaterDrops"};
inline constexpr VisualPage worldPage={"World Effects",{{0,"Reflections"},{1,"Character Shadows"},
    {2,"Contact Shadows"},{3,"Voxel Lighting"},{4,"Water Droplets"}}};
struct GameOptions {
    unsigned fps=0, syncHz=60;
    bool originals=true, ink=true, horizontal=false, vsync=false;
    bool operator==(const GameOptions&) const = default;
    template<unsigned N>
    static unsigned cycle(unsigned value,const unsigned (&values)[N]) {
        for(unsigned n:values) if(n>value) return n;
        return values[0];
    }
};
struct OnlineOptions {
    bool inviteOnly=false,autoInvite=true,stats=false,joinCamera=true;
    unsigned retrySeconds=60;
    bool operator==(const OnlineOptions&) const = default;
};
struct VisualOptions {
    tuning::Values tuningValues;
    OnlineOptions online;
    fov::Values angles{};
    std::array<unsigned,StickProfile::slots> vibration{100,100,100,100};
    GameOptions game;
    std::array<StickProfile,StickProfile::slots> sticks{};
    std::array<unsigned,StickProfile::slots> icons{};
    std::array<ButtonLayout,StickProfile::slots> buttons{};
    static constexpr const wchar_t* banks[]={L"FaceLayout",L"DirectionLayout"};
    static constexpr const wchar_t* devices[]={L"Controller1",L"Controller2",L"Controller3",L"Controller4"};
    unsigned worldMask=31;
    // Static samplers are created once, before the first preview.
    static constexpr unsigned filters[]={1,2,4,8,16};
    unsigned anisotropy=16;
    TextureOptions textures;
    static unsigned readFilter(const wchar_t* path) {
        auto n=GetPrivateProfileIntW(L"Visuals",L"Anisotropy",16,path);
        for(auto choice:filters) if(choice==n) return n;
        return 16;
    }
    unsigned mask=0x1ffff;
    unsigned level[4]={50,50,50,50};
    unsigned remarkMask=remarks::all;
    unsigned voiceMask=reaction::all;
    unsigned quakeMask=15; // Game-local, never sent as shader flags.
    static VisualOptions read(const wchar_t* path,GameOptions fallback={}) {
        VisualOptions v;
        v.anisotropy=readFilter(path);
        v.textures=TextureOptions::read(path);
        auto percent=[&](const wchar_t* key,unsigned minValue) {
            const unsigned n=GetPrivateProfileIntW(L"Tuning",key,100,path);
            return n>=minValue && n<=200 && n%25==0?n:100u;
        };
        v.tuningValues.allyPower=percent(L"AllyPaintPower",50);
        v.tuningValues.allySlow=percent(L"AllyPaintSlow",0);
        for(unsigned i=0;i<fov::Count;++i)
            v.angles[i]=fov::checked(GetPrivateProfileIntW(L"FieldOfView",fov::keys[i],0,path));
        for(unsigned i=0;i<tuning::switchCount;++i)
            if(!GetPrivateProfileIntW(L"Tuning",tuning::switches[i].key,1,path)) v.tuningValues.mask&=~(1u<<i);
        for(unsigned i=0;i<tuning::levelCount;++i) {
            const auto n=GetPrivateProfileIntW(tuning::section(i),tuning::levels[i].key,50,path);
            if(n<=100) v.tuningValues.strength[i]=n;
        }
        for(unsigned i=0;i<v.sticks.size();++i) {
            auto read=[&](const wchar_t* key,unsigned fallbackValue,unsigned low,unsigned high) {
                unsigned value=GetPrivateProfileIntW(devices[i],key,fallbackValue,path);
                return value>=low && value<=high?value:fallbackValue;
            };
            for(unsigned group=0;group<2;++group)
                v.buttons[i].load(group,read(banks[group],0,0,0x3ffff));
            v.vibration[i]=read(L"Vibration",100,0,100);
            v.icons[i]=read(L"ButtonIcons",0,0,glyph::Count-1);
            const unsigned x=read(L"LookResponse",100,50,200);
            v.sticks[i]={read(L"FlipX",0,0,1)!=0,read(L"FlipY",0,0,1)!=0,
                read(L"MoveDeadZone",20,0,50),read(L"LookDeadZone",20,0,50),
                read(L"MoveResponse",100,50,200),x,read(L"LookResponseY",x,50,200)};
            auto range=[&](const wchar_t* start,const wchar_t* full) {
                TriggerRange r{GetPrivateProfileIntW(devices[i],start,0,path),
                               GetPrivateProfileIntW(devices[i],full,100,path)};
                return r.valid()?r:TriggerRange{};
            };
            v.sticks[i].triggers={range(L"LTStart",L"LTFull"),range(L"RTStart",L"RTFull"),
                                  read(L"SwapTriggers",0,0,1)!=0};
        }
        auto& g=v.game;
        g.fps=GetPrivateProfileIntW(L"Game",L"FrameLimit",fallback.fps,path);
        if(g.fps>1000 || (g.fps && g.fps<15)) g.fps=0;
        g.syncHz=GetPrivateProfileIntW(L"Game",L"OnlineHz",fallback.syncHz,path);
        if(g.syncHz<30 || g.syncHz>120) g.syncHz=60;
        v.online.inviteOnly=GetPrivateProfileIntW(L"Online",L"InviteOnly",0,path)!=0;
        v.online.autoInvite=GetPrivateProfileIntW(L"Online",L"AutoInvite",1,path)!=0;
        v.online.stats=GetPrivateProfileIntW(L"Online",L"PauseStats",0,path)!=0;
        v.online.joinCamera=GetPrivateProfileIntW(L"Online",L"JoinCamera",1,path)!=0;
        v.online.retrySeconds=net::Recovery::seconds(GetPrivateProfileIntW(L"Online",L"RetrySeconds",60,path));
        g.originals=GetPrivateProfileIntW(L"Game",L"OriginalGremlinNames",fallback.originals,path)!=0;
        g.horizontal=GetPrivateProfileIntW(L"Game",L"HorizontalSplit",fallback.horizontal,path)!=0;
        g.vsync=GetPrivateProfileIntW(L"Game",L"VSync",fallback.vsync,path)!=0;
        g.ink=GetPrivateProfileIntW(L"Visuals",L"InkDrips",fallback.ink,path)!=0;
        for(unsigned i=0;i<5;++i)
            if(!GetPrivateProfileIntW(L"Visuals",worldKeys[i],1,path)) v.worldMask&=~(1u<<i);
        v.mask=GetPrivateProfileIntW(L"Visuals",L"Mask",65535,path)&65535;
        for(unsigned i=0;i<16;++i)
            if(!GetPrivateProfileIntW(L"Visuals",visualKeys[i],1,path)) v.mask&=~(1u<<i);
        wchar_t system[32]{};
        GetPrivateProfileStringW(L"Lighting",L"System",L"World",system,32,path);
        for(unsigned i=0;i<remarks::Count;++i)
            if(!GetPrivateProfileIntW(L"Accessibility",remarks::keys[i],1,path)) v.remarkMask&=~(1u<<i);
        for(unsigned i=0;i<reaction::Count;++i)
            if(!GetPrivateProfileIntW(L"Accessibility",reaction::keys[i],1,path)) v.voiceMask&=~(1u<<i);
        if(!_wcsicmp(system,L"World")) v.mask|=1u<<16;
        for(unsigned i=0;i<4;++i) {
            UINT n=GetPrivateProfileIntW(L"Strength",strengthKeys[i],50,path);
            v.level[i]=n<=100?n:50;
            if(!GetPrivateProfileIntW(L"Accessibility",quakeKeys[i],1,path)) v.quakeMask&=~(1u<<i);
        }
        return v;
    }

    // Preserve comments, unknown keys, and any concurrent edits to other
    // options. A bit disabled in the original global mask must also be
    // enabled there when the player explicitly turns its checkbox on.
    bool save(const wchar_t* path,const VisualOptions& before,const std::wstring& displayUndo={}) const {
        const unsigned changed=mask^before.mask;
        if (displayUndo.empty() && !changed && angles==before.angles && tuningValues==before.tuningValues && anisotropy==before.anisotropy && textures==before.textures && online==before.online && vibration==before.vibration && icons==before.icons && sticks==before.sticks && buttons==before.buttons && worldMask==before.worldMask && game==before.game && remarkMask==before.remarkMask && voiceMask==before.voiceMask && quakeMask==before.quakeMask && !memcmp(level,before.level,sizeof(level))) return true;
        wchar_t tmp[MAX_PATH]{};
        if(swprintf_s(tmp,L"%s.%lu.tmp",path,GetCurrentProcessId())<0) return false;
        if(!CopyFileW(path,tmp,TRUE)) {
            if(GetLastError()!=ERROR_FILE_NOT_FOUND) return false;
            HANDLE f=CreateFileW(tmp,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(f==INVALID_HANDLE_VALUE) return false;
            CloseHandle(f);
        }
        bool ok=true;
        auto write=[&](const wchar_t* section,const wchar_t* key,const wchar_t* value) {
            if(!WritePrivateProfileStringW(section,key,value,tmp)) ok=false;
        };
        auto number=[&](const wchar_t* section,const wchar_t* key,unsigned value) {
            wchar_t s[16]; swprintf_s(s,L"%u",value); write(section,key,s);
        };
        if(!displayUndo.empty()) write(L"Display",L"Undo",displayUndo.c_str());
        if(tuningValues.allyPower!=before.tuningValues.allyPower)
            number(L"Tuning",L"AllyPaintPower",tuningValues.allyPower);
        if(tuningValues.allySlow!=before.tuningValues.allySlow)
            number(L"Tuning",L"AllyPaintSlow",tuningValues.allySlow);
        for(unsigned i=0;i<tuning::switchCount;++i)
            if((tuningValues.mask^before.tuningValues.mask)&(1u<<i))
                number(L"Tuning",tuning::switches[i].key,(tuningValues.mask>>i)&1);
        for(unsigned i=0;i<tuning::levelCount;++i)
            if(tuningValues.strength[i]!=before.tuningValues.strength[i])
                number(tuning::section(i),tuning::levels[i].key,tuningValues.strength[i]);
        for(unsigned i=0;i<fov::Count;++i)
            if(angles[i]!=before.angles[i]) number(L"FieldOfView",fov::keys[i],angles[i]);
        if(textures.mode!=before.textures.mode) number(L"Textures",L"Upscale",textures.mode);
        if(textures.cacheMiB!=before.textures.cacheMiB) number(L"Textures",L"CacheMiB",textures.cacheMiB);
        if(textures.workKi!=before.textures.workKi) number(L"Textures",L"WorkKi",textures.workKi);
        if(anisotropy!=before.anisotropy) number(L"Visuals",L"Anisotropy",anisotropy);
        for(unsigned i=0;i<5;++i) if((worldMask^before.worldMask)&(1u<<i))
            number(L"Visuals",worldKeys[i],(worldMask>>i)&1);
        for(unsigned i=0;i<sticks.size();++i) {
            for(unsigned g=0;g<2;++g)
                if(buttons[i].bank[g]!=before.buttons[i].bank[g])
                    number(devices[i],banks[g],buttons[i].bank[g]);
            if(vibration[i]!=before.vibration[i]) number(devices[i],L"Vibration",vibration[i]);
            if(icons[i]!=before.icons[i]) number(devices[i],L"ButtonIcons",icons[i]);
            const auto& next=sticks[i];
            const auto& oldPad=before.sticks[i];
            auto range=[&](const wchar_t* start,const wchar_t* full,TriggerRange a,TriggerRange b) {
                if(a==b) return;
                // A malformed pair falls back to stock together. Replace both
                // values on edit so an invalid partner cannot undo the change.
                number(devices[i],start,a.start);
                number(devices[i],full,a.full);
            };
            range(L"LTStart",L"LTFull",next.triggers.left,oldPad.triggers.left);
            range(L"RTStart",L"RTFull",next.triggers.right,oldPad.triggers.right);
            if(next.triggers.swap!=oldPad.triggers.swap) number(devices[i],L"SwapTriggers",next.triggers.swap);
            if(next.flipX!=oldPad.flipX) number(devices[i],L"FlipX",next.flipX);
            if(next.flipY!=oldPad.flipY) number(devices[i],L"FlipY",next.flipY);
            if(next.moveZone!=oldPad.moveZone) number(devices[i],L"MoveDeadZone",next.moveZone);
            if(next.lookZone!=oldPad.lookZone) number(devices[i],L"LookDeadZone",next.lookZone);
            if(next.moveGain!=oldPad.moveGain) number(devices[i],L"MoveResponse",next.moveGain);
            // An older profile supplies X for both axes. Pin Y on the
            // first X edit so a restart preserves the independent response.
            if(next.lookGainY!=oldPad.lookGainY || next.lookGain!=oldPad.lookGain)
                number(devices[i],L"LookResponseY",next.lookGainY);
            if(next.lookGain!=oldPad.lookGain) number(devices[i],L"LookResponse",next.lookGain);
        }
        const auto& prev=before.game;
        if(game.fps!=prev.fps) number(L"Game",L"FrameLimit",game.fps);
        if(game.syncHz!=prev.syncHz) number(L"Game",L"OnlineHz",game.syncHz);
        if(online.inviteOnly!=before.online.inviteOnly) number(L"Online",L"InviteOnly",online.inviteOnly);
        if(online.autoInvite!=before.online.autoInvite) number(L"Online",L"AutoInvite",online.autoInvite);
        if(online.stats!=before.online.stats) number(L"Online",L"PauseStats",online.stats);
        if(online.joinCamera!=before.online.joinCamera) number(L"Online",L"JoinCamera",online.joinCamera);
        if(online.retrySeconds!=before.online.retrySeconds) number(L"Online",L"RetrySeconds",online.retrySeconds);
        if(game.originals!=prev.originals) number(L"Game",L"OriginalGremlinNames",game.originals);
        if(game.horizontal!=prev.horizontal) number(L"Game",L"HorizontalSplit",game.horizontal);
        if(game.vsync!=prev.vsync) number(L"Game",L"VSync",game.vsync);
        if(game.ink!=prev.ink) number(L"Visuals",L"InkDrips",game.ink);
        unsigned old=GetPrivateProfileIntW(L"Visuals",L"Mask",65535,tmp);
        unsigned enabled=old|(changed&mask&65535);
        if(old!=enabled) number(L"Visuals",L"Mask",enabled);
        for(unsigned i=0;i<16;++i) if(changed&(1u<<i))
            number(L"Visuals",visualKeys[i],(mask>>i)&1);
        if(changed&(1u<<16)) write(L"Lighting",L"System",mask&(1u<<16)?L"World":L"Classic");
        for(unsigned i=0;i<4;++i) if(level[i]!=before.level[i])
            number(L"Strength",strengthKeys[i],level[i]);
        for(unsigned i=0;i<remarks::Count;++i) if((remarkMask^before.remarkMask)&(1u<<i))
            number(L"Accessibility",remarks::keys[i],(remarkMask>>i)&1);
        for(unsigned i=0;i<reaction::Count;++i) if((voiceMask^before.voiceMask)&(1u<<i))
            number(L"Accessibility",reaction::keys[i],(voiceMask>>i)&1);
        for(unsigned i=0;i<4;++i) if((quakeMask^before.quakeMask)&(1u<<i))
            number(L"Accessibility",quakeKeys[i],(quakeMask>>i)&1);
        WritePrivateProfileStringW(nullptr,nullptr,nullptr,tmp);
        if(ok && MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
        DeleteFileW(tmp);
        return false;
    }
    uint64_t pack() const {
        // Disabled bits leave the original preview format at its defaults.
        uint64_t bits=mask|0x80000000u|((worldMask^31u)<<17)|(!game.ink<<22);
        // Bits 23..29 carry seven renderer switches. A zero preserves the original defaults.
        static_assert(tuning::guardianInk-tuning::crystals==6);
        bits|=((~tuningValues.mask>>tuning::crystals)&127u)<<23;
        for(unsigned i=0;i<4;++i) bits|=uint64_t(level[i])<<(32+8*i);
        return bits;
    }
    unsigned packSplash() const {
        static_assert(tuning::levelCount==tuning::splashSize+4);
        unsigned bits=0;
        for(unsigned i=0;i<4;++i) bits|=tuningValues.strength[tuning::splashSize+i]<<(8*i);
        return bits;
    }
    static VisualOptions unpack(uint64_t bits,unsigned splash=0x32323232u) {
        VisualOptions v;
        v.mask=unsigned(bits)&0x1ffff;
        v.worldMask=31u^((unsigned(bits)>>17)&31u);
        v.game.ink=!(bits&(1u<<22));
        v.tuningValues.mask^=((unsigned(bits)>>23)&127u)<<tuning::crystals;
        for(unsigned i=0;i<4;++i) {
            const unsigned value=(splash>>(8*i))&255;
            v.tuningValues.strength[tuning::splashSize+i]=value<=100?value:50;
            unsigned n=unsigned(bits>>(32+8*i))&255;
            v.level[i]=n<=100?n:50;
        }
        return v;
    }
};

// Independent atomic words for the scene and new jump bursts. No config writes on preview or
// cancel, and a game exit cannot leave a preview in the next session.
class VisualPreview {
    HANDLE mapping{};
    volatile LONG64* data{};
public:
    VisualPreview()=default;
    VisualPreview(const VisualPreview&)=delete;
    VisualPreview& operator=(const VisualPreview&)=delete;
    void open(DWORD pid) {
        if(mapping || !pid) return;
        wchar_t name[80];
        swprintf_s(name,L"Local\\em2dx_options_v2_%lu",pid);
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,16,name);
        if(mapping) data=static_cast<LONG64*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,16));
    }
    uint64_t read() const {return data?uint64_t(InterlockedCompareExchange64(data,0,0)):0;}
    unsigned readSplash() const {return data?unsigned(InterlockedCompareExchange64(data+1,0,0)):0;}
    void publish(uint64_t bits,unsigned splash) {
        if(!data) return;
        if(bits) InterlockedExchange64(data+1,splash);
        InterlockedExchange64(data,LONG64(bits));
    }
    ~VisualPreview() {
        if(data) UnmapViewOfFile(const_cast<LONG64*>(data));
        if(mapping) CloseHandle(mapping);
    }
};

// One transaction spans all categories. The only way to commit edits is
// Apply. Even closing a movie mid-preview leaves the starting file intact.
struct VisualMenu {
    static constexpr unsigned categories=6;
    static constexpr unsigned openCategories=8;
    static constexpr unsigned gamePage=7, effectsPage=8, openGame=10, openEffects=15;
    GameOptions fallback;
    VisualOptions saved, pending;
    DisplayOptions display;
    unsigned page{};
    bool failed{},resetDisplay{};
    unsigned reviewFrom{};
    bool allowLens=false,allowRemarks=false,allowVoices=false,allowQuakes=false,allowSticks=false,allowVibration=false;
    static constexpr unsigned controls=16,firstPad=17,lastPad=firstPad+StickProfile::slots-1;
    static constexpr const char* pads[]={"Controller 1","Controller 2","Controller 3","Controller 4"};
    // Commands 23 and 24 open multiplayer from the outer options movie.
    static constexpr unsigned moveResponse=25,triggerPage=26;
    static constexpr unsigned face=27,directions=28,cycleDevice=29,firstKey=30,
                              lastKey=firstKey+ButtonLayout::count-1,onlinePage=lastKey+1,
                              privacy=onlinePage+1,vibrationPage=privacy+1,lookPage=vibrationPage+1,
                              lookX=lookPage+1,lookY=lookX+1,capPage=lookY+1,
                              preset=capPage+1,unlock=preset+1,downTen=unlock+1,upTen=downTen+1,
                              downOne=upTen+1,upOne=downOne+1,
                              texturePage=upOne+1,strengths=texturePage+1,pickups=68,voices=69,more=70,lights=71,playOptions=72,surfaceOptions=73,particleOptions=74,
                              sourcesPage=75,extrasPage=76,actionLights=77,worldLights=78,
                              lightRange=79,lightColor=80,jumpPage=81,
                              filter=82,upscale=83,cache=84,work=85,
                              ltStart=86,ltFull=87,rtStart=88,rtFull=89,
                              confirmDisplay=90,discardDisplay=91,backDisplay=92,
                              previousDisplay=93,resetChoice=94,cycleIcons=95,lastCommand=cycleIcons;
    // Remember commands because device availability can move buttons.
    std::array<unsigned,lastCommand+1> lastCommandByPage{};
    static constexpr const char* extraTitles[]={"World & Gameplay","Lights & Ink","Gameplay","Surface Effects",
        "Particle Effects","Light Sources","Ink & Extras","Action Lights","Scene Lights","Light Range","Light Color","Jump Splashes"};
    static_assert(jumpPage-more+1==std::size(extraTitles));
    unsigned optionBase() const {return page>=actionLights?(page-actionLights)*4:(page-playOptions)*5;}
    unsigned lookPad{};
    unsigned device{},selected=ButtonLayout::count;
    bool onButtons() const {return page==face || page==directions;}
    bool onPad() const { return page>=firstPad && page<=lastPad; }
    VisualPreview preview;

    static constexpr unsigned lensPage=strengths+1, firstLens=lensPage+1;
    static constexpr unsigned allyPage=firstLens+fov::Count, powerButton=allyPage+1, slowButton=allyPage+2;
    static constexpr unsigned displayPage=slowButton+1,firstDisplay=displayPage+1;
    static_assert(firstDisplay+6<=pickups);
    unsigned activeRemarks() const {return page?pending.remarkMask:saved.remarkMask;}
    unsigned activeVoices() const {return page?pending.voiceMask:saved.voiceMask;}
    unsigned activeQuakes() const { return page?pending.quakeMask:saved.quakeMask; }
    void changePage(unsigned command,const wchar_t* config) {
        if(!page) lastCommandByPage.fill(0);
        if(page && page<lastCommandByPage.size()) lastCommandByPage[page]=command;
        failed=false;
        if(onButtons() && command>=firstKey && command<=lastKey) {
            const auto key=command-firstKey;
            if(selected==ButtonLayout::count) selected=key;
            else {
                pending.buttons[device].swapKeys(page-face,selected,key);
                selected=ButtonLayout::count;
            }
            return;
        }
        selected=ButtonLayout::count;
        auto apply=[&]{
            failed=!display.commit([&]{
                return pending.save(config,saved,display.changed()?
                    display.receipt(display.saved,display.pending):std::wstring{});
            });
            if(!failed) { saved=VisualOptions::read(config,fallback); page=reviewFrom=0; }
        };
        if(command==0) { page=reviewFrom=0; resetDisplay=false; }
        else if(reviewFrom) {
            // A repeat of Apply must never count as an explicit confirmation.
            if(command==confirmDisplay) apply();
            else if(command==backDisplay) { page=reviewFrom; reviewFrom=0; }
            else if(command==discardDisplay) { display.pending=display.saved; reviewFrom=0; }
            else if(command>=firstDisplay && command<firstDisplay+6) {
                display.cycle(command-firstDisplay);
                reviewFrom=0;
            }
        } else if(resetDisplay) {
            if(command==previousDisplay) display.pending=display.previous;
            else if(command==6) display.defaults();
            else if(command!=backDisplay) return;
            resetDisplay=false;
        } else if(page==displayPage && command==resetChoice && display.hasPrevious) resetDisplay=true;
        else if(page==4 && command==displayPage && display.available) page=displayPage;
        else if(page==displayPage && command>=firstDisplay && command<firstDisplay+6)
            display.cycle(command-firstDisplay);
        else if(page==playOptions && command==allyPage) page=allyPage;
        else if(page==allyPage && command==powerButton)
            pending.tuningValues.allyPower=GameOptions::cycle(pending.tuningValues.allyPower,tuning::powerSteps);
        else if(page==allyPage && command==slowButton)
            pending.tuningValues.allySlow=GameOptions::cycle(pending.tuningValues.allySlow,tuning::slowSteps);
        else if(page==5 && allowRemarks && command==pickups) page=pickups;
        else if(page==5 && allowVoices && command==voices) page=voices;
        else if(page && command>=more && command<=jumpPage) page=command;
        else if(allowSticks && page==controls && (command==face || command==directions)) page=command;
        else if(page==controls && allowVibration && command==vibrationPage) page=vibrationPage;
        else if(onButtons() && command==cycleDevice) device=(device+1)%StickProfile::slots;
        else if(page && allowSticks && command>=controls && command<=lastPad) page=command;
        else if(page==lookPage && command==cycleIcons)
            pending.icons[lookPad]=(pending.icons[lookPad]+1)%glyph::Count;
        else if(onPad() && (command==lookPage || command==triggerPage)) {
            lookPad=page-firstPad;
            page=command;
        } else if(page==triggerPage && command>=ltStart && command<=rtFull) {
            auto& t=pending.sticks[lookPad].triggers;
            (command<=ltFull?t.left:t.right).cycle(command==ltFull || command==rtFull);
        } else if(page==lookPage && (command==lookX || command==lookY || command==moveResponse)) {
            auto& profile=pending.sticks[lookPad];
            auto& value=command==moveResponse?profile.moveGain:command==lookX?profile.lookGain:profile.lookGainY;
            value=GameOptions::cycle(value,StickProfile::gains);
        }
        else if(onPad() && (command==21 || command==22)) {
            auto& p=pending.sticks[page-firstPad];
            if(command==21) p.moveZone=GameOptions::cycle(p.moveZone,StickProfile::zones);
            if(command==22) p.lookZone=GameOptions::cycle(p.lookZone,StickProfile::zones);
        }
        else if(command==openEffects || command==openGame || command==openCategories || command<=4 || (command==7 && allowQuakes)) {
            if(!page) {pending=saved=VisualOptions::read(config,fallback); display.open(config);}
            page=command==openEffects?effectsPage:command==openCategories?categories:command==openGame?gamePage:command==7?5:command;
        } else if(page==4 && allowLens && command==lensPage) {
            page=lensPage;
        } else if(page==lensPage && command>=firstLens && command<firstLens+fov::Count) {
            auto& degrees=pending.angles[command-firstLens];
            degrees=GameOptions::cycle(degrees,fov::stops);
        } else if(page==4 && command==texturePage) {
            page=texturePage;
        } else if(page==texturePage && command>=filter && command<=work) {
            auto& t=pending.textures;
            if(command==filter) pending.anisotropy=GameOptions::cycle(pending.anisotropy,VisualOptions::filters);
            if(command==upscale) t.mode=GameOptions::cycle(t.mode,t.modes);
            if(command==cache && t.mode) t.cacheMiB=GameOptions::cycle(t.cacheMiB,t.caches);
            if(command==work && t.mode) t.workKi=GameOptions::cycle(t.workKi,t.rates);
        } else if(page==4 && command==strengths) {
            page=strengths;
        } else if(page==gamePage && command==onlinePage) {
            page=onlinePage;
        } else if(page==onlinePage && command==privacy) {
            pending.online.inviteOnly=!pending.online.inviteOnly;
        } else if(page==onlinePage && command==12) {
            constexpr unsigned rates[]={30,45,60,90,120};
            pending.game.syncHz=GameOptions::cycle(pending.game.syncHz,rates);
        } else if(page==onlinePage && command==13) {
            auto& secs=pending.online.retrySeconds;
            secs=GameOptions::cycle(secs,net::Recovery::budgets);
        } else if(page==onlinePage && command==14) {
            pending.online.joinCamera=!pending.online.joinCamera;
        } else if(page==gamePage && command==capPage) {
            page=capPage;
        } else if(page==capPage && command>=preset && command<=upOne) {
            constexpr unsigned limits[]={30,40,45,60,72,75,90,100,120,144,165,180,240,360};
            auto& fps=pending.game.fps;
            if(command==preset) fps=GameOptions::cycle(fps,limits);
            else if(command==unlock) fps=0;
            else {
                constexpr int steps[]={-10,10,-1,1};
                int target=int(fps?fps:60)+steps[command-downTen];
                fps=unsigned(target<15?15:target>1000?1000:target);
            }
        } else if(page==gamePage && (command==13 || command==14)) {
            auto& g=pending.game;
            if(command==13) g.horizontal=!g.horizontal;
            if(command==14) g.vsync=!g.vsync;
        } else if(page && command==5) {
            if(display.changed()) { reviewFrom=page; page=displayPage; }
            else apply();
        } else if(page && page!=categories && page!=controls && command==6) {
            if(page>=actionLights) {
                for(unsigned i=0;i<4;++i) pending.tuningValues.strength[optionBase()+i]=50;
            } else if(page==allyPage) {
                pending.tuningValues.allyPower=pending.tuningValues.allySlow=100;
                pending.tuningValues.mask|=1u<<tuning::allyPaint;
            } else if(page==playOptions) pending.tuningValues.mask|=30u;
            else if(page>=playOptions) pending.tuningValues.mask|=31u<<optionBase();
            else if(page==more || page==lights) return;
            else if(onButtons()) pending.buttons[device].bank[page-face]=0;
            else if(page==displayPage) display.defaults();
            else if(page==texturePage) {pending.textures={};pending.anisotropy=16;}
            else if(page==lensPage) pending.angles={};
            else if(page==capPage) pending.game.fps=0;
            else if(page==vibrationPage) pending.vibration.fill(100);
            else if(page==triggerPage) pending.sticks[lookPad].triggers={};
            else if(page==lookPage) {
                pending.icons[lookPad]=0;
                auto& p=pending.sticks[lookPad];
                p.moveGain=p.lookGain=p.lookGainY=100;
            }
            else if(onPad()) {pending.sticks[page-firstPad]={};pending.icons[page-firstPad]=0;}
            else if(page==effectsPage) pending.worldMask=31;
            else if(page==gamePage) {
                const auto hz=pending.game.syncHz;
                pending.game={};
                pending.game.syncHz=hz;
            } else if(page==onlinePage) {
                pending.online={};
                pending.game.syncHz=GameOptions{}.syncHz;
            }
            else if(page==pickups) pending.remarkMask=remarks::all;
            else if(page==voices) pending.voiceMask=reaction::all;
            else if(page==5) pending.quakeMask=15;
            else if(page==strengths) {for(auto& n:pending.level) n=50;}
            else {
                for(const auto& item:pages[page-1].items)
                    if(item.label) pending.mask|=1u<<item.bit;
            }
        }
        preview.publish(page?pending.pack():0,pending.packSplash());
    }
    bool edit(unsigned id,unsigned n) {
        if(!page || page==categories || page==controls || onButtons() || n>100) return false;
        if(page==texturePage || page==displayPage || page==lookPage || page==capPage || page==more || page==lights) return false;
        if(page==triggerPage) {
            if(id!=100 || n>1) return false;
            pending.sticks[lookPad].triggers.swap=n!=0;
        } else if(page>=actionLights) {
            if(id<110 || id>113) return false;
            pending.tuningValues.strength[optionBase()+id-110]=n;
        } else if(page>=playOptions || page==allyPage) {
            if(id<100 || id>104 || n>1 || (page==playOptions && id==100) || (page==allyPage && id!=100)) return false;
            auto& mask=pending.tuningValues.mask;
            const unsigned bit=page==allyPage?unsigned(tuning::allyPaint):optionBase()+id-100;
            mask=(mask&~(1u<<bit))|(n<<bit);
        } else if(onPad()) {
            if(n>1 || (id!=100 && id!=101)) return false;
            auto& p=pending.sticks[page-firstPad];
            (id==100?p.flipX:p.flipY)=n!=0;
        } else if(page==strengths) {
            if(id<110 || id>113) return false;
            pending.level[id-110]=n;
        } else if(page==vibrationPage) {
            if(id<110 || id>113) return false;
            pending.vibration[id-110]=n;
        } else if(page==onlinePage) {
            if(n>1 || (id!=100 && id!=101)) return false;
            (id==100?pending.online.autoInvite:pending.online.stats)=n!=0;
        } else if(page==gamePage) {
            if(n>1 || (id!=100 && id!=101)) return false;
            (id==100?pending.game.originals:pending.game.ink)=n!=0;
        } else if(id>=100 && id<105) {
            const auto& item=(page==pickups?remarkPage:page==voices?voicePage:page==effectsPage?worldPage:pages[page-1]).items[id-100];
            if(!item.label || n>1) return false;
            auto& field=page==pickups?pending.remarkMask:page==voices?pending.voiceMask:page==effectsPage?pending.worldMask:page==5?pending.quakeMask:pending.mask;
            field=(field&~(1u<<item.bit))|(n<<item.bit);
        } else return false;
        preview.publish(pending.pack(),pending.packSplash());
        return true;
    }
    template<class Sink>
    void populate(Sink& sink) const {
        sink.number("pg",page);
        if(!page) {sink.string("em2dx","em2dx");return;}
        const bool home=page==categories;
        const bool game=page==gamePage, online=page==onlinePage, cap=page==capPage;
        const bool input=page==controls, motors=page==vibrationPage, look=page==lookPage, triggers=page==triggerPage;
        const auto* pad=onPad()?&pending.sticks[page-firstPad]:nullptr;
        const auto* current=page==pickups?&remarkPage:page==voices?&voicePage:page>=more || page==texturePage || page==displayPage || page==allyPage || page==lensPage || page==strengths || cap || look || triggers || home || game || online || pad || input || motors || onButtons()?nullptr:page==effectsPage?&worldPage:&pages[page-1];
        char limit[32]="FPS  Unlocked";
        if(pending.game.fps) sprintf_s(limit,"FPS  %u",pending.game.fps);
        auto padStyle=[&](unsigned index){return glyph::resolve(index,pending.icons[index]);};
        char iconTitle[32]{};
        if (look) sprintf_s(iconTitle,"Sticks & Icons   %u",lookPad+1);
        auto title=page==texturePage?"Textures (restart)":page==displayPage?"Display (restart)":page==allyPage?"Ally Paint (offline)":page==lensPage?"Field of View":page>=more?extraTitles[page-more]:page==strengths?"Effect Strengths":cap?limit:look?iconTitle:triggers?"Triggers":motors?"Vibration":home?"em2dx":online?"Online Co-op":game?"Game & Video":input?"Input & Access":
            onButtons()?(selected==ButtonLayout::count?"Swap two buttons":"Select second button"):
            pad?pads[page-firstPad]:current->name;
        sink.string("heading",failed?"Save Failed":reviewFrom?"Save for next launch?":resetDisplay?"Reset Display":title);
        sink.string("back",home?"Cancel":"Back");
        sink.number("returnTo",reviewFrom || resetDisplay?backDisplay:page==allyPage?playOptions:(page==pickups || page==voices)?7:home?0:page>=actionLights?lights:page>more || page==effectsPage?more:(page==strengths || page==texturePage || page==lensPage || page==displayPage)?4:(look || triggers)?firstPad+lookPad:online || cap?openGame:motors || pad || onButtons() || (page==5 && allowSticks)?controls:openCategories);
        // ItemMatrix rows are popped from the AVM1 stack in reverse order.
        // Keep the focus map and visibility in one place for both movies.
        struct Row { unsigned left,right; };
        Row rows[8]{};
        unsigned ids[17]{};
        unsigned count=0;
        auto row=[&](unsigned left,unsigned right) { rows[count++]={left,right}; };
        auto widget=[&](unsigned index,const char* label,unsigned id,bool visible,unsigned value){
            char key[12]{};
            if(index<17) ids[index]=visible?id:0;
            sprintf_s(key,"v%u",index);
            sink.boolean(key,visible);
            key[0]='i';sink.number(key,id);
            key[0]='l';sink.string(key,label?label:"");
            key[0]='d';
            if(index<5) sink.boolean(key,value!=0);
            else if(index<9) sink.number(key,value);
        };
        for(unsigned i=0;i<5;++i) {
            if(page==allyPage || (page>=playOptions && page<actionLights)) {
                const unsigned first=page==playOptions?1:0;
                if((page==allyPage && i>0) || i+first>=5) {
                    widget(i,"",0,false,0);
                    continue;
                }
                unsigned k=page==allyPage?unsigned(tuning::allyPaint):optionBase()+first+i;
                widget(i,tuning::switches[k].label,100+first+i,true,(pending.tuningValues.mask>>k)&1);
                row(i,i);
                continue;
            }
            if(triggers) {
                char swap[32]{};
                const auto family=padStyle(lookPad);
                sprintf_s(swap,"Swap %s and %s",glyph::label(family,glyph::LT),glyph::label(family,glyph::RT));
                widget(i,swap,100,i==0,pending.sticks[lookPad].triggers.swap);
                if(!i) row(i,i);
                continue;
            }
            if(pad) {
                widget(i,i?"Flip Right Stick Y":"Flip Right Stick X",100+i,i<2,i?pad->flipY:pad->flipX);
                if(i<2) row(i,i);
                continue;
            }
            if(online) {
                widget(i,i?"Network Stats on Pause":"Auto Open Steam Invites",100+i,i<2,
                       i?pending.online.stats:pending.online.autoInvite);
                if(i<2) row(i,i);
                continue;
            }
            if(game) {
                widget(i,i==0?"Original Gremlin Names":"Ink Drips",100+i,i<2,
                       i==0?pending.game.originals:pending.game.ink);
                if(i<2) row(i,i);
                continue;
            }
            const auto item=!current?Switch{}:current->items[i];
            const unsigned state=page==pickups?pending.remarkMask:page==voices?pending.voiceMask:page==effectsPage?pending.worldMask:page==5?pending.quakeMask:pending.mask;
            widget(i,item.label,100+i,item.label!=nullptr,(state>>item.bit)&1);
            if(item.label) row(i,i);
        }
        constexpr const char* motorLabels[]={"Controller 1  ","Controller 2  ","Controller 3  ","Controller 4  "};
        for(unsigned i=0;i<4;++i)
            if(page>=actionLights) {
                unsigned k=optionBase()+i;
                widget(5+i,tuning::levels[k].label,110+i,true,pending.tuningValues.strength[k]);
            } else widget(5+i,motors?motorLabels[i]:strengthNames[i],110+i,motors || page==strengths,
                   motors?pending.vibration[i]:pending.level[i]);
        if(page>=actionLights || motors || page==strengths) { row(5,6); row(7,8); }
        if(page==more) {
            constexpr unsigned slots[]={15,16,9,10,11,12,13,14};
            constexpr unsigned commands[]={openEffects,playOptions,surfaceOptions,particleOptions,sourcesPage,extrasPage,lights,5};
            for(unsigned i=0;i<8;++i) {
                unsigned c=commands[i];
                widget(slots[i],c==5?"Apply":c==openEffects?worldPage.name:extraTitles[c-more],c,true,0);
                if(i%2) row(slots[i-1],slots[i]);
            }
        } else if(page==lights) {
            for(unsigned i=0;i<4;++i) widget(9+i,extraTitles[actionLights+i-more],actionLights+i,true,0);
            widget(15,"",0,false,0);
            widget(16,"",0,false,0);
            widget(13,extraTitles[jumpPage-more],jumpPage,true,0);
            widget(14,"Apply",5,true,0);
            row(9,10);row(11,12);row(13,14);
        } else if(resetDisplay) {
            widget(9,"Previous",previousDisplay,true,0);
            widget(10,"Defaults",6,true,0);
            for(unsigned i=11;i<=16;++i) widget(i,"",0,false,0);
            row(9,10);
        } else if(page==displayPage) {
            const auto& d=display.pending;
            using D=DisplayOptions;
            constexpr const char* modes[]={"Windowed","Fullscreen","Borderless"};
            constexpr const char* quality[]={"Off","Low","Medium","High"};
            const bool fixed=d[D::mode]==2;
            const auto size=fixed?display.selected().desktop:display.size();
            char output[32]{},resolution[32]{},shadows[32]{},contact[32]{};
            if(display.selected().index==d[D::adapter]) sprintf_s(output,"Display  %u",display.selected().index+1);
            else strcpy_s(output,"Select Display");
            sprintf_s(resolution,fixed?"Desktop  %ux%u":"%u x %u",size.w,size.h);
            sprintf_s(shadows,"Dynamic  %s",quality[d[D::dynamic]]);
            sprintf_s(contact,"Ground  %s",quality[d[D::ground]]);
            widget(15,modes[d[D::mode]],firstDisplay,true,0);
            widget(16,output,firstDisplay+1,true,0);
            widget(9,resolution,firstDisplay+2,true,0);
            widget(10,d[D::aa]?"Game AA On":"Game AA Off",firstDisplay+3,true,0);
            widget(11,shadows,firstDisplay+4,true,0);
            widget(12,contact,firstDisplay+5,true,0);
            widget(13,reviewFrom?"Save":"Apply",reviewFrom?confirmDisplay:5,true,0);
            if(reviewFrom) widget(14,"Revert",discardDisplay,true,0);
            else if(display.hasPrevious) widget(14,"Reset...",resetChoice,true,0);
            else widget(14,"Defaults",6,true,0);
            const bool single=display.outputs.size()==1 && display.selected().index==d[D::adapter];
            row(15,single?15:16);row(fixed?10:9,10);row(11,12);row(13,14);
        } else if(cap) {
            widget(15,"Next Preset",preset,true,0);
            widget(16,"Unlocked",unlock,true,0);
            widget(9,"-10 FPS",downTen,true,0);
            widget(10,"+10 FPS",upTen,true,0);
            widget(11,"-1 FPS",downOne,true,0);
            widget(12,"+1 FPS",upOne,true,0);
            widget(13,"Apply",5,true,0);
            widget(14,"Defaults",6,true,0);
            row(15,16);row(9,10);row(11,12);row(13,14);
        } else if(onButtons()) {
            const unsigned group=page-face;
            const auto& map=pending.buttons[device];
            const auto& names=ButtonLayout::names[group];
            constexpr unsigned slots[]={15,16,9,10,11,12};
            for(unsigned k=0;k<ButtonLayout::count;++k) {
                char caption[32]{};
                auto name=[&](unsigned key) {
                    const auto family=padStyle(device);
                    if (!group) return glyph::label(family,glyph::Button(key));
                    if (key<4 || family==glyph::Xbox || family==glyph::Numbers) return names[key];
                    return glyph::label(family,key==4?glyph::L3:glyph::R3);
                };
                sprintf_s(caption,"%s%s sends %s",selected==k?"* ":"",name(k),name(map.output(group,k)));
                widget(slots[k],caption,firstKey+k,true,0);
            }
            widget(13,pads[device],cycleDevice,true,0);
            widget(14,"Defaults",6,true,0);
            row(15,16);row(9,10);row(11,12);row(13,14);
        } else {
            widget(15,input?"Face & Bumpers":"Game & Video",input?face:openGame,home || input,0);
            widget(16,input?"D-pad & Clicks":"World & Gameplay",input?directions:more,home || input,0);
            if(home || input) row(15,16);
            if(input) {
                for(unsigned i=0;i<4;++i) widget(9+i,pads[i],firstPad+i,true,0);
                row(9,10);row(11,12);
            } else if(pad || look || triggers) {
                auto selector=[&](unsigned index,const char* caption,unsigned command,unsigned value) {
                    char label[32]{};
                    sprintf_s(label,"%s  %u%%",caption,value);
                    widget(index,label,command,true,0);
                };
                if(triggers) {
                    const auto& t=pending.sticks[lookPad].triggers;
                    auto family=padStyle(lookPad);
                    for(unsigned k=0;k<4;k++) {
                        char text[24]{};
                        sprintf_s(text,"%s %s",glyph::label(family,k<2?glyph::LT:glyph::RT),k%2?"Full":"Start");
                        auto& range=k<2?t.left:t.right;
                        selector(9+k,text,ltStart+k,k%2?range.full:range.start);
                    }
                    row(9,10);row(11,12);
                } else if(look) {
                    const auto& p=pending.sticks[lookPad];
                    char icons[32]{};
                    if (!pending.icons[lookPad] && glyph::detected[lookPad].load())
                        sprintf_s(icons,"Auto  (%s)",glyph::names[padStyle(lookPad)]);
                    else sprintf_s(icons,"Icons  %s",glyph::names[pending.icons[lookPad]]);
                    widget(9,icons,cycleIcons,true,0);
                    selector(10,"Move",moveResponse,p.moveGain);
                    selector(11,"Look X",lookX,p.lookGain);
                    selector(12,"Look Y",lookY,p.lookGainY);
                    row(9,10);row(11,12);
                } else {
                    selector(9,"L Dead Zone",21,pad->moveZone);
                    selector(10,"R Dead Zone",22,pad->lookZone);
                    widget(11,"Triggers",triggerPage,true,0);
                    widget(12,"Sticks & Icons",lookPage,true,0);
                    row(9,10);row(11,12);
                }
            } else if(page==4) {
                widget(9,"Textures",texturePage,true,0);
                widget(10,"Effect Strengths",strengths,true,0);
                widget(11,"Field of View",lensPage,allowLens,0);
                widget(12,"Display",displayPage,display.available,0);
                row(9,10);
                if(allowLens || display.available) row(allowLens?11:12,display.available?12:11);
            } else if(page==texturePage) {
                const auto& t=pending.textures;
                const char* modes[]={"Upscale Off","Upscale Actors","Upscale Scenery","Upscale Both"};
                char af[32]="Trilinear",memory[32]{},speed[32]{};
                if(pending.anisotropy!=1) sprintf_s(af,"%ux AF",pending.anisotropy);
                sprintf_s(memory,"Cache  %u MB",t.cacheMiB);
                sprintf_s(speed,"Stream  %s",t.workKi==256?"Low":t.workKi==512?"Medium":t.workKi==1024?"High":"Max");
                widget(9,af,filter,true,0);
                widget(10,modes[t.mode],upscale,true,0);
                widget(11,memory,cache,t.mode!=0,0);
                widget(12,speed,work,t.mode!=0,0);
                row(9,10);
                if(t.mode) row(11,12);
            } else if(page==lensPage) {
                for(unsigned i=0;i<fov::Count;++i) {
                    char lens[32]{};
                    if(pending.angles[i]) sprintf_s(lens,"%s  +%u deg",fov::labels[i],pending.angles[i]);
                    else sprintf_s(lens,"%s  Default",fov::labels[i]);
                    widget(9+i,lens,firstLens+i,true,0);
                }
                row(9,10);row(11,12);
            } else if(online) {
                char rate[32]{};
                sprintf_s(rate,"Sync  %u Hz",pending.game.syncHz);
                widget(9,pending.online.inviteOnly?"Invite Only":"Friends Only",privacy,true,0);
                widget(10,rate,12,true,0);
                char retry[32]{};
                sprintf_s(retry,"Retry  %u s",pending.online.retrySeconds);
                widget(11,retry,13,true,0);
                widget(12,pending.online.joinCamera?"Join Camera On":"Join Camera Off",14,true,0);
                row(9,10);row(11,12);
            } else if(game) {
                const auto& g=pending.game;
                widget(9,limit,capPage,true,0);
                widget(10,"Online Co-op",onlinePage,true,0);
                widget(11,g.horizontal?"Top/Bottom (restart)":"Side by Side (restart)",13,true,0);
                widget(12,g.vsync?"V-Sync On (restart)":"V-Sync Off (restart)",14,true,0);
                row(9,10);row(11,12);
            } else for(unsigned i=0;i<4;++i)
                widget(9+i,pages[i].name,i+1,home,0);
            if(page==playOptions) {
                widget(11,"Ally Paint",allyPage,true,0);
                row(11,11);
            } else if(page==allyPage) {
                char power[32]{},slow[32]{};
                sprintf_s(power,"Paint Power  %u%%",pending.tuningValues.allyPower);
                sprintf_s(slow,"Added Slow  %u%%",pending.tuningValues.allySlow);
                widget(9,power,powerButton,true,0);
                widget(10,slow,slowButton,true,0);
                row(9,10);
            }
            if(page==5 && (allowVoices || allowRemarks)) {
                widget(11,voicePage.name,voices,allowVoices,0);
                widget(12,remarkPage.name,pickups,allowRemarks,0);
                row(allowVoices?11:12,allowRemarks?12:11);
            }
            if(home || input) {
                const bool hub=home && allowSticks;
                widget(13,hub?"Input & Access":pages[4].name,hub?controls:7,hub || allowQuakes,0);
                if(input && allowVibration) widget(14,"Vibration",vibrationPage,true,0);
                else widget(14,"Apply",5,true,0);
                if(home) {row(9,10); row(11,12);}
                row(hub || allowQuakes?13:14,14);
            } else {
                widget(13,"Apply",5,true,0);
                widget(14,"Defaults",6,true,0);
                row(13,14);
            }
        }
        const auto selectedCommand=page<lastCommandByPage.size()?lastCommandByPage[page]:0;
        unsigned focus=0;
        if(selectedCommand) for(unsigned i=0;i<count;++i) {
            if(ids[rows[i].left]==selectedCommand) {focus=i*2;break;}
            if(ids[rows[i].right]==selectedCommand) {focus=i*2+1;break;}
        }
        sink.number("focus",focus);
        sink.number("rows",count);
        for(unsigned i=0;i<count;++i) {
            char key[12]{};
            sprintf_s(key,"a%u",i);
            sink.number(key,rows[count-1-i].left);
            key[0]='b';
            sink.number(key,rows[count-1-i].right);
        }
    }
};
}
