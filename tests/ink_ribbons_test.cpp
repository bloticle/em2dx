#include "render64/ink_ribbons.hpp"
#include <cassert>
#include <limits>
using namespace em2dx::render64::ink;
int main() {
    em2dx::render_ipc::SceneDrawCmd draw{};
    for (int i=0;i<3;i++) draw.ear_rows[i][i]=draw.world[5*i]=1;
    draw.ear_rows[3][3]=.25f;
    Strip s{};
    std::vector<XMFLOAT3> roots(strands,XMFLOAT3{.1f,1,0});
    using namespace em2dx::guardian;
    static_assert(guardianLevel(0)==0 && guardianLevel(guardianTag+7)==0);
    static_assert(guardianLevel(encodeGuardians(4,0x31))==0);
    static_assert(guardianLevel(encodeGuardians(3,0x32))==0);
    for(int n=0;n<=3;++n) {
        assert(guardianLevel(encodeGuardians(n,0x31))==n);
        assert(guardianLevel(encodeGuardians(n,0x33))==-n);
    }
    for (int hz:{30,60,120,144,240}) {
        History ramp;
        assert(ramp.build(roots,draw,0,s,encodeGuardians(3,0x33)));
        assert(s.point[0][10].w==-3.f);
        for (int i=1;i<=hz*2;++i) {
            assert(ramp.build(roots,draw,1.f/hz,s,encodeGuardians(3,0x31)));
            assert(std::abs(s.point[0][10].w-std::min(3.f,-3.f+4.f*i/hz))<.0001f);
        }
        assert(ramp.build(roots,draw,.125f,s,encodeGuardians(1,0x33)));
        assert(s.point[0][10].w==2.5f);
        assert(ramp.build(roots,draw,.3f,s));
        assert(s.point[0][10].w==0);
    }
    for (int hz:{30,60,120,144,240}) {
        for(int level=-3;level<=3;++level) {
            JumpSplash splash{};
            float y=0,dt=1.f/hz;
            auto sample=[&](float speed) {
                y+=dt*speed;
                return splash.update(dt,y,{0,y+1,0},float(level),false,s);
            };
            assert(!splash.update(dt,y,{0,1,0},float(level),true,s));
            for (int i=0;i<hz;i++) assert(!sample(i%12==1?6.f:0.f));
            unsigned peak=0;
            for (int i=0;i<hz/4;i++) peak=std::max(peak,sample(8.f));
            assert(peak==unsigned(15.f+level*2.5f+.5f) && splash.sequence==1);
            for (int i=0;i<hz/8;i++) sample(-4.f);
            for (int i=0;i<hz/4;i++) assert(sample(8.f)<=maxDrops);
            assert(splash.sequence==2);
            for (int i=0;i<hz;i++) sample(0);
            assert(!sample(0));
            assert(!splash.update(0,14,{0,15,0},0,true,s));
            assert(!splash.sequence && !splash.pending());
            // Controllers distinguish the second launch during ascent
            // from an uninterrupted climb, even with identical velocities.
            auto launch=[&](unsigned n,bool reset=false) {
                y+=dt*8;
                return splash.update(dt,y,{0,y+1,0},float(level),reset,s,0x4a530000u+n);
            };
            assert(!launch(0,true));
            for (int i=0;i<hz/2;++i) assert(!launch(0));
            for (int i=0;i<hz/4;++i) launch(1);
            assert(splash.sequence==1 && !splash.pending());
            for (int i=0;i<hz/4;++i) launch(2);
            assert(splash.sequence==2 && !splash.pending());
            assert(!launch(3,true) && !splash.sequence);
            for (unsigned n:{12u,12u,13u,13u})
                splash.update(dt,y,{0,y+1,0},float(level),false,s,0x4a540000u+n);
            assert(splash.sequence==1);
            // A held remote launch should finish the burst exactly once
            // even when the renderer presents extra paused frames.
            unsigned peakRemote=0;
            for (int i=0;i<hz/4;++i) {
                unsigned n=splash.update(dt,y,{0,y+1,0},float(level),false,s,0x4a54000d);
                unsigned paused=splash.update(0,y,{0,y+1,0},float(level),false,s,0x4a54000d);
                assert(n==paused);
                peakRemote=std::max(peakRemote,n);
                for (unsigned j=0;j<n;++j) {
                    assert(s.drops[j][0].w>0 && s.drops[j][1].y>0);
                }
            }
            assert(peakRemote==peak && splash.sequence==1);
            launch(4);
            assert(splash.sequence==1);

            // Start the second jump before the first emitter finishes.
            // By 220 ms even the shortest-lived drop is still alive.
            for (uint32_t tag:{0x4a530000u,0x4a540000u}) {
                // One snapshot covers both jumps, even across wrap. A
                // repeated or paused presentation cannot add extra drops.
                JumpSplash merged{};
                merged.update(0,0,{0,1,0},float(level),true,s,tag+65534);
                for (int frame=0;frame<3;++frame)
                    assert(!merged.update(0,0,{0,1,0},float(level),false,s,tag));
                unsigned visible=0;
                for (int frame=0;frame<(hz*22+99)/100;++frame) {
                    visible=merged.update(dt,0,{0,1,0},float(level),false,s,tag);
                    if ((frame+1)*dt<.092f) assert(merged.write<=peak);
                }
                assert(merged.sequence==2 && !merged.pending() && visible==2*peak);
                assert(merged.update(0,0,{0,1,0},float(level),false,s,tag+500)==visible);
                assert(merged.sequence==2 && !merged.pending());
                JumpSplash pair{};
                pair.update(0,0,{0,1,0},float(level),true,s,tag+65534);
                unsigned total=0;
                for (int frame=0;frame<hz*22/100;frame++) {
                    auto serial=tag+(frame<hz/20?65535u:0u);
                    total=pair.update(dt,0,{0,1,0},float(level),false,s,serial);
                }
                assert(pair.sequence==2 && !pair.pending() && total==2*peak && total<=maxDrops);
                for (unsigned j=0;j<total;j++) assert(s.drops[j][0].w>0 && s.drops[j][1].y>0);
            }
        }
    }
    // With a static launch there is no inherited movement. Compare the
    // same seeded droplet across all four menu controls and frame rates.
    for (int hz:{30,60,120,144,240}) {
        auto first=[&](unsigned setting,unsigned amount) {
            em2dx::tuning::Values v;
            v.strength[setting]=amount;
            em2dx::tuning::publish(v,v);
            JumpSplash jump;
            jump.update(0,0,{0,1,0},0,true,s,0x4a530000);
            for(int n=0;n<hz/5;++n)
                jump.update(1.f/hz,0,{0,1,0},0,false,s,0x4a530001);
            assert(jump.write==15);
            return jump.drops[0];
        };
        using namespace em2dx::tuning;
        const auto base=first(splashSize,50);
        for(unsigned key=splashSize;key<levelCount;++key) for(unsigned amount:{0u,100u}) {
            const auto d=first(key,amount);
            auto scale=[&](unsigned i){return i!=key?1.f:amount?1.5f:.5f;};
            assert(d.radius==base.radius*scale(splashSize));
            assert(d.life==base.life*scale(splashLife));
            assert(d.speed.y==base.speed.y*scale(splashLift));
            assert(std::abs(d.speed.x-base.speed.x*scale(splashSpread))<1e-6f);
            assert(std::abs(d.speed.z-base.speed.z*scale(splashSpread))<1e-6f);
            assert(!memcmp(&d.origin,&base.origin,sizeof(d.origin)));
        }
        publish(Values{},Values{});
    }
    History second;
    assert(second.build(roots,draw,0,s));
    assert(s.point[5][0].x==.35f && s.point[0][0].x==.1f);
    for (int hz:{30,60,120,144,240}) {
        History h;
        for (int i=0;i<=hz;i++) {
            draw.world[12]=float(i)/hz;
            assert(h.build(roots,draw,1.f/hz,s));
        }
        for (unsigned k=0;k<=steps;k++)
            assert(std::abs(s.point[15][k].x-(1.1f-k/60.f))<.00001f);
        draw.world[12]=10;
        assert(h.build(roots,draw,.01f,s) && s.point[1][steps].x==10.1f);
        draw.world[12]=10.25f;
        assert(h.build(roots,draw,.5f,s) && s.point[1][steps].x==10.35f);
    }
    assert(second.last[0].x==.1f);
    roots[0].y=std::numeric_limits<float>::quiet_NaN();
    assert(!second.build(roots,draw,.01f,s) && !second.valid);
    std::vector<Surface> surface;
    capture(roots,nullptr,56,5168,25344,surface);
    assert(roots.empty());
    std::vector<float> vertices(14*5169);
    capture(roots,vertices.data(),56,5169,25344,surface);
    assert(roots.empty() && surface.empty());
    // Exercise the actual capture path, including both ear palettes and
    // animation updates to the normals at unchanged attachment points.
    vertices[1444*14+6]=.270305f;vertices[1585*14+6]=.237152f;
    vertices[3530*14+6]=.602726f;vertices[4538*14+7]=.501522f;
    for (int i=0;i<5169;++i) {
        auto v=vertices.data()+i*14;
        v[0]=float(i);v[4]=1;v[8]=1;
        v[9]=i<1500?1.f:i<1600?.498039f:0;
        v[12]=-1;v[13]=2;
    }
    capture(roots,vertices.data(),56,5169,25344,surface);
    assert(roots.size()==strands && surface.size()==strands);
    assert(roots[5].x==roots[8].x && roots[14].x==3642 && roots[15].x==4650);
    for (auto& site:surface)
        assert(site.normal.y==1 && site.tangent.x==1 && site.tangent.w==-1);
    vertices[3642*14+4]=-1;
    capture(roots,vertices.data(),56,5169,25344,surface);
    assert(surface[14].normal.y==-1 && surface[15].normal.y==1);
    vertices[3558*14+9]=1;
    capture(roots,vertices.data(),56,5169,25344,surface);
    assert(roots.empty() && surface.empty());
}
