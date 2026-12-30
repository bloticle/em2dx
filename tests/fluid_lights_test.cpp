#include "render64/fluid_lights.hpp"
#include "render64/surface_bindings.hpp"
#include "render64/material_light.hpp"
#include "render64/fixture_history.hpp"
#include "render64/light_history.hpp"
#include "render64/caster_index.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
#include <limits>
using em2dx::render64::bindings::WorldFluids;
using em2dx::render_ipc::FluidSource;

int main() {
    using namespace em2dx::render_ipc;
    using namespace em2dx::render64;
    SceneDrawCmd d{};
    d.material_hash=1ull<<32;
    d.depth=1;
    auto& s=d.surface;
    s.shader_flags=kProp;
    s.emission_texture=1;
    s.lights[2].color[0]=s.lights[2].color[3]=1;
    s.lights[2].attenuation[0]=s.lights[2].attenuation[3]=1;
    s.lights[2].attenuation[2]=s.lights[1].color[1]=1;
    for (unsigned i=0;i<10;++i) {
        s.vertex_mode=i;
        auto l=MaterialLight::read(d);
        assert(bool(l.gain)==(i>=2 && i<=6));
        assert(l.rgb[2]==float(i==5 || i==6));
    }
    s.shader_flags=0x104;
    s.harmonics[7][2]=7;
    s.harmonics[6][0]=.3f;
    assert(MaterialLight::read(d).rgb[0]==.3f);
    d.color_mask=8;
    assert(!MaterialLight::read(d).gain);
    d.color_mask=15;
    s.harmonics[6][2]=std::numeric_limits<float>::quiet_NaN();
    assert(!MaterialLight::read(d).gain);
    s.harmonics[6][2]=1;
    s.harmonics[7][2]=3;
    assert(!MaterialLight::read(d).gain);

    {
        float positions[][4]={{-50,-30,-40,0},{1,2,3,0},{2,4,5,0},{3,1,7,0}};
        uint16_t narrow[]={0,0,0,0,1,2};
        uint32_t wide[]={0,0,0,2,3,4};
        EmittingRange range;
        auto check=[&](const auto& indices) {
            return range.measure(d,reinterpret_cast<uint8_t*>(positions),sizeof positions,16,0,
                reinterpret_cast<const uint8_t*>(indices),sizeof indices,sizeof(indices[0])==4);
        };
        d.start_index=d.index_count=3;
        d.base_vertex=1;
        assert(check(narrow) && range.matches(d) && range.lo[0]==1 && range.hi[2]==7);
        d.base_vertex=-1;
        assert(!range.matches(d) && check(wide) && range.lo[1]==1 && range.hi[0]==3);
        assert(!check(narrow));
        assert(range.measure(d,reinterpret_cast<uint8_t*>(positions),sizeof positions,16,4,
            reinterpret_cast<uint8_t*>(wide),sizeof wide,true) && range.hi[0]==4);
        assert(!range.measure(d,reinterpret_cast<uint8_t*>(positions),sizeof positions,16,8,
            reinterpret_cast<uint8_t*>(wide),sizeof wide,true));
        d.start_index=4;
        assert(!check(wide));
        d={};
    }
    // Dropping an LOD after backing away must not retire a fixed lamp
    // earlier than the same lamp at arm's length. Still expire after a cut.
    for (float distance:{5.f,15.1f,45.f}) {
        BounceHistory history{};
        for (unsigned tick=0;tick<=50;++tick) {
            bindings::WorldLighting room{};
            room.eye.x=distance;
            if (!tick) room.sources[1]={{0,0,0,5},{4.3f,1.63f,.38f,0},{0,0,0,.1f}};
            stabilize_bounce(room,history,1000.+50*tick);
            if (distance>15) {
                assert(room.sources[1].vector.w && room.intensity[1].value==1);
                continue;
            }
            if (tick<=36) assert(room.sources[1].vector.w && room.intensity[1].value==1);
            if (tick==39) assert(room.intensity[1].value>0 && room.intensity[1].value<1);
            if (tick==50) assert(!room.sources[1].vector.w);
        }
        bindings::WorldLighting cut{};
        cut.eye.x=distance+25;
        stabilize_bounce(cut,history,3550.);
        assert(!cut.sources[1].vector.w);
    }
    {
        FixtureHistory history;
        float camera[3]={};
        SceneDrawCmd bulb{};
        bulb.object_id=50;
        FluidSource light{{20,0,0},.25f,{20,1,0},1,{1,1,1},0};
        FluidSource out[kMaxFluids]{};
        for (unsigned i=0;i<70;++i) {
            unsigned count=0;
            history.begin(1000+50*i,camera);
            if (i<=8) history.record(bulb,light);
            history.append({},out,count,0);
            assert(count==unsigned(i>8));
        }
        history.begin(4500,camera);
        unsigned count=0;
        history.append({&bulb,1},out,count,0);
        assert(!count); // explicit unlit material
        for (unsigned i=0;i<10;++i) {
            history.begin(4600+i*50,camera);
            light.a[0]+=1;
            history.record(bulb,light);
        }
        history.begin(5100,camera);
        history.append({},out,count,0);
        assert(!count); // moving objects leave no trails
    }
    // LOD flicker during approach. Only the first observation is
    // insufficient to distinguish a fixture from a moving effect.
    for (int hz:{15,30,60,120,165,240}) {
        FixtureHistory history;
        SceneDrawCmd bulb{};
        bulb.object_id=80;
        FluidSource source{{22,0,0},.25f,{22,1,0},1,{1,1,1},0};
        FluidSource out[2]{};
        float eye[3]{};
        for (int i=0;i<=hz*3;++i) {
            history.begin(1000.+i*1000./hz,eye);
            if (i<hz && !(i%2)) history.record(bulb,source);
            unsigned count=0;
            history.append({},out,count,0);
            if (i>hz/4 && (i>=hz || i%2))
                assert(count==1 && out[0].gain==1);
            if (i==1) assert(!count);
        }
        unsigned count=0;
        history.begin(4050,eye);
        history.append({&bulb,1},out,count,0);
        assert(!count);
        history.begin(4100,eye);
        history.append({},out,count,0);
        assert(!count);
    }
    {
        FixtureHistory history;
        float eye[3]{};
        SceneDrawCmd lamp{};
        lamp.object_id=10;
        FluidSource light{{25,0,0},.25f,{25,1,0},1,{1,1,1},0};
        FluidSource out[2]{};
        unsigned count=0;
        for (int i=0;i<100;++i) {
            history.begin(1000+i*10,eye);
            light.a[0]+=0.006f;
            light.b[0]+=0.006f;
            history.record(lamp,light);
        }
        history.begin(2010,eye);
        history.append({},out,count,0);
        assert(!count); // small per-frame drift still moves the emitter
        history.begin(2200,eye);
        history.record(lamp,light);
        history.begin(2250,eye);
        history.record(lamp,light);
        history.begin(2300,eye);
        history.append({},out,count,0);
        assert(count==1 && out[0].gain==1);
        count=0;
        history.begin(2370,eye);
        history.append({},out,count,0);
        assert(count==1 && out[0].gain>0 && out[0].gain<1);
        count=0;
        history.begin(2450,eye);
        history.append({},out,count,0);
        assert(!count); // unconfirmed lights cannot persist at a distance
    }
    // Compare with the previous linear scan at full cache occupancy.
    std::vector<SceneDrawCmd> draws(kMaxDrawCommands);
    CasterIndex<512,true> cache;
    CasterIndex<kMaxDrawCommands,false> actors;
    auto get=[&](unsigned i)->const auto& {return draws[i];};
    unsigned checks=0,linear=0;
    for(unsigned i=0;i<draws.size();++i) {
        auto& x=draws[i];
        x.mesh_hash=i/4; x.start_index=(i%2)*6; x.base_vertex=int(i%4)-2;
        x.object_id=32*(i+1);
        if (i<512) cache.add(x,i);
        if (actors.find(x,get)==kMaxDrawCommands) actors.add(x,i);
        assert(actors.find(x,get)==(i&~2u));
    }
    for (unsigned i=0;i<draws.size();++i) {
        auto query=draws[i%512];
        if (i%3==1) query.base_vertex+=1;
        if (i%3==2) query.object_id+=32;
        unsigned ref=512;
        for (unsigned j=0;j<512;++j) {
            ++linear;
            auto& x=draws[j];
            if (x.mesh_hash==query.mesh_hash && x.start_index==query.start_index &&
                x.object_id==query.object_id && x.base_vertex==query.base_vertex) {ref=j;break;}
        }
        assert(cache.find(query,[&](unsigned j)->const auto& {++checks;return get(j);})==ref);
    }
    assert(checks*50<linear);
    printf("4096 shadow lookups, %u linear vs %u indexed comparisons\n",linear,checks);
    FluidSource samples[48]{};
    const DirectX::XMFLOAT4 eye={2,3,4,1};
    assert(WorldFluids(samples,48,eye).count==0);
    samples[0]={{-12,3,4},.5f,{16,3,4},1,{0,1,0},0};
    WorldFluids grid(samples,1,eye);
    assert(grid.count==1 && !grid.brush && grid.lights[0].energy.y>0);
    // The camera lies in the middle of this cylinder. Test all slab masks
    // along it including the inner shell, which both endpoints miss.
    for (unsigned i=0;i<=28;++i) {
        int x=int(i)-14;
        assert(grid.bins[0][(x+64)/2][0] & grid.bins[0][32][1] & grid.bins[0][32][2] &
            grid.bins[0][std::abs(x)/2][3] & 1u);
    }
    assert(!grid.bins[0][0][0] && !grid.bins[0][63][3]);
    auto wide=samples[0];
    wide.radius=3.f;
    assert(WorldFluids(&wide,1,eye).lights[0].energy.w==1.25f);
    assert(WorldFluids(&wide,1,eye,WorldFluids::capacity,0,1).lights[0].energy.w==3.f);
    for (unsigned i=1;i<48;++i) {
        samples[i]=samples[0];
        samples[i].a[1]=samples[i].b[1]=float(i+3);
    }
    samples[47].brush=1;
    WorldFluids full(samples,48,eye);
    {
        // Exercise all page boundaries and every packed HLSL lane, including
        // clamped coordinate bins. The coarse mask may overestimate only.
        WorldFluids many(nullptr,0,eye);
        bindings::WorldCrystals gems{};
        many.count=192;
        for(unsigned i=0;i<64;++i) for(unsigned axis=0;axis<3;++axis) {
            for(unsigned p=0;p<6;++p)
                many.bins[p][i][axis]=1u<<((i+axis*13+p*5)%32);
            for(unsigned p=0;p<4;++p)
                gems.bins[axis][i][p]=1u<<((i*3+axis*17+p*7)%32);
        }
        bindings::LightPages pages(many,gems,256);
        for(unsigned z=0;z<64;++z) for(unsigned y=0;y<64;++y) for(unsigned x=0;x<64;++x) {
            const auto cell=(z>>1)*32+(y>>2)*2+(x>>5);
            uint32_t lane;
            memcpy(&lane,reinterpret_cast<const char*>(&pages)+cell*16+((x>>3)&3)*4,4);
            auto bits=lane>>((x&4)*4);
            for(unsigned p=0;p<6;++p) {
                const auto& m=many.bins[p];
                if(m[x][0]&m[y][1]&m[z][2]) assert(bits&(1u<<p));
            }
            for(unsigned p=0;p<4;++p)
                if(gems.bins[0][x][p]&gems.bins[1][y][p]&gems.bins[2][z][p])
                    assert(bits&(256u<<p));
        }
    }
    assert(full.count==48 && full.brush==1 && full.lights[0].origin.y==50);
    samples[35].brush=2;
    WorldFluids electric(samples,48,eye);
    assert(electric.count==48 && electric.brush==1 && electric.electric==1);
    assert(electric.lights[0].energy.w>.5f && electric.lights[0].origin.w<.04f);
    assert(electric.lights[1].energy.w==.32f && !full.electric);
    WorldFluids sockets(samples,48,eye,0);
    assert(sockets.sockets==6 && !electric.sockets && sockets.lights[2].origin.y==3);
    for(float type:{1.f,2.f}) {
        auto test=samples[0];
        test.brush=type;
        test.radius=type==1?.32f:.52f;
        test.gain=1;
        WorldFluids standard(&test,1,eye);
        test.radius*=2;
        test.gain=2;
        WorldFluids boosted(&test,1,eye);
        assert(standard.count==1 && boosted.count==1);
        assert(standard.lights[0].origin.w==4.f*boosted.lights[0].origin.w);
        assert(2.f*standard.lights[0].energy.y==boosted.lights[0].energy.y);
        test.gain=2.1f;
        assert(!WorldFluids(&test,1,eye).count);
    }
    samples[35].brush=3;
    assert(!WorldFluids(samples+35,1,eye).count);
    samples[0].gain=0;
    samples[1].b[0]=std::numeric_limits<float>::quiet_NaN();
    samples[2].radius=-1;
    assert(WorldFluids(samples,3,eye).count==0);
    assert(WorldFluids(samples,WorldFluids::capacity+1,eye).count==0);
    WorldFluids mixed(samples+3,1,{});
    for (const auto& slab:mixed.bins[0]) for (auto mask:slab) assert(mask==1);
    // Walk across six mask pages. Every source's center and both
    // endpoints must stay in the four-way intersection in BOTH directions.
    FluidSource bank[WorldFluids::capacity]{};
    for (unsigned i=0;i<WorldFluids::capacity;++i) {
        float x=(int(i)-96)*2.75f;
        bank[i]={{x,-2,3},.28f,{x,2,3},.7f,{.7f,.4f,.1f},i<35?2.f:i<68?1.f:0.f};
    }
    for (int step=-128;step<=128;++step) {
        DirectX::XMFLOAT4 camera{float(step)*2.5f,3,-8,1};
        WorldFluids lights(bank,WorldFluids::capacity,camera,100);
        assert(lights.count==192 && lights.electric==35 && lights.brush==33 && lights.sockets==6);
        bool found[WorldFluids::capacity]{};
        for (unsigned i=0;i<lights.count;++i) {
            const auto& v=lights.lights[i].origin;
            int source=int(v.x/2.75f)+96;
            assert(source>=0 && source<192 && !found[source]);
            found[source]=true;
            assert((i<35)==(source<35));
            assert((i>=68 && i<74)==(source>=100 && source<106));
            auto bin=[](float x){return unsigned(std::clamp(x*.5f+32,0.f,63.f));};
            for (float y:{-2.f,0.f,2.f}) {
                const float dx=v.x-camera.x, dy=y-camera.y, dz=v.z-camera.z;
                unsigned radial=unsigned(std::min(63.f,.5f*sqrtf(dx*dx+dy*dy+dz*dz)));
                const auto& masks=lights.bins[i/32];
                assert(masks[bin(dx)][0] & masks[bin(dy)][1] & masks[bin(dz)][2] &
                       masks[radial][3] & (1u<<(i%32)));
            }
        }
    }
    // The 96 incoming streams no longer consume the capacity for stable
    // bulbs that drop out of the high-detail geometry.
    FixtureHistory retained;
    const float origin[3]{};
    SceneDrawCmd lamp{};
    for (int frame=0;frame<10;++frame) {
        retained.begin(frame*50.,origin);
        for (unsigned i=0;i<96;++i) {
            lamp.object_id=i+1;
            FluidSource bulb=bank[i+96];
            bulb.a[2]=bulb.b[2]=30;
            retained.record(lamp,bulb);
        }
    }
    retained.begin(500.,origin);
    unsigned count=kMaxFluids;
    retained.append({},bank,count,kMaxFluids);
    assert(count==192 && WorldFluids(bank,count,eye).count==192);
    // A missing bank with many hash collisions must honor explicit off
    // states without touching unrelated fixtures or retaining moving props.
    std::vector<SceneDrawCmd> off(kMaxDrawCommands);
    for (unsigned i=0;i<off.size();++i) {
        auto& d=off[i];
        d.object_id=(i%96)+1;
        if (i>=96 && d.object_id>31) {
            d.object_id-=31;
            d.start_index=1; // unequal full keys in the same bucket
        } else if (i>=96) d.start_index=128;
        d.blend=(i<96 && i%3==1);
        d.color_mask=(i<96 && i%3==2)?8:15;
    }
    retained.begin(550.,origin);
    count=0;
    retained.append(off,bank,count,0);
    assert(count==64);
    const float cut[3]{21,0,0};
    retained.begin(600.,cut);
    count=0;
    retained.append({},bank,count,0);
    assert(!count);
    printf("Short LOD gaps, motion, off states and cut passed at full draw capacity\n");
    printf("192 lights across 257 camera samples, 96 retained fixtures with full stream input\n");
}
