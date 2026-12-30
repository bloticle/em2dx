#pragma once
#include <array>
#include <atomic>
#include <string_view>

namespace em2dx::tuning {
// Additional game-side options, separate from the packed renderer ABI.
enum Switch : unsigned {
    allyPaint, newGameTV, arcadeMenu, pinBoard, pinAlerts,
    pools, glass, rideGlass, tubes, remote,
    sketches, edges, mist, spray, glints,
    crystals, carving, marquee, props, persistence,
    jumpInk, guardianInk, falls, softMist, fxaa, switchCount
};
enum Level : unsigned {
    paint, thinner, electricity, sphere, flame, pipe, lava, guardian,
    brushRange, electricRange, fixtureRange, shoreRange,
    brushColor, electricColor, fixtureColor, shoreColor,
    splashSize, splashSpread, splashLift, splashLife, levelCount
};
struct Entry { const wchar_t* key; const char* label; };
inline constexpr Entry switches[]={
    {L"FriendlyPaint","Friendly Paint (offline)"},{L"NewGameTV","New Game+ TV"},
    {L"ArcadeMenu","Arcade Cabinets"},{L"PinBoard","Pin Trader"},{L"PinAlerts","Pin Award Alerts"},
    {L"Pools","Pool Surfaces"},{L"Glass","Glass"},{L"RideGlass","Ride Glass"},
    {L"Tubes","Pipe Liquids"},{L"Beam","Electric Beam"},
    {L"Sketches","Thinned Sketches"},{L"Edges","Paint Edges"},{L"Mist","Mist & Smoke"},
    {L"Spray","Water Spray"},{L"Glints","Sparkles"},
    {L"CrystalLights","Crystal Lights"},{L"CarvingLights","Cavern Eyes"},{L"MarqueeLights","Exit Marquees"},
    {L"PropLights","Glowing Props"},{L"HoldLights","Keep Distant Lights"},
    {L"JumpInk","Jump Splashes"},{L"GuardianInk","Guardians Affect Ink"},
    {L"Falls","Rainbow Falls"},{L"SoftMist","Soft Mist"},{L"WorldFXAA","World FXAA"}
};
inline constexpr Entry levels[]={
    {L"PaintLight","Paint  "},{L"ThinnerLight","Thinner  "},{L"RemoteLight","Remote  "},{L"SphereLight","Spheres  "},
    {L"FireLight","Fire  "},{L"PipeLight","Pipes  "},{L"LavaLight","Lava  "},{L"PoolLight","Guardians  "},
    {L"BrushRange","Brush  "},{L"RemoteRange","Remote  "},{L"FixtureRange","Fixtures  "},{L"ShoreRange","Shores  "},
    {L"BrushColor","Brush  "},{L"RemoteColor","Remote  "},{L"FixtureColor","Fixtures  "},{L"ShoreColor","Shores  "},
    {L"Size","Drop Size  "},{L"Spread","Spread  "},{L"Lift","Lift  "},{L"Lifetime","Lifetime  "}
};
static_assert(sizeof(switches)/sizeof(Entry)==switchCount && sizeof(levels)/sizeof(Entry)==levelCount);
constexpr const wchar_t* section(unsigned i) { return i>=splashSize?L"JumpSplash":L"LightStrength"; }
constexpr unsigned defaults=(1u<<switchCount)-1;
inline constexpr unsigned powerSteps[]={50,75,100,125,150,175,200};
inline constexpr unsigned slowSteps[]={0,25,50,75,100,125,150,175,200};
struct Values {
    unsigned allyPower=100,allySlow=100;
    unsigned mask=defaults;
    std::array<unsigned,levelCount> strength{};
    Values() {strength.fill(50);}
    bool operator==(const Values&) const =default;
};
inline std::atomic<unsigned> live{defaults};
inline std::atomic<int> adjustment[levelCount]{};
inline std::atomic<bool> online{};
struct AllyScale { float power=1, slow=1; };
inline std::atomic<unsigned> allySettings{100u|(100u<<8)};
inline AllyScale allyScale() {
    if(online.load(std::memory_order_relaxed)) return {};
    const unsigned n=allySettings.load(std::memory_order_relaxed);
    return {float(n&255)/100.f,float(n>>8)/100.f};
}
inline void publish(const Values& saved,const Values& preview) {
    // Gameplay must never change just because a player is previewing a menu.
    allySettings.store(saved.allyPower|(saved.allySlow<<8),std::memory_order_relaxed);
    live.store((saved.mask&31u)|(preview.mask&~31u),std::memory_order_relaxed);
    for(unsigned i=0;i<levelCount;++i)
        adjustment[i].store(int(preview.strength[i])-50,std::memory_order_relaxed);
}
inline bool enabled(Switch flag) {return (live.load(std::memory_order_relaxed)&(1u<<flag))!=0;}
inline float gain(Level i) {return float(50+adjustment[i].load(std::memory_order_relaxed))*.02f;}
inline void tint(float* rgb,Level setting) {
    const float sat=gain(setting);
    if(sat==1.f) return;
    const float y=rgb[0]*.2126f+rgb[1]*.7152f+rgb[2]*.0722f;
    for(unsigned j=0;j<3;++j) {
        const float v=y+(rgb[j]-y)*sat;
        rgb[j]=v<0?0:v>1?1:v;
    }
}
inline bool usePaint() {return enabled(allyPaint) || online.load(std::memory_order_relaxed);}
inline const char* select(const char* name,const char* fallback) {
    if(name==fallback || live.load(std::memory_order_relaxed)==defaults) return name;
    std::string_view s(name);
    if(s.starts_with("worldPool")) return enabled(pools)?name:fallback;
    if(s.starts_with("worldGlass")) return enabled(glass)?name:fallback;
    if(s=="worldRideGlass") return enabled(rideGlass)?name:fallback;
    if(s=="worldTube") return enabled(tubes)?name:fallback;
    if(s=="worldRemote") return enabled(remote)?name:fallback;
    if(s=="worldSketch" || s=="worldOutline") return enabled(sketches)?name:fallback;
    if(s=="worldPaintEdge") return enabled(edges)?name:fallback;
    if(s=="worldFxaa") return enabled(fxaa)?name:fallback;
    if(s=="worldCloudSoft") return enabled(softMist)?name:fallback;
    if(s.starts_with("worldCloud")) return enabled(mist)?name:fallback;
    if(s=="worldSpray") return enabled(spray)?name:fallback;
    if(s.starts_with("worldGlitter")) return enabled(glints)?name:fallback;
    return name;
}
}
