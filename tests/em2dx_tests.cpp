#include "../src/fixes/retail_shaders.hpp"
#include "../src/fixes/mesh_binding.hpp"
#include "../src/fixes/vertex_cache.hpp"
#include "../src/fixes/static_basis.hpp"
#include "../src/render64/layer_frame.hpp"
#include "../src/render64/field_casters.hpp"
#include "core/config_override.hpp"
#include "core/dct_reader.hpp"
#include "core/delta_vfs.hpp"
#include "core/mod_manifest.hpp"
#include "core/pak_reader.hpp"
#include "core/save_sidecar.hpp"
#include "core/settings.hpp"
#include "costumes/costume_registry.hpp"
#include "editor/editor_model.hpp"
#include "fixes/gremlin_names.hpp"
#include "fixes/blotling_hits.hpp"
#include "core/tuning.hpp"
#include "fixes/igc_guard.hpp"
#include "fixes/ngp_tv_hook.hpp"
#include "net/net_session.hpp"
#include "render64/shm_transport.hpp"
#include "render64/sketch_history.hpp"
#include "timing/frame_timing.hpp"
#include <cmath>
#include <cstdio>
#include <iostream>
#include <fcntl.h>
#include <io.h>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>

namespace {

int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        ++g_failed;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_field_casters() {
    em2dx::render64::FieldCasters cache;
    std::array<float,8> centers{};
    float world[16]={};
    unsigned resident=0;
    auto frame=[&](unsigned mask,unsigned sequence,float y,bool reverse,
                   unsigned expectedFixed,unsigned expectedLive,bool invalidate) {
        unsigned clears=0,stored=0,live=0;
        bool fixed=false;
        for (unsigned i=0;i<4;++i) {
            const unsigned j=reverse?3-i:i;
            if (!(mask&(1u<<j))) continue;
            world[13]=j==2?y:0;
            cache.add(j,7,j==1?sequence:1,6*j,6,-int(j),world);
        }
        cache.rasterize(centers,[&] { resident=0; ++clears; },
            [&](bool toCache){fixed=toCache;},[&](unsigned j) {
                if (fixed) { stored|=1u<<j; resident|=1u<<j; }
                else live|=1u<<j;
            });
        CHECK(clears==unsigned(invalidate));
        CHECK(stored==expectedFixed);
        CHECK(live==expectedLive);
        CHECK((live|resident)==mask);
        CHECK(!(live&resident));
    };
    frame(15,1,0,false,0,15,true);
    frame(15,1,0,true,15,0,true);
    frame(15,1,0,false,0,0,false); // no rasterization when only the order changes
    frame(15,2,0,true,13,2,true); // same range, new morph
    frame(15,2,1,false,11,4,true); // changed world matrix
    frame(15,2,2,false,0,4,false);
    frame(14,2,3,true,10,4,true); // remove a resident caster
    frame(15,2,4,false,0,5,false); // restored caster is visible immediately
    centers[0]=1;
    frame(15,2,5,true,11,4,true);
    centers[4]=1;
    frame(15,2,6,true,11,4,true);
    frame(0,1,0,false,0,0,true);
    frame(0,1,0,false,0,0,false);
    cache.reset(); // new arena, even if identifiers and position match
    frame(15,1,0,true,0,15,true);
}

void test_vertex_cache() {
    // Force every key into one set. A backing object may be recycled only
    // after its last cache reference drops.
    struct Fake {
        unsigned refs=1,calls=0;
        char layout='A';
        bool fail=false;
        ULONG AddRef() {return ++refs;}
        ULONG Release() {return --refs;}
        HRESULT GetFunction(void* out,UINT* n) {
            ++calls;
            if (!out) {*n=1;return S_OK;}
            if (fail) return E_FAIL;
            *static_cast<char*>(out)=layout;
            return S_OK;
        }
    };
    Fake shader[6];
    auto dev=reinterpret_cast<IDirect3DDevice9*>(&shader[4]);
    auto next=reinterpret_cast<IDirect3DDevice9*>(&shader[5]);
    em2dx::scene::VertexCache<char,1,Fake> cache;
    char value='?';
    auto decode=[](std::string_view v){return v[0];};
    for (int i=0;i<4;++i) {
        shader[i].layout=char('A'+i);
        CHECK(cache.get(dev,&shader[i],value,decode) && value=='A'+i);
        CHECK(shader[i].refs==2);
        CHECK(cache.get(dev,&shader[i],value,decode) && shader[i].calls==2);
    }
    shader[4].fail=true;
    CHECK(!cache.get(dev,&shader[4],value,decode));
    CHECK(shader[4].refs==1 && shader[0].refs==2);
    shader[4].fail=false;
    CHECK(cache.get(dev,&shader[4],value,decode));
    CHECK(shader[4].refs==2 && shader[0].refs==1);
    shader[0].layout='Z';
    CHECK(cache.get(dev,&shader[0],value,decode) && value=='Z');
    CHECK(shader[0].calls==4);
    CHECK(cache.get(next,&shader[5],value,decode));
    for (int i=0;i<5;++i) CHECK(shader[i].refs==1);
    cache.clear();
    CHECK(shader[5].refs==1);
    CHECK(!cache.get(dev,nullptr,value,decode));
}

void test_igc_guard() {
    em2dx::Mat4 fallback{};
    fallback.m[0] = fallback.m[5] = fallback.m[10] = fallback.m[15] = 1.0f;

    em2dx::Mat4 ok = fallback;
    CHECK(!em2dx::sanitize_bone_matrix(ok, fallback, 1, "test_ok", 0));

    em2dx::Mat4 nan_m = fallback;
    nan_m.m[12] = std::numeric_limits<float>::quiet_NaN();
    CHECK(em2dx::sanitize_bone_matrix(nan_m, fallback, 2, "test_nan", 7));
    CHECK(nan_m.m[12] == 0.0f);

    em2dx::Mat4 inf_m = fallback;
    inf_m.m[3] = std::numeric_limits<float>::infinity();
    CHECK(em2dx::sanitize_bone_matrix(inf_m, fallback, 3, "test_inf", 12));
    CHECK(inf_m.m[3] == 0.0f);

    static int released = 0;
    released = 0;
    auto rel = [](void*) { ++released; };
    auto& q = em2dx::DeferredReleaseQueue::instance();
    q.flush_all();
    int dummy = 42;
    q.enqueue(&dummy, rel, 100);
    q.flush_ready(102);
    CHECK(released == 0);
    q.flush_ready(103);
    CHECK(released == 1);
}

void test_friendly_hits() {
    using namespace em2dx::blotling;
    namespace cfg=em2dx::tuning;
    cfg::Values initial,custom;
    custom.mask=0;
    custom.allyPower=175;
    custom.allySlow=0;
    custom.strength.fill(0);
    cfg::publish(initial,custom);
    CHECK(cfg::usePaint() && cfg::gain(cfg::paint)==0);
    CHECK(cfg::allyScale().power==1 && cfg::allyScale().slow==1);
    CHECK(!strcmp(cfg::select("worldGlassBaked","classic"),"classic"));
    CHECK(!strcmp(cfg::select("worldAlphaStencilEdge","classic"),"worldAlphaStencilEdge"));
    float tint[]={1,0,0};
    cfg::tint(tint,cfg::brushColor);
    CHECK(tint[0]==tint[1] && tint[1]==tint[2]);
    cfg::publish(custom,custom);
    CHECK(!cfg::usePaint() && cfg::allyScale().power==1.75f && cfg::allyScale().slow==0);
    cfg::online=true;
    CHECK(cfg::usePaint() && cfg::allyScale().power==1 && cfg::allyScale().slow==1);
    cfg::online=false;
    cfg::publish(initial,initial);
    CHECK(cfg::gain(cfg::paint)==1 && cfg::usePaint());
    CHECK(model("characters/spatter/spatter1.nif"));
    CHECK(model("Data/Characters/Spatter/Spatter1.nif"));
    CHECK(!model("notcharacters/spatter/spatter1.nif"));
    CHECK(model("Characters\\Sweeper\\Sweeper1.NIF"));
    CHECK(!model("characters/spatter/spatterweapon.nif"));
    CHECK(!model("characters/meleeblotworx/meleeblotworx.nif"));
    // 1 is an enemy, 2 is a recruit, 3 the target. Attachments 4 and
    // 5 form a cycle, 6 owns a projectile and 7 is its child.
    unsigned links[11][2]={{},{2,0},{},{},{5,0},{4,0},{4,2},{6,0},{7,0},{0,8},{9,0}};
    auto resolve=[&](unsigned source) {
        return attacker(source,3u,[](unsigned id){return id<=3;},
            [&](unsigned id,unsigned kind){return links[id][kind];});
    };
    CHECK(resolve(0)==0 && resolve(3)==0 && resolve(4)==0);
    CHECK(resolve(1)==1 && resolve(2)==2 && resolve(6)==2 && resolve(7)==2);
    CHECK(resolve(9)==2 && resolve(10)==0);
    links[6][0]=1;
    CHECK(resolve(6)==1 && resolve(7)==1);
    links[6][0]=3;
    links[6][1]=0;
    CHECK(resolve(6)==0);
    unsigned types[]={3,thinner,physical,thinner,14};
    float values[]={0.5f,1.f,1.f,0,1.f};
    Hit h{types,values,5};
    for (unsigned a=0;a<6;++a) for (unsigned b=0;b<6;++b)
        if (a!=3 || b!=2) CHECK(!h.convert(a,b) && types[1]==0);
    CHECK(h.convert(3,2));
    CHECK(h.count==4 && types[0]==3 && types[1]==paint && types[2]==thinner && types[3]==14);
    CHECK(!h.convert(3,2));
    CHECK(values[1]==1.f && values[0]==0.5f);
    CHECK(values[2]==0 && values[3]==1.f);
    for (unsigned pos=0;pos<3;++pos) {
        unsigned mixed[]={paint,thinner,physical,slow};
        float strengths[]={0,.25f,.5f,.375f};
        strengths[pos]=2;
        Hit m{mixed,strengths,4};
        CHECK(!m.convert(hostile,hostile) && m.count==4);
        CHECK(m.convert(friendly,hostile) && m.count==2);
        CHECK(mixed[0]==paint && strengths[0]==2 && mixed[1]==slow && strengths[1]==.375f);
        CHECK(!m.convert(friendly,hostile));
    }
    types[2]=physical;
    values[2]=1;
    for(float power:{.5f,1.f,1.5f,2.f}) {
        unsigned compound[]={physical,paint,thinner,3,slow};
        float amounts[]={.5f,1.25f,1.f,.75f,.125f};
        Hit scaled{compound,amounts,5};
        CHECK(scaled.convert(friendly,hostile,power) && scaled.count==3);
        CHECK(compound[0]==paint && amounts[0]==(power>1.25f?power:1.25f));
        CHECK(compound[1]==3 && amounts[1]==.75f && compound[2]==slow && amounts[2]==.125f);
    }
    Hit plain{types+2,values+2,1};
    CHECK(plain.convert(3,2) && types[2]==1);
    CHECK(!(Hit{nullptr,values,1}.convert(3,2)));
}

void test_gremlin_names() {
    em2dx::settings().original_gremlin_names = true;
    auto identifies=[](const char* label, const char* line, const char* expected) {
        auto actual=em2dx::resolve_dialog_speaker(label,line);
        return actual && !strcmp(actual,expected);
    };
    CHECK(identifies("Blue Gremlin","Well, hello Mickey! So glad you could come by!","Gremlin Ditto"));
    CHECK(identifies("Blue Gremlin","mss_b_gremlin_003","Gremlin Ditto"));
    CHECK(identifies("blue gremlin","MSS_B_GREMLIN_003","Gremlin Ditto"));
    CHECK(identifies("Gremlin Bleu","MSS_B_Gremlin_003","Ditto le gremlin"));
    CHECK(identifies("Gremlin Blu","mss_b_gremlin_003","Gremlin Idem"));
    CHECK(identifies("Blue Gremlin","Well, hello Mickey! So glad you could come by!","Gremlin Ditto"));
    CHECK(!em2dx::resolve_dialog_speaker("Blue Gremlin","MSS_B_GREMLIN_003.extra"));
    CHECK(!em2dx::resolve_dialog_speaker("Purple Gremlin","MST_UTD_P_GREMLIN_021"));
    CHECK(identifies("Blue Gremlin","mss_b_gremlin_114","Gremlin Hyperion"));
    CHECK(identifies("Blue Gremlin","nos_blotalley_b_gremlin_010","Gremlin Ditto"));
    CHECK(identifies("Purple Gremlin","msn_p_gremlin_009","Gremlin Herman"));
    CHECK(!em2dx::resolve_dialog_speaker("Purple Gremlin","mst_utd_p_gremlin_021"));
    auto checkSequence=[](const char* seq,const char* name) {
        auto s=em2dx::resolve_dialog_speaker("Purple Gremlin","mst_utd_p_gremlin_021",seq);
        return s && !strcmp(s,name);
    };
    CHECK(checkSequence("MSN_PurpleGremlin_FirstTimesFree","Gremlin Scrumpet"));
    CHECK(checkSequence("mss_purplegremlin_shortcut_msn","Gremlin Herman"));
    CHECK(checkSequence("Sequences\\MSN_PurpleGremlin_FirstTimesFree.BSQ","Gremlin Scrumpet"));
    CHECK(checkSequence("town/MSS_PurpleGremlin_ShortCut_MSN.bsq","Gremlin Herman"));
    CHECK(!em2dx::resolve_dialog_speaker("Purple Gremlin","mst_utd_p_gremlin_021",
        "MSS_PurpleGremlin_ShortCut_MSN.bsq.extra"));
    auto fr=em2dx::resolve_dialog_speaker("Gremlin Bleu",nullptr,"MSS_Ditto_EmporiumIntro");
    CHECK(fr && !strcmp(fr,"Ditto le gremlin"));
    CHECK(!em2dx::resolve_dialog_speaker("Green Gremlin","mss_b_gremlin_003"));
    CHECK(!em2dx::resolve_dialog_speaker("Blue Gremlin",nullptr));
    CHECK(!em2dx::resolve_dialog_speaker("Blue Gremlin","unknown"));
    const char* n1 = em2dx::resolve_bsq_speaker_name("Gremlin Ditto", "Blue Gremlin");
    const char* n2 = em2dx::resolve_bsq_speaker_name("Gremlin Hyperion", "Blue Gremlin");
    const char* n3 = em2dx::resolve_bsq_speaker_name("Gremlin Scrumpet", "Purple Gremlin");
    const char* f1 = em2dx::resolve_bsq_speaker_name("Purple Gremlin", "Purple Gremlin", "MSS_PurpleGremlin_OswaldReact.bsq");
    const char* f2 = em2dx::resolve_bsq_speaker_name("Petetronic", "Blue Gremlin", "NOS_BlotAlley_Petetronic_BlotworxAttack4.bsq");
    CHECK(n1 && strcmp(n1, "Gremlin Ditto") == 0);
    CHECK(n2 && strcmp(n2, "Gremlin Hyperion") == 0);
    CHECK(n3 && strcmp(n3, "Gremlin Scrumpet") == 0);
    CHECK(f1 && strcmp(f1, "Gremlin Herman") == 0);
    CHECK(f2 && strcmp(f2, "Gremlin Ditto") == 0);
    CHECK(em2dx::resolve_bsq_speaker_name("Gremlin Gus", "Oswald") == nullptr);

    em2dx::settings().original_gremlin_names = false;
    CHECK(!em2dx::resolve_dialog_speaker("Blue Gremlin","mss_b_gremlin_003"));
    CHECK(em2dx::resolve_bsq_speaker_name("Gremlin Ditto", "Blue Gremlin") == nullptr);
    em2dx::settings().original_gremlin_names = true;
}

void test_costume_registry_infinite() {
    auto& reg = em2dx::CostumeRegistry::instance();
    reg.register_defaults();
    size_t base = reg.count();
    for (int i = 0; i < 120; ++i) {
        em2dx::CostumeEntry e;
        e.id = "mod_costume_" + std::to_string(i);
        e.display_name = "Mod Costume " + std::to_string(i);
        e.character = (i % 2 == 0) ? 0u : 1u;
        e.unlocked = true;
        CHECK(reg.register_costume(e));
    }
    CHECK(reg.count() == base + 120);
    CHECK(reg.resolve_or_default("mod_costume_50", 0) == "mod_costume_50");
    CHECK(reg.resolve_or_default("deleted_mod_costume", 0) == "default_mickey");
    CHECK(reg.resolve_or_default("deleted_mod_costume", 1) == "default_oswald");
}

void test_timing_parity() {
    // 1 second of damping at 30, 60, 120, 240 Hz must match within 0.5%.
    const float kFactor = 0.85f;
    const float expected = std::pow(kFactor, 30.0f);
    for (int hz : {30, 60, 120, 240}) {
        float v = 1.0f;
        float dt = 1.0f / static_cast<float>(hz);
        float step = em2dx::damp_factor_30hz(kFactor, dt);
        for (int f = 0; f < hz; ++f) v *= step;
        float err = std::fabs(v - expected) / expected;
        CHECK(err < 0.005f);
    }
    for (int rate : {30,60,90,120,144,240}) {
        float travel=0;
        for(int i=0;i<rate;i++) travel+=em2dx::cursor_step(.01f,1.f/rate,true);
        CHECK(std::fabs(travel-.3f)<.00001f);
        CHECK(em2dx::cursor_step(-.02f,1.f/rate,false)==-.02f);
    }
    {
        em2dx::CursorAxis x{},y{};
        x.observe(0x0a000007,0); y.observe(0x0a000008,.2f);
        x.observe(0x42000020,.8f); y.observe(0x42000021,.2f);
        CHECK(x.rate() && !y.rate());
        x.observe(0x0a000007,.8f);
        CHECK(x.rate());
        x.observe(0x0a000007,.6f);
        CHECK(!x.rate());
    }
    for (float loss : {0.f,.001f,.12f,.5f,1.f}) {
        CHECK(em2dx::velocity_loss_30hz(loss,1.f/30.f)==loss);
        CHECK(em2dx::velocity_loss_30hz(loss,0.f)==0);
        for (int rate : {30,60,90,120,144,240}) {
            float velocity=12.f, support=2.f, expected=velocity;
            for(int i=0;i<30;i++) expected-=(expected-support)*loss;
            for(int i=0;i<rate;i++) velocity-=(velocity-support)*em2dx::velocity_loss_30hz(loss,1.f/rate);
            CHECK(std::abs(expected-velocity)<.0001f);
        }
    }
    {
        float v=7.f, previous=.018f, time=previous, y=v*previous;
        for (float dt : {.012f,.023f,.014f,.009f,.025f,.021f}) {
            v=em2dx::ascent_step(v-30.f*dt,30.f,previous,dt);
            y+=dt*v;
            time+=dt;
            CHECK(std::abs(y-(7.27f*time-15.f*time*time))<.00001f);
            previous=dt;
        }
    }
    {
        // DBC TossTraining. One launch and one release at full velocity,
        // then gravity is subtracted before each airborne displacement.
        const float g=35.f,v=std::sqrt(12.f*g),T=1.f/30;
        auto apex=[&](float first,float step) {
            float y=v*first;
            float u=em2dx::toss_release(6,g,first,step,v);
            for (;u>0;u-=step*g) y+=u*step;
            return y;
        };
        const float expected=apex(T,T);
        CHECK(expected>7.f && expected<7.1f);
        for (int fps : {30,48,60,75,90,120,144,165,240}) {
            float dt=1.f/fps;
            CHECK(std::abs(apex(dt,dt)-expected)<.0001f);
            CHECK(std::abs(apex(.018f,dt)-expected)<.0001f);
        }
        CHECK(em2dx::toss_release(6,g,T,T,v)==v);
        CHECK(em2dx::toss_release(.5f,g,T/2,T/2,v)==v);
        CHECK(em2dx::toss_release(6,g,.1f,T/2,v)==v);
        CHECK(em2dx::toss_release(6,g,T/2,T/2,12)==12);
    }
    {
        em2dx::JumpCurve jump;
        // The failed rooftop double jump had an 18.09 ms falling step,
        // 17.07 ms transition, then a 14.40 ms lookup.
        jump.enter(-.1824858f,-5.1904078f,.018090701f,.0170676f,35.f);
        CHECK(std::abs(jump.rise+ .290291f)<.0001f);
        CHECK(std::abs(jump.originShift-.1362f)<.001f);
        jump={};
        jump.enter(-.05f,-5.1904078f,.018090701f,.0170676f,35.f);
        CHECK(jump.rise==-.05f && jump.originShift==0);
    }
    for (float incoming : {2.54864f,-.45136f,-3.95136f}) {
        float g=incoming>0 ? 30.f : 35.f;
        for (int hz : {30,60,90,120,144,165,240}) {
            float dt=1.f/hz, current=incoming-1.5f*g*(1.f/30.f-dt);
            em2dx::JumpCurve jump;
            jump.enter(2*current*dt,current,dt,dt,g);
            CHECK(std::abs(jump.rise-2*incoming/30.f)<.00001f);
            float v=jump.advance(0,dt,.6f,30.f,0);
            CHECK(std::abs(v-std::sqrt(60.f*(.6f-2*incoming/30.f)))<.0001f);
        }
    }
    {
        em2dx::JumpCurve jump;
        float y=0;
        for (float dt : {.017f,.014f,.016f,.017f,.016f,.016f,.015f,.014f,
                         .016f,.014f,.015f,.015f,.014f}) {
            auto slot=jump.index(dt);
            float v=jump.advance(slot,dt,slot<3?1.2f:2.f,30.f,0);
            y+=v*dt;
            float expected=jump.rise+jump.velocity*(float(jump.elapsed)-jump.samples/30.f);
            CHECK(std::abs(y-expected)<.00001f);
        }
        CHECK(jump.samples==6);
    }
    for (int hz : {30,40,45,50,55,60,70,90,120,144,165,240}) {
        em2dx::JumpCurve jump;
        float dt=1.f/hz, y=0, v=0;
        for (int i=0;i<hz;i++) {
            unsigned slot=jump.index(dt);
            if (slot>=6) break;
            v=jump.advance(slot,dt,slot<3?1.2f:2.f,30.f,0);
            y+=v*dt;
        }
        CHECK(jump.samples==6);
        CHECK(std::abs(jump.elapsed-.2)<=dt*.51f);
        CHECK(jump.release(dt,30.f,y,-1.f)==-1.f);
        v=jump.release(dt,30.f,y,v);
        for (int i=0;i<hz && v>0;i++,v-=30.f*dt) y+=v*dt;
        CHECK(std::abs(y-2.33156f)<.001f);
    }
    for (float hz : {30.f,45.f,60.f,90.f,120.f,144.f,240.f,360.f}) {
        float step=em2dx::next_world_step(1.f/hz,1.f/30.f);
        CHECK(step==1.f/hz);
    }
    for (float dt : {.041f,.053f,.075f,.1f,.16f}) {
        float remaining=dt;
        for (int j=0;j<8 && remaining>0;j++) {
            float step=em2dx::next_world_step(remaining,1.f/30.f);
            CHECK(step>=.001f && step<=.04f && step<=remaining);
            remaining-=step;
        }
        CHECK(remaining==0.f);
    }
    CHECK(em2dx::next_world_step(0.f,1.f/30.f)>0.f);
    CHECK(em2dx::next_world_step(.00001f,1.f/30.f)>.00001f);
    CHECK(em2dx::compute_havok_substeps(1.0f / 240.0f, 1.0f / 60.0f) == 1);
    CHECK(em2dx::compute_havok_substeps(1.0f / 60.0f, 1.0f / 60.0f) == 1);
    CHECK(em2dx::compute_havok_substeps(1.0f / 30.0f, 1.0f / 60.0f) == 2);
    CHECK(em2dx::compute_havok_substeps(0.5f, 1.0f / 60.0f) == 8);
}

void test_delta_vfs_conflicts() {
    em2dx::DeltaVFS vfs;
    em2dx::ModManifest a;
    a.id = "mod_a";
    a.load_order = 10;
    a.patches.push_back({"mod_a", em2dx::DeltaTargetKind::IniKey, "ini::[General]::FOV", "75", ""});
    a.patches.push_back({"mod_a", em2dx::DeltaTargetKind::DctString, "dct::0x1edc1d5d", "Gremlin Ditto", ""});

    em2dx::ModManifest b;
    b.id = "mod_b";
    b.load_order = 20;
    b.patches.push_back({"mod_b", em2dx::DeltaTargetKind::IniKey, "ini::[General]::FOV", "90", ""});

    vfs.register_mod(b);
    vfs.register_mod(a);
    vfs.resolve();

    CHECK(vfs.resolved_patch_count() == 2);
    CHECK(vfs.conflicts().size() == 1);
    CHECK(vfs.conflicts()[0].first_mod == "mod_a");
    CHECK(vfs.conflicts()[0].second_mod == "mod_b");
    const auto* fov = vfs.lookup("ini::[General]::FOV");
    CHECK(fov && fov->value == "90" && fov->mod_id == "mod_b");
}

void test_sidecar_and_settings_roundtrip() {
    em2dx::SidecarSave s;
    s.num_playthroughs = 2;
    s.equipped_mickey_costume = "mod_costume_7";
    s.equipped_oswald_costume = "default_oswald";
    s.ngp_achievement_unlocked = true;
    s.unlocked_costumes = {"default_mickey", "brave_little_tailor", "mod_costume_7"};
    CHECK(em2dx::save_sidecar(s, L"test_em2dx_save.json"));

    em2dx::SidecarSave s2;
    CHECK(em2dx::load_sidecar(s2, L"test_em2dx_save.json"));
    CHECK(s2.num_playthroughs == 2);
    CHECK(s2.equipped_mickey_costume == "mod_costume_7");
    CHECK(s2.ngp_achievement_unlocked == true);
    CHECK(s2.unlocked_costumes.size() == 3);
    _wremove(L"test_em2dx_save.json");

    em2dx::settings().fps_limit = 144;
    em2dx::settings().original_gremlin_names = false;
    em2dx::settings().split_screen = em2dx::SplitScreenMode::Horizontal;
    CHECK(em2dx::save_settings(L"test_em2dx.json"));
    em2dx::settings().fps_limit = 30;
    em2dx::settings().original_gremlin_names = true;
    CHECK(em2dx::load_settings(L"test_em2dx.json"));
    CHECK(em2dx::settings().fps_limit == 144);
    CHECK(em2dx::settings().original_gremlin_names == false);
    CHECK(em2dx::settings().split_screen == em2dx::SplitScreenMode::Horizontal);
    _wremove(L"test_em2dx.json");
}

void test_shm_ipc() {
    using em2dx::scene::supports_opaque;
    using em2dx::scene::static_color;
    using em2dx::scene::ExtraSurface;
    CHECK(static_color(0xab84f92a3b90360cull)==ExtraSurface::EnvMask);
    CHECK(static_color(0xc3abd5a8da7364feull)==ExtraSurface::Stencil);
    CHECK(static_color(0xca5ec6bb8c10fb19ull)==ExtraSurface::Interior);
    CHECK(static_color(0x466d86890392f619ull)==ExtraSurface::InteriorTint);
    CHECK(static_color(0x24a5b5cadc67347full)==ExtraSurface::None);
    using em2dx::scene::shader_name;
    constexpr char lit[]="ScreenSpaceUVs.fxh\0Shadowing.fxh\0effects\\Gen3_StaticEnv_DL.fx\0";
    CHECK(shader_name(std::string_view(lit,sizeof(lit)))=="Gen3_StaticEnv_DL.fx");
    CHECK(!supports_opaque(shader_name("ScreenSpaceUVs.fxh Gen3_StaticEnv_DL_Alpha_Wavey.fx")));
    CHECK(shader_name("FX_SimpleBlendCommonCode.fxh")=="FX_SimpleBlendCommonCode.fx");
    CHECK(supports_opaque("Gen3_StaticEnv.fx"));
    CHECK(!supports_opaque("Gen3_StaticEnv_CarpetShells.fx"));
    CHECK(em2dx::scene::inline_shells("Gen3_StaticEnv_CarpetShells.fx"));
    CHECK(em2dx::scene::inline_shells("shaders\\Gen3_StaticEnv_CarpetShells.fx"));
    CHECK(!em2dx::scene::inline_shells("ScreenSpace_DepthFog.fx"));
    CHECK(!em2dx::scene::inline_shells("Gen3_StaticEnv_DL_Alpha_Wavey.fx"));
    CHECK(!em2dx::scene::inline_shells(""));
    CHECK(supports_opaque("Gen3_StaticEnv_DetailAlpha_DL.fx"));
    CHECK(supports_opaque("Gen3_StatEnv_MetalSheen_DL.fx"));
    CHECK(!supports_opaque("Gen3_StatEnv_MetalSheenFlr_DL.fx"));
    constexpr char fadeMetal[]="Constant_Color_3\0shaders/Gen3_StatEnv_MetalSheen_DL.fx\0";
    CHECK(em2dx::scene::metal_fade(std::string_view(fadeMetal,sizeof(fadeMetal))));
    CHECK(!em2dx::scene::metal_fade("shaders/Gen3_StatEnv_MetalSheen_DL.fx"));
    CHECK(supports_opaque("Gen3_StaticEnv_Blend.fx"));
    CHECK(supports_opaque("Gen3_StaticEnv_Blend_DL.fx"));
    CHECK(supports_opaque("Gen3_StaticEnv_Blend_2UV_DL.fx"));
    CHECK(supports_opaque("shaders/Gen3_StaticEnv_BlendMask_DL.fx"));
    CHECK(!supports_opaque("Gen3_StaticEnv_DL_Transparent.fx"));
    CHECK(!supports_opaque("Gen3_StaticEnv_EmissMask_DL_CommonShaders.fx"));
    CHECK(!supports_opaque("Gen3_Char_Os_Remote.fx"));
    CHECK(!supports_opaque("Gen3_FX_PaintHose.fx"));
    CHECK(!supports_opaque("Gen3_Char_Mickey.fx"));
    CHECK(!supports_opaque(""));
    using em2dx::scene::transition_program;
    CHECK(transition_program("maskMapSampler projectionMatrix paintThinnerProgress psSimpleMask")==2048);
    CHECK(transition_program("maskMapSampler projectionMatrix paintThinnerProgress psSimpleMask "
                             "distortionTextureSampler g_jigsawTransitionDistortFadeTime")==8192);
    CHECK(transition_program("maskMapSampler projectionMatrix paintThinnerProgress psSimpleMask distortionTextureSampler")==0);
    CHECK(transition_program("maskMapSampler projectionMatrix paintThinnerProgress psTransitionToSketch lightTransitionColourPaint")==512);
    CHECK(transition_program("maskMapSampler projectionMatrix paintThinnerProgress psSketchTransition fresnelExp")==1024);
    CHECK(transition_program("Gen3_SFX_sketchOpaque.fx fresnelExp effectAlpha")==em2dx::render_ipc::kSketch);
    CHECK(transition_program("Gen3_SFX_sketchOpaqueTransition.fx fresnelExp effectAlpha")==0);
    CHECK(transition_program("Gen3_FX_PaintHose.fx normMapSampler envMapSampler alphaThreshold bumpiness")
          ==em2dx::render_ipc::kHose);
    CHECK(transition_program("Gen3_FX_PaintHose.fx envMapSampler")==0);
    {
        using namespace em2dx::render_ipc;
        for (unsigned variant=0;variant<16;++variant)
            CHECK(!alpha_surface(kParticle|(variant<<28)|kClampParticle));
        for (unsigned variant=0;variant<6;++variant) {
            CHECK(alpha_surface(alpha_program(variant)));
            CHECK(alpha_surface(alpha_program(variant)|kWave));
            CHECK(((alpha_program(variant)|kWave)>>29)==variant);
        }
        for (auto mode:{ParticleMode::Accumulate,ParticleMode::Tinted}) {
            auto program=particle_flags(mode);
            CHECK(particle_mode(program|kClampParticle)==mode);
            CHECK(particle_textures(program)==1);
            CHECK(!alpha_surface(program));
        }
        CHECK(!em2dx::scene::particle_program("Gen3_FX_Paint_Accumulate.fx"));
        CHECK(!em2dx::scene::particle_program("Gen3_FX_Thinner_Accumulate.fx"));
        CHECK(prop_surface(kProp|128|4096));
        CHECK(!prop_surface(kHose|kHoseAdd|kHoseBillboard));
        CHECK(em2dx::scene::prop_vertex("unknown")==-1);
        for (unsigned kind=0;kind<7;++kind) {
            CHECK(em2dx::scene::prop_shadow(kind)==(kind<2?2:kind<5?3:4));
            CHECK(em2dx::scene::prop_light_register(kind)==(kind>=5?8:kind==1?4:3));
        }
        for (unsigned mode=0;mode<34;++mode) {
            const auto flags=masked_program(mode);
            CHECK(mask_mode(flags|kHoseBillboard)==mode);
            CHECK(depth_layer(flags)==(mode==15 || mode==24));
            CHECK(masked_particle(flags|kHoseBillboard));
            CHECK(!masked_particle(particle_flags(ParticleMode(mode%16))));
            CHECK(!alpha_surface(flags));
            CHECK(particle_textures(flags)==((mode==9 || mode==24 || mode==25)?1:(mode==13 || mode==27 || mode>=31)?3:2));
            CHECK(needs_vertex_color(flags)==(mode!=7 && mode!=9 && mode!=10 && mode!=11 && mode!=20 && mode!=22 && mode!=23 && mode!=24 && mode!=25 && mode!=27 && mode!=28));
        }
        CHECK(!em2dx::scene::particle_program("Gen3_FX_DiffuseMask.fx"));
        for (unsigned mode=0;mode<22;++mode) {
            unsigned flags=scroll_program(mode);
            CHECK(depth_layer(flags)==(mode==4 || mode==8 || mode==12 || mode==19));
            CHECK((scroll_textures(mode)==0)==(mode==15 || mode==19));
            CHECK(scroll_surface(flags));
            CHECK(!alpha_surface(flags));
            CHECK(!masked_particle(flags));
            CHECK((flags>>27)==mode);
            CHECK(scroll_textures(mode)<=3);
            CHECK(!scroll_surface(particle_flags(ParticleMode(mode%16))|kSpritePalette));
        }
        const unsigned color=particle_flags(ParticleMode::Color);
        const unsigned palette=color|kSpritePalette;
        const unsigned fire=particle_flags(ParticleMode::FierySmoke);
        CHECK(particle_textures(color|kSoft)==1);
        CHECK(particle_stage(color|kSoft,0)==0);
        for (auto flags:{palette,fire}) {
            CHECK(particle_textures(flags)==2);
            CHECK(particle_textures(flags|kSoft)==2);
            for (unsigned slot=0;slot<2;++slot) {
                CHECK(particle_stage(flags,slot)==slot);
                CHECK(particle_stage(flags|kSoft,slot)==slot+1);
            }
        }
        CHECK(particle_textures(particle_flags(ParticleMode::CutoutDepth)|kSpritePalette)==1);
        CHECK(particle_textures(particle_flags(ParticleMode::SmokePuff)|kSoft)==1);
        CHECK(particle_stage(particle_flags(ParticleMode::SmokePuff)|kSoft,0)==1);
        CHECK(transition_program("Gen3_FX_FierySmoke.fx")==0);
        CHECK(transition_program("Gen3_FX_SpriteRandomColour.fx")==0);
    }
    using em2dx::scene::hose_vertex;
    CHECK(hose_vertex("Gen3_FX_PaintHose.fx WorldViewProjection")==em2dx::render_ipc::kHose);
    CHECK(hose_vertex("Gen3_FX_PaintHose.fx WorldViewProjection UseCameraUpVector OneOverUpTransformScale")
          ==(em2dx::render_ipc::kHose|em2dx::render_ipc::kHoseBillboard));
    CHECK(hose_vertex("Gen3_FX_PaintHose.fx WorldViewProjection ParticlesScreenAlign.fxh")==0);
    CHECK(transition_program("psSimpleMask")==0);
    CHECK(transition_program("maskMapSampler projectionMatrix paintThinnerProgress psSimpleMask "
                             "Gen3_SFX_JT_ZPrepass.fx")==0);
    em2dx::render_ipc::ShmTransport prod;
    em2dx::render_ipc::ShmTransport cons;
    const wchar_t* name = L"Local\\EM2DX_SceneIPC_Test";
    CHECK(prod.create_or_open(name));
    CHECK(cons.create_or_open(name));

    auto* w = prod.begin_write(1);
    CHECK(w != nullptr);
    w->header.magic = em2dx::render_ipc::kMagic;
    w->header.version = em2dx::render_ipc::kVersion;
    w->header.frame_index = 42;
    w->header.mesh_generation = 7;
    w->header.texture_generation = 4;
    w->header.scene_target = 0xabc;
    cons.channel()->depth[17] = 0.75f;
    cons.channel()->rgba[17] = 0xff010203;
    CHECK(prod.channel()->depth[17] == 0.75f);
    CHECK(prod.channel()->rgba[17] == 0xff010203);
    w->header.view_count = 2;
    w->header.draw_count = 1;
    w->header.views[0].view_id = 0;
    w->header.views[1].view_id = 1;
    w->draws[0].mesh_hash = 0xDEADBEEFULL;
    w->draws[0].material_kind = em2dx::render_ipc::MaterialKind::ToonPaintable;
    w->draws[0].camera.view_proj[13] = -11.25f;
    w->draws[0].surface.light_count = 1;
    w->draws[0].surface.lights[0].color[2] = 0.625f;
    w->draws[0].surface.alpha_ref = 204;
    w->draws[0].base_vertex = -8;
    CHECK(prod.begin_write(1) == nullptr);
    prod.end_write(1);

    uint32_t slot_idx = 99;
    auto* r = cons.begin_read(slot_idx);
    CHECK(r != nullptr);
    CHECK(slot_idx == 1);
    CHECK(r->header.frame_index == 42);
    CHECK(r->header.mesh_generation == 7);
    CHECK(r->header.texture_generation == 4);
    CHECK(r->header.scene_target == 0xabc);
    CHECK(r->header.view_count == 2);
    CHECK(r->draws[0].mesh_hash == 0xDEADBEEFULL);
    CHECK(prod.begin_write(1) == nullptr);
    CHECK(r->draws[0].camera.view_proj[13] == -11.25f);
    CHECK(r->draws[0].surface.lights[0].color[2] == 0.625f);
    CHECK(r->draws[0].surface.alpha_ref == 204);
    CHECK(r->draws[0].base_vertex == -8);
    cons.end_read(slot_idx);
    CHECK(prod.channel()->produced_frames == 1);
    CHECK(prod.channel()->consumed_frames == 1);
    // Touch the final pixel of every slot through distinct producer and consumer views.
    // The next slot's state and the first control word must remain independent.
    using namespace em2dx::render_ipc;
    CHECK(prod.channel()->version==kChannelVersion);
    prod.channel()->helper_tick=12345;
    for (uint32_t i=0;i<kRingSlots;++i) {
        auto* input=prod.begin_write(i);
        CHECK(input!=nullptr);
        input->header.shadow_width=2560;
        input->header.shadow_height=1440;
        input->shadow[kScreenPixels-1]=0xffabcdefu+i;
        prod.end_write(i);
        const auto* output=cons.begin_read(slot_idx);
        CHECK(output && slot_idx==i);
        CHECK(output->shadow[output->header.shadow_width*output->header.shadow_height-1]==0xffabcdefu+i);
        cons.end_read(slot_idx);
        CHECK(cons.channel()->helper_tick==12345);
    }
    // A result may be committed before its event, including exactly at a
    // timeout. Exercise success, rejection, and sequence wrap on two views.
    for (uint32_t i=0;i<1024;++i) {
        const uint32_t request=0xfffffe00u+i;
        if (!request) continue;
        const bool ok=(i%3)!=0;
        cons.respond(request,ok);
        ResetEvent(prod.ready());
        CHECK(prod.await_response(request,0)==ok);
        CHECK(!prod.await_response(request+1,0));
    }
    CHECK(!prod.await_response(0,0));
    prod.channel()->version=kChannelVersion-1;
    ShmTransport old;
    CHECK(!old.create_or_open(name));
    prod.channel()->version=kChannelVersion;
}

void test_ngp_tv_and_config_override() {
    for (int episode=-1;episode<=5;++episode)
        for (int outro=-1;outro<=2;++outro)
            CHECK(em2dx::should_spawn_walt_statue_tv(episode,outro)==(episode==4 && outro==1));
    CHECK(em2dx::ngp_tv_spec().achievement_string_hash == 0x265b1623);

    em2dx::trigger_ngp_from_tv(0);
    em2dx::SidecarSave saved{};
    CHECK(em2dx::load_sidecar(saved));
    CHECK(saved.ngp_achievement_unlocked);
    _wremove(L"em2dx_save.json");

    auto xml = em2dx::generate_memory_pools_xml();
    CHECK(xml.find("name=\"LUA\"            sizeInKB=\"65536\"") != std::string::npos);
    CHECK(xml.find("trashOnDealloc=\"false\"") != std::string::npos);

    em2dx::Settings s{};
    s.fps_limit = 0;
    s.split_screen = em2dx::SplitScreenMode::Horizontal;
    auto ini = em2dx::generate_config_ini_overrides(s);
    CHECK(ini.find("LockedFrameRate=1000.0") != std::string::npos);
    CHECK(ini.find("SplitScreenHorizontal=true") != std::string::npos);
}

void test_editor_and_net_session() {
    em2dx::editor::EditorModel ed;
    ed.add_entity({"walt_tv_01", "NGP_TV", "tv_cartoon", {1.0f, 2.0f, 3.0f}});
    CHECK(ed.move_entity("walt_tv_01", {4.0f, 5.0f, 6.0f}));
    CHECK(ed.undo_depth() == 1);
    CHECK(ed.undo());
    CHECK(std::fabs(ed.find("walt_tv_01")->position.x - 1.0f) < 1e-4f);
    CHECK(ed.redo());
    CHECK(std::fabs(ed.find("walt_tv_01")->position.x - 4.0f) < 1e-4f);
    auto deltas = ed.export_dirty_deltas("ngp_mod");
    CHECK(deltas.size() == 1);
    CHECK(deltas[0].target_key == "entity::walt_tv_01::position");

    em2dx::net::NetSession sess;
    sess.configure_host(120, 0xCAFEBABEULL, 1);
    CHECK(sess.accept_peer({em2dx::net::kProtocolVersion + 1, 60, 0, 0xCAFEBABEULL}) ==
          em2dx::net::HandshakeResult::ProtocolMismatch);
    CHECK(sess.accept_peer({em2dx::net::kProtocolVersion, 60, 0, 0x1234ULL}) ==
          em2dx::net::HandshakeResult::ModManifestMismatch);
    CHECK(sess.accept_peer({em2dx::net::kProtocolVersion, 60, 0, 0xCAFEBABEULL}) ==
          em2dx::net::HandshakeResult::Accepted);
    CHECK(sess.agreed_sync_hz() == 60);
    CHECK(!sess.should_skip_cutscene());
    sess.set_cutscene_skip_vote(0, true);
    CHECK(!sess.should_skip_cutscene());
    sess.set_cutscene_skip_vote(1, true);
    CHECK(sess.should_skip_cutscene());
}

void test_real_retail_readers() {
    em2dx::DctReader dct;
    if (dct.load_file(L"D:\\Program Files (x86)\\Steam\\steamapps\\common\\Disney Epic Mickey 2\\Localize\\ENGLISH_PAL_WIN32.dct")) {
        CHECK(dct.count() == 8156);
        const auto* keep = dct.find_by_hash(0xca9bc2dd);
        const auto* ach = dct.find_by_hash(0x265b1623);
        CHECK(keep && *keep == "You will keep your pins, spirits, currencies, and costumes.");
        CHECK(ach && *ach == "Start a New Game Plus");
    }

    em2dx::PakReader pak;
    if (pak.load_index(L"D:\\Program Files (x86)\\Steam\\steamapps\\common\\Disney Epic Mickey 2\\packfiles\\globalscripts.pak")) {
        CHECK(pak.entries().size() == 11);
        const auto* gs = pak.find("globalscripts.lua");
        CHECK(gs != nullptr);
        const auto* ps = pak.find("Player_Scripts.lua");
        CHECK(ps != nullptr);
    }
}

void test_mod_manifest_discovery() {
    namespace fs = std::filesystem;
    fs::path tmp = fs::current_path() / L"test_em2dx_mods";
    fs::path mod_dir = tmp / L"sample_mod";
    fs::create_directories(mod_dir);
    FILE* mf = _wfopen((mod_dir / L"mod.json").c_str(), L"w");
    CHECK(mf != nullptr);
    if (mf) {
        fputs("{\"id\":\"sample_mod\",\"name\":\"Sample\",\"version\":\"1.0\",\"load_order\":5,"
              "\"patches\":[{\"kind\":\"DctString\",\"target_key\":\"dct::0x12345678\",\"value\":\"Hello\"}]}\n", mf);
        fclose(mf);
    }
    FILE* cf = _wfopen((mod_dir / L"costume.json").c_str(), L"w");
    CHECK(cf != nullptr);
    if (cf) {
        fputs("{\"id\":\"steampunk_mickey\",\"display_name\":\"Steampunk\",\"base_costume\":\"knight\",\"character\":0}\n", cf);
        fclose(cf);
    }

    em2dx::DeltaVFS vfs;
    auto& reg = em2dx::CostumeRegistry::instance();
    auto stats = em2dx::discover_mods(tmp.c_str(), vfs, reg);
    CHECK(stats.mods_loaded == 1);
    CHECK(stats.patches_loaded == 1);
    CHECK(stats.costumes_loaded == 1);
    CHECK(vfs.lookup("dct::0x12345678") != nullptr);
    CHECK(reg.find("steampunk_mickey") != nullptr);
    fs::remove_all(tmp);
}

} // namespace

static void test_layer_switches() {
    struct Layer { unsigned color,width,height; };
    em2dx::render_ipc::LayerCache<Layer> cache;
    unsigned allocations=0;
    auto bind=[&](unsigned w,unsigned h) {
        auto& layer=cache.select(w,h);
        if (!layer.color || layer.width!=w || layer.height!=h)
            layer={++allocations,w,h};
        return layer.color;
    };
    for (unsigned i=0;i<1000;++i) {
        CHECK(bind(512,512)==1);
        CHECK(bind(640,480)==2);
    }
    CHECK(allocations==2);
    CHECK(bind(1920,1080)==3);
    CHECK(bind(3840,2160)==4);
    CHECK(bind(640,480)==2);
    CHECK(bind(3840,2160)==4);
}

static void test_mesh_bindings() {
    for (unsigned value=0;value<65536;++value) {
        uint8_t in[4]={uint8_t(value),uint8_t(value>>8),0x55,0xaa};
        uint8_t out[6]={0,0,0,0,0xc3,0xa5};
        em2dx::scene::unpack_argb4444(out,in,1);
        for(unsigned c=0;c<4;++c) CHECK(out[c]==((value>>(4*c))&15)*17);
        CHECK(out[4]==0xc3 && out[5]==0xa5);
    }
    using em2dx::scene::MeshBinding;
    auto key=[](unsigned slot,unsigned id,unsigned offset,unsigned stride) {
        MeshBinding b{0x123456789abcdef0ull,false,false};
        b.stream(slot,id,offset,stride,false);
        return b.key;
    };
    const auto original=key(1,100,0,32);
    CHECK(original==key(1,100,0,32));
    CHECK(original!=key(2,100,0,32));
    CHECK(original!=key(1,101,0,32));
    CHECK(original!=key(1,100,32,32));
    CHECK(original!=key(1,100,0,40));
    MeshBinding b{original,false,false};
    CHECK(b.reusable(false));
    CHECK(!b.reusable(true));
    b.stream(2,102,0,8,true);
    b.stream(3,103,0,16,false);
    CHECK(!b.reusable(false));
    MeshBinding dynamicIB{original,false,true};
    CHECK(!dynamicIB.reusable(false));
}

#if defined(_M_IX86)
// The offline bridge passes in a Steam contact and tuning. Team membership
// and weapon links are supplied here, without a live game registry.
struct TestActors {
    bool ready=true,weapon=false;
    bool models_ready() const {return ready;}
    unsigned resolve(unsigned id) const {return id==0x222 || id==0x333 ? id : 0;}
    unsigned model(unsigned id,bool (*matches)(std::string_view)) const {
        if (id==0x222) return matches("characters/sweeper/sweeper1.nif");
        if (id==0x333 && weapon) return matches("characters/spatter/spatterweapon.nif");
        return matches("characters/spatter/spatter1.nif");
    }
};

static void test_paint_effect() {
    using namespace em2dx::blotling;
    TestActors actors;
    Contact hit{};
    hit.vtable=0x128650c; hit.kind=14;
    hit.target=0x222; hit.source=0x333;
    unsigned previous[]={thinner,3,physical}, relocated[4]{};
    float amounts[]={1.f,.25f,2.f}, relocatedAmounts[4]{};
    hit.types=previous; hit.amounts=amounts;
    hit.capacity=hit.count=hit.amountCapacity=hit.amountCount=3;
    float tuning=.375f;
    unsigned calls=0;
    auto convert=[&](const float* configured) {
        return hit.route(0x128650c,actors,
            [](unsigned id){return id==0x222 ? hostile : friendly;},
            [](unsigned,unsigned){return 0u;},configured,
            [&](unsigned kind,float amount) {
                ++calls;
                memcpy(relocated,previous,sizeof previous);
                memcpy(relocatedAmounts,amounts,sizeof amounts);
                CHECK(hit.count==2 && hit.amountCount==2);
                relocated[hit.count++]=kind;
                relocatedAmounts[hit.amountCount++]=amount;
                hit.types=relocated; hit.amounts=relocatedAmounts;
                hit.capacity=hit.amountCapacity=4;
            });
    };
    hit.effectiveCount=1;
    CHECK(!convert(&tuning) && !calls && previous[0]==thinner);
    hit.effectiveCount=0; hit.amountCapacity=2;
    CHECK(!convert(&tuning) && !calls && previous[0]==thinner);
    hit.amountCapacity=3;
    CHECK(convert(nullptr) && previous[0]==paint && !calls);
    previous[0]=thinner;
    float disabled=0;
    CHECK(convert(&disabled) && previous[0]==paint && !calls);
    previous[0]=thinner;
    CHECK(convert(&tuning) && calls==1 && !convert(&tuning));
    CHECK(hit.count==3 && hit.amountCount==3 && hit.types[0]==paint && hit.types[1]==3 &&
          hit.types[2]==slow && hit.amounts[2]==tuning);
    CHECK(hit.amounts[0]==2 && hit.amounts[1]==.25f);
}

static int check_contact(float power=1,float slowScale=1,bool scaled=false) {
    using namespace em2dx::blotling;
    if (_setmode(_fileno(stdin),_O_BINARY)==-1) return 2;
    Contact event{};
    unsigned type;
    float damage,tuning;
    if (fread(&event,sizeof event,1,stdin)!=1) return 2;
    if((event.count>1 || (event.count==1 && scaled)) && event.count<=64 && event.amountCount==event.count) {
        unsigned words[64]{};
        float raw[64]{};
        if(fread(words,4,event.count,stdin)!=event.count || fread(raw,4,event.count,stdin)!=event.count ||
           fread(&tuning,4,1,stdin)!=1) return 2;
        event.types=words;
        event.amounts=raw;
        unsigned extra=0;
        float amount=0;
        if(!event.route(0x128650c,TestActors{},[](unsigned id){return id==0x222?hostile:friendly;},
            [](unsigned,unsigned){return 0u;},&tuning,[&](unsigned t,float a){extra=t;amount=a;},power,slowScale)) return 12;
        if(event.count!=event.amountCount) return 13;
        printf("%u %u %.9g",event.count,extra,amount);
        for(unsigned i=0;i<event.count;++i) printf(" %u %.9g",words[i],raw[i]);
        puts("");
        return 0;
    }
    if (fread(&type,4,1,stdin)!=1 ||
        fread(&damage,4,1,stdin)!=1 || fread(&tuning,4,1,stdin)!=1 ||
        event.count!=1 || event.amountCount!=1 ||
        (type!=thinner && type!=physical) || damage!=1.f) return 2;
    const auto initial=type;
    unsigned extraType=0,appends=0;
    float extraAmount=0;
    event.types=&type;
    event.amounts=&damage;
    const Contact original=event;
    TestActors actors;
    unsigned sourceTeam=friendly, targetTeam=hostile;
    auto run=[&] {
        return event.route(0x128650c,actors,
            [&](unsigned id){return id==0x222 ? targetTeam : sourceTeam;},
            [](unsigned id,unsigned kind){return id==0x333 && kind==1 ? 0x444u : 0u;},
            &tuning,[&](unsigned kind,float amount) {
                ++appends;
                extraType=kind;
                extraAmount=amount;
            });
    };
    actors.ready=false;
    if (run() || appends || type!=initial) return 3;
    actors.ready=true;
    sourceTeam=hostile;
    if (run() || appends || type!=initial) return 4;
    sourceTeam=friendly;
    targetTeam=friendly;
    if (run() || appends || type!=initial) return 5;
    targetTeam=hostile;
    if (!run() || type!=paint || run()) return 6;
    const unsigned expected=tuning>0 && std::isfinite(tuning)?1u:0u;
    if (appends!=expected) return 9;
    actors.weapon=true;
    type=initial;
    appends=0;
    if (!run() || type!=paint || run()) return 7;
    if (damage!=1.f || memcmp(&event,&original,sizeof event)) return 8;
    if (appends!=expected || (appends && (extraType!=slow || extraAmount!=tuning))) return 10;
    unsigned words[]={initial,slow,3};
    float amounts[]={1.f,.7f,2.f};
    event.types=words;
    event.amounts=amounts;
    event.capacity=event.count=event.amountCapacity=event.amountCount=3;
    if (!run() || appends!=expected || words[0]!=paint || words[1]!=slow ||
        words[2]!=3 || amounts[1]!=.7f || amounts[2]!=2.f) return 11;
    printf("%u %u %.9g\n",type,extraType,extraAmount);
    return 0;
}
#endif

// tools/gremlin_dialog.py --check streams UTF-8 cases from the local Steam files.
static int check_gremlin_cases() {
    if (_setmode(_fileno(stdin),_O_BINARY)==-1) return 2;
    em2dx::settings().original_gremlin_names=true;
    std::string label,text,seq,expected;
    unsigned count=0;
    while (std::getline(std::cin,label,'\0')) {
        if (!std::getline(std::cin,text,'\0') || !std::getline(std::cin,seq,'\0') ||
            !std::getline(std::cin,expected,'\0') || std::cin.eof()) return 2;
        const auto name=em2dx::resolve_dialog_speaker(label.c_str(),text.c_str(),seq.c_str());
        if (expected!=(name?name:"")) {
            fprintf(stderr,"Gremlin case %u failed for %s in %s\n",count,label.c_str(),seq.c_str());
            return 1;
        }
        ++count;
    }
    printf("Validated %u Gremlin speaker cases\n",count);
    return count && std::cin.eof()?0:2;
}

int main(int argc,char** argv) {
#if defined(_M_IX86)
    if (argc==2 && !strcmp(argv[1],"--blotling-contact")) return check_contact();
    if (argc==4 && !strcmp(argv[1],"--blotling-contact"))
        return check_contact(float(atof(argv[2])),float(atof(argv[3])),true);
#endif
    if (argc==2 && !strcmp(argv[1],"--gremlin-cases")) return check_gremlin_cases();
    test_field_casters();
    test_vertex_cache();
    {
        using em2dx::render64::layer_frames;
        float v[4][18]{};
        for (int j=0;j<4;++j) {
            v[j][0]=v[j][6]=v[j][12]=float(j&1);
            v[j][1]=v[j][7]=v[j][13]=float(j>>1);
        }
        const uint32_t wide[]={0,0,0,7,8,9,8,10,9};
        const uint16_t smallIndices[]={0,1,2,1,3,2};
        auto* vb=reinterpret_cast<const uint8_t*>(v);
        auto* ib=reinterpret_cast<const uint8_t*>(wide);
        auto* narrow=reinterpret_cast<const uint8_t*>(smallIndices);
        auto plain=layer_frames(vb,4,ib,9,true,3,6,-7);
        CHECK(plain.frames.size()==4 && plain.indices.empty() && plain.duplicates.empty());
        for (auto& f:plain.frames) CHECK(f.cosine==1 && f.sine==0 && f.parity==1);
        v[3][12]=v[3][13]=0;
        const std::vector<uint32_t> remap{0,1,2,4,3,5};
        for (auto& folded:{layer_frames(vb,4,ib,9,true,3,6,-7),layer_frames(vb,4,narrow,6,false,0,6,0)}) {
            CHECK(folded.frames.size()==6 && folded.indices==remap);
            CHECK(folded.duplicates.size()==2 && folded.duplicates[0]==1 && folded.duplicates[1]==2);
            for (unsigned j=0;j<folded.indices.size();++j) {
                auto f=folded.frames.at(folded.indices[j]);
                CHECK(f.parity==(j<3?1:-1));
                CHECK(f.cosine==(j<3?1:0) && f.sine==(j<3?0:-1));
            }
        }
        CHECK(layer_frames(vb,4,ib,9,true,3,6,-8).frames.empty());
        CHECK(layer_frames(vb,4,ib,9,true,3,6,-6).frames.empty());
        CHECK(layer_frames(vb,4,ib,9,true,4,6,-7).frames.empty());
        CHECK(layer_frames(vb,4,ib,9,true,0xffffffffu,6,-7).frames.empty());
        CHECK(layer_frames(vb,4,narrow,6,false,0,3,0).indices.empty());
    }
    {
        using em2dx::scene::repair_static_tangents;
        float v[3*18]{};
        for (int i=0;i<3;++i) v[18*i+5]=1;
        v[18]=v[24]=v[37]=v[43]=1;
        v[15]=v[17]=1;
        uint16_t tri[]={0,1,2,0,3,1};
        CHECK(repair_static_tangents(v,3,reinterpret_cast<uint8_t*>(tri),6,false,{0,6,0})==2);
        CHECK(v[15]==1 && v[17]==1 && v[32]==1 && v[35]==-1);
        uint32_t reversed[]={2,1,0};
        v[32]=0; v[43]=-1;
        CHECK(repair_static_tangents(v,3,reinterpret_cast<uint8_t*>(reversed),3,true,{0,3,0})==1);
        CHECK(v[32]==1 && v[35]==1);
        v[32]=v[43]=0;
        CHECK(repair_static_tangents(v,3,reinterpret_cast<uint8_t*>(tri),3,false,{0,3,0})==0);
        CHECK(v[32]==0 && v[5]==1);
        v[43]=1; v[21]=1; v[23]=0; // Vertex normal parallel to dP/du
        CHECK(repair_static_tangents(v,3,reinterpret_cast<uint8_t*>(tri),3,false,{0,3,0})==1);
        CHECK(v[32]==0 && v[34]==-1 && v[35]==-1 && v[21]==1);
    }
    {
        using namespace em2dx::scene;
        float v[5*18]{};
        for (unsigned i=0;i<5;++i) v[i*18+5]=1;
        v[36]=v[42]=v[55]=v[61]=1;
        // Neighbouring triangles use separate vertices. Neither may supply
        // a tangent for this draw even with overlapping raw indices.
        uint16_t narrow[]={0,1,2,0,1,2,1,2,3};
        uint32_t wide[]={1,2,3,5,6,7,0xffffffffu,5,6};
        TangentRange a{3,3,1},b{3,3,-4},c{0,3,1};
        CHECK(a.key(17)!=b.key(17) && a.key(17)!=c.key(17));
        CHECK(repair_static_tangents(v,5,reinterpret_cast<uint8_t*>(narrow),9,false,a)==3);
        CHECK(v[14]==0 && v[32]==1 && v[50]==1 && v[68]==1 && v[86]==0);
        v[32]=v[50]=v[68]=0;
        auto bytes=reinterpret_cast<uint8_t*>(wide);
        CHECK(repair_static_tangents(v,5,bytes,9,true,{0,3,-4})==0);
        CHECK(repair_static_tangents(v,5,bytes,9,true,{6,3,1})==0);
        CHECK(repair_static_tangents(v,5,bytes,9,true,{7,3,0})==0);
        CHECK(repair_static_tangents(v,5,bytes,9,true,{0xffffffffu,3,0})==0);
        CHECK(repair_static_tangents(v,5,bytes,9,true,b)==3);
        CHECK(v[14]==0 && v[32]==1 && v[68]==1 && v[86]==0);
    }
    {
        // Two material ranges share a corner. The larger second triangle
        // would overwrite the first corner if the whole IB were scanned.
        using namespace em2dx::scene;
        float v[5*18]{};
        for (unsigned i=0;i<5;++i) v[i*18+5]=1;
        v[18]=v[24]=v[37]=v[43]=1; // first U along +X
        v[55]=2; v[60]=1; v[72]=-2; v[79]=1; // second U along +Y
        const uint16_t ids[]={0,1,2,0,3,4};
        auto ib=reinterpret_cast<const uint8_t*>(ids);
        CHECK(repair_static_tangents(v,5,ib,6,false,{0,3,0})==3);
        CHECK(v[14]==1 && v[15]==0 && v[68]==0 && v[86]==0);
        float other[5*18]{};
        for (unsigned i=0;i<5;++i)
            for (unsigned k=0;k<14;++k) other[i*18+k]=v[i*18+k];
        CHECK(repair_static_tangents(other,5,ib,6,false,{3,3,0})==3);
        CHECK(other[14]==0 && other[15]==1 && other[32]==0 && other[50]==0);
        CHECK(v[14]==1 && v[15]==0);
    }
    test_mesh_bindings();
    test_layer_switches();
    test_igc_guard();
    test_friendly_hits();
#if defined(_M_IX86)
    test_paint_effect();
#endif
    test_gremlin_names();
    test_costume_registry_infinite();
    test_timing_parity();
    test_delta_vfs_conflicts();
    test_sidecar_and_settings_roundtrip();
    test_shm_ipc();
    test_ngp_tv_and_config_override();
    test_editor_and_net_session();
    test_real_retail_readers();
    test_mod_manifest_discovery();
    if (g_failed == 0) {
        printf("ALL EM2DX TESTS PASSED.\n");
        return 0;
    }
    fprintf(stderr, "%d EM2DX TEST(S) FAILED.\n", g_failed);
    return 1;
}
