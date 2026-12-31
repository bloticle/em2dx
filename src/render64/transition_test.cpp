#include "live_renderer.hpp"
#include "surface_bindings.hpp"
#include "completion_wait.hpp"
#include "../fixes/native_light.hpp"
#include "mesh_normals.hpp"
#include "bounce_frustum.hpp"
#include "../fixes/retail_shaders.hpp"
#include "transition_pair.hpp"
#include "sketch_history.hpp"
#include <d3dcompiler.h>
#include <array>
#include <dxgi1_6.h>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>
#include <thread>
#include <fstream>

using Microsoft::WRL::ComPtr;
using namespace em2dx::render_ipc;
using namespace em2dx::render64;

// No HWND, physical adapter, game process or shared production mappings.
// Compare actual rasterized pixels against the compiled game's mask equations.
int test_transitions(ID3DBlob* vs,ID3DBlob* ps,const char* samples) {
    for (UINT af:{1u,2u,4u,8u,16u}) {
        D3D12_STATIC_SAMPLER_DESC samplers[8]{};
        bindings::init_samplers(samplers,af);
        for (UINT i=0;i<8;++i) {
            auto filter=i>=4?D3D12_FILTER_MIN_MAG_MIP_POINT:
                af==1?D3D12_FILTER_MIN_MAG_MIP_LINEAR:D3D12_FILTER_ANISOTROPIC;
            if (samplers[i].Filter!=filter || samplers[i].MaxAnisotropy!=(i>=4?1:af) ||
                samplers[i].ShaderRegister!=i) return 249;
        }
    }
    puts("Five world texture filter settings and point sampler isolation passed");
    {
        // The final live slot may be an outgoing light. Exercise each
        // position, including slots that only exist during a handoff.
        using Mode=bindings::SceneryLights;
        bindings::WorldLighting scene{};
        if (scene.sceneryLights()!=Mode::General) return 252;
        auto& key=scene.sources[0];
        LightSelection lights;
        lights.resolve(scene);
        if (key.vector.w!=3 || key.energy.w!=1 || scene.sceneryLights()!=Mode::Key) return 250;
        // Each fast path must accept only the light lists it implements.
        // Check camera-local fallbacks while a pane, stream, or furnace enters.
        for (auto mode:{Mode::Key,Mode::Point,Mode::General}) {
            const auto simple=mode==Mode::Key?Mode::Day:mode==Mode::Point?Mode::PointOnly:Mode::Mixed;
            if (scene.specialize(mode,0)!=simple || scene.specialize(mode,1)!=mode) return 271;
            scene.windows[0].center.w=2;
            if (scene.specialize(mode,0)!=Mode::Window || scene.specialize(mode,1)!=Mode::General) return 272;
            scene.furnace.x=9.8f;
            if (scene.specialize(mode,0)!=Mode::General) return 273;
            scene.windows[0]={};
            if (scene.specialize(mode,3)!=(mode==Mode::Point?Mode::Point:Mode::General)) return 274;
            scene.furnace={};
        }
        // The moment an arc, socket or separate room light joins the
        // submitted list, restore the shader that includes its contribution.
        if (scene.specialize(Mode::General,72,true)!=Mode::Tubes ||
            scene.specialize(Mode::General,72,false)!=Mode::General ||
            scene.specialize(Mode::General,0,true)!=Mode::Mixed) return 277;
        scene.windows[0].center.w=1;
        if (scene.specialize(Mode::General,72,true)!=Mode::General) return 278;
        scene.windows[0]={}; scene.furnace.x=1;
        if (scene.specialize(Mode::General,72,true)!=Mode::General) return 279;
        scene.furnace={};
        for (unsigned i:{1u,2u}) {
            key.reserved[i]=1;
            if (scene.specialize(Mode::Key,0)!=Mode::KeyCrystals || scene.specialize(Mode::Key,1)!=Mode::Key) return 275;
            scene.windows[0].center.w=1;
            if (scene.specialize(Mode::Key,0)!=Mode::General) return 276;
            scene.windows[0]={}; key.reserved[i]=0;
        }
        lights.offer({{0,1,0,3},{1,1,1,0}},1);
        lights.resolve(scene);
        if (key.energy.w!=0 || key.vector.y!=1) return 251;
        for (unsigned i=1;i<15;++i) {
            auto& light=scene.sources[i];
            light.vector.w=5;
            light.cone.w=0;
            light.falloff.w=28;
            key.reserved[0]|=1u<<i;
            if (scene.sceneryLights()!=Mode::Point) return 253;
            for (unsigned special:{1u,2u}) {
                key.reserved[special]=1;
                if (scene.sceneryLights()!=Mode::General) return 254;
                key.reserved[special]=0;
                light.falloff.w=27.99f;
                if (scene.sceneryLights()!=Mode::Point) return 255;
            }
            for (float type:{2.f,3.f,4.f,6.f}) {
                light.vector.w=type;
                if (scene.sceneryLights()!=Mode::General) return 258;
            }
            light.vector.w=5;
        }
        puts("Synthetic and native daylight, scenery light selection in all 14 handoff slots passed");
    }
    {
        // Test every slab boundary, the overflows, near-tangencies and full
        // crossfade slots against the finite direct and air support volumes.
        bindings::WorldLighting scene{};
        scene.eye={-76.5f,5,180,1};
        auto& e=scene.sources;
        e[0].vector.w=3;
        for (int i=1;i<=14;++i) {
            e[i].vector={scene.eye.x+11*i-82,scene.eye.y+(i%3)*5-4,scene.eye.z+39-6*i,5};
            e[i].cone.w=i==4?0.f:-1.f;
            e[i].falloff.w=i==4?12.f:28.f;
        }
        e[3].vector.w=4;
        e[3].cone.w=10;
        const bindings::WorldClusters bins(scene,true),mixed(scene,false);
        auto lookup=[](const bindings::WorldClusters& b,float x,float y,float z) {
            auto index=[](float value) {
                return value<0?0:value>=63?63:int(value);
            };
            const float d=sqrtf(x*x+y*y+z*z), s=d?32/d:0;
            auto xyz=[&](float scale) {
                return b.mask[index(x*scale+32)][0]&b.mask[index(y*scale+32)][1]&b.mask[index(z*scale+32)][2];
            };
            return ((xyz(.5f)&32767u)|(xyz(s)&0x7fff0000u)) & b.mask[index(d*.5f)][3];
        };
        unsigned direct=0,air=0,culled=0;
        for (int ix=-52;ix<=52;++ix) for (int iy=-7;iy<=7;++iy) for (int iz=-30;iz<=30;++iz) {
            const float x=2.f*ix,y=2.f*iy,z=2.f*iz;
            const auto mask=lookup(bins,x,y,z);
            if ((mask&9)!=9 || (lookup(mixed,x,y,z)&32767)!=32767) return 245;
            for (int i=1;i<=14;++i) {
                if (i==3) continue;
                const float u=e[i].vector.x-scene.eye.x,v=e[i].vector.y-scene.eye.y,w=e[i].vector.z-scene.eye.z;
                const float rad=i==4?17:16.8f;
                if ((u-x)*(u-x)+(v-y)*(v-y)+(w-z)*(w-z)<rad*rad) {
                    if (!(mask&(1u<<i))) return 246;
                    ++direct;
                }
                if (!(mask&(1u<<i))) ++culled;
                if (i==4) continue;
                const float sq=x*x+y*y+z*z;
                float t=sq?(u*x+v*y+w*z)/sq:0;
                t=t<0?0:t>1?1:t;
                if ((u-t*x)*(u-t*x)+(v-t*y)*(v-t*y)+(w-t*z)*(w-t*z)<36) {
                    if (!(mask&(65536u<<i))) return 247;
                    ++air;
                }
            }
        }
        if (!air || !direct || !culled) return 248;
        printf("Light clusters: direct=%u air=%u culled=%u\n",direct,air,culled);
    }
    {
        using namespace DirectX;
        BounceFrustum view(XMMatrixTranslation(-10,0,0)*XMMatrixPerspectiveFovLH(XM_PIDIV2,1,1,40));
        const float nearEdge=view.influence(10,0,0,10);
        const float behind=view.influence(10,0,-3,10);
        if (view.influence(10,0,10,10)!=1 || view.influence(10,0,-7,10)!=0 ||
            !(nearEdge<1 && nearEdge>behind && behind>0) ||
            view.influence(10,0,50,10)!=0 || view.influence(30,0,5,10)!=0 ||
            view.influence(10,20,5,10)!=0 || view.influence(16,0,5,10)<=0) return 219;
        printf("Bounce frustum: visible, overlapping, behind, side and far sources passed\n");
    }
    {
        std::vector<LiveVertex> v(6);
        v[0].pos=v[4].pos={0,0,0}; v[1].pos=v[3].pos={0,1,0};
        v[2].pos={-1,0,0}; v[5].pos={.8f,0,.6f};
        v[4].uv={1,0};
        for(unsigned i=0;i<3;++i) {v[i].nrm={0,0,1};v[i+3].nrm={-.6f,0,.8f};}
        uint16_t ids[]={0,1,2,3,4,5};
        auto run=[&]{return repair_normals(v,reinterpret_cast<uint8_t*>(ids),6,false,true);};
        // Authored seams are separate from missing-normal reconstruction.
        for (bool wide:{false,true}) {
            uint8_t rows[6*72]{},indices[36]{};
            auto seam=v;
            for (unsigned k=0;k<9;++k) {
                unsigned num=k%6;
                memcpy(indices+k*(wide?4:2),&num,wide?4:2);
            }
            auto check=[&](unsigned count,bool join){
                for (unsigned k=0;k<6;++k) memcpy(rows+k*72,&seam[k],sizeof(LiveVertex));
                std::vector<NormalPatch> result;
                unsigned changed=soften_static_seams(rows,6,indices,count,wide,result);
                if (!join) return !changed && result.empty();
                if (changed!=4 || result.size()!=4) return false;
                uint8_t copied[10*72]{};
                const uint32_t dup[]={4,2,0,4};
                copy_static_stream(copied,rows,sizeof(rows),result,dup);
                float x;
                memcpy(&x,copied+12,4);
                for (unsigned k=0;k<10;++k) {
                    unsigned id=k<6?k:dup[k-6];
                    auto* dst=copied+k*72;
                    auto* src=rows+id*72;
                    if (memcmp(dst,src,12) || memcmp(dst+24,src+24,48)) return false;
                    if (id==2 || id==5) {
                        if (memcmp(dst+12,src+12,12)) return false;
                    } else if (memcmp(dst+12,copied+12,12)) return false;
                }
                // The pool has unused rows on both sides. Verify both
                // a compact upload and promotion back to full source IDs.
                uint8_t pool[14*72]{},expanded[14*72]{},trimmed[6*72]{},shifted[24]{};
                memcpy(pool+5*72,rows,sizeof(rows));
                for (unsigned k=0;k<6;++k) {
                    unsigned num=k+5;
                    memcpy(shifted+k*(wide?4:2),&num,wide?4:2);
                }
                auto range=static_span(shifted,6,wide,14);
                if (range.first!=5 || range.count!=6) return false;
                result.clear();
                if (soften_static_seams(pool+5*72,6,shifted,6,wide,result,5)!=4) return false;
                copy_static_stream(trimmed,pool+5*72,sizeof(trimmed),result,{},5);
                copy_static_stream(expanded,pool,sizeof(pool),result);
                if (memcmp(trimmed,copied,sizeof(trimmed)) ||
                    memcmp(expanded+5*72,copied,sizeof(trimmed)) ||
                    memcmp(expanded,pool,5*72) || memcmp(expanded+11*72,pool+11*72,3*72)) return false;
                unsigned invalid=14;
                memcpy(shifted,&invalid,wide?4:2);
                auto rejected=static_span(shifted,6,wide,14);
                return rejected.first==0 && rejected.count==14 && fabsf(x+.173648f)<.0001f;
            };
            if (!check(6,false)) return 231;
            seam[5].pos={.9396926f,0,.3420201f};
            for (unsigned k=3;k<6;++k) seam[k].nrm={-.3420201f,0,.9396926f};
            if (!check(6,true) || !check(9,false)) return 232;
            seam[5].pos={0,0,1};
            if (!check(6,false)) return 233;
            seam[5].pos={.9396926f,0,.3420201f};
            seam[3].pos.y=1.01f;
            if (!check(6,false)) return 234;
        }
        printf("Static seams: 16/32-bit compact and promoted streams, curve, crease, point and nonmanifold edges passed\n");
        auto orig=v;
        if (run()!=0 || v[0].nrm.x!=0 || v[4].nrm.x!=-.6f) return 197;
        for(auto& x:v) x.nrm={};
        if (run()!=6 || fabsf(v[0].nrm.x+.31622777f)>.0001f ||
            v[0].nrm.x!=v[4].nrm.x || v[4].uv.x!=1 || v[0].uv.x!=0) return 188;
        // Same two triangles in a much larger, rebased vertex buffer.
        // Unused positions must not enter the seam hash or affect the result.
        for (bool wide:{false,true}) {
            std::vector<LiveVertex> sparse(4041);
            unsigned char ib[24]{};
            for (uint32_t k=0;k<6;++k) {
                sparse[k+31].pos=orig[k].pos;
                unsigned raw=k+50;
                memcpy(ib+k*(wide?4:2),&raw,wide?4:2);
            }
            auto pool=sparse;
            pool.front().nrm={0,0,-1};
            unsigned char local[24]{};
            for (uint32_t k=0;k<6;++k) {
                uint32_t raw=k+31;
                memcpy(local+k*(wide?4:2),&raw,wide?4:2);
            }
            if (repair_normals(pool,local,6,wide,true)!=6 ||
                pool.front().nrm.z!=-1 || pool.back().nrm.y!=1 || pool[30].nrm.y!=1) return 235;
            for (unsigned k=0;k<6;++k)
                if (memcmp(&v[k].nrm,&pool[31+k].nrm,sizeof(v[k].nrm))) return 236;
            if (repair_normals(sparse,ib,6,wide,true,-19)!=6) return 220;
            for (unsigned k=0;k<6;++k)
                if (memcmp(&v[k].nrm,&sparse[31+k].nrm,sizeof(v[k].nrm))) return 221;
        }
        printf("Sparse normal repair: 16/32-bit rebased seams match compact mesh\n");
        v=orig; v[5].pos={0,0,1};
        for(auto& x:v) x.nrm={};
        if (run()!=6 || v[0].nrm.z<.999f || v[4].nrm.x>-.999f) return 189;
        v=orig; v[3].pos={0,1.1f,0};
        for(auto& x:v) x.nrm={};
        if (run()!=6 || v[0].nrm.z<.999f) return 190;
        v=orig; for(auto& x:v) x.nrm={};
        uint32_t reversed[]={1,0,5,0,1,2,0,0,1,0,1,999};
        repair_normals(v,reinterpret_cast<uint8_t*>(reversed),12,true,false);
        if (fabsf(v[0].nrm.x+.31622777f)>.0001f) return 191;
        printf("Normals: curved seam, hard edge, isolated point, missing normals and invalid triangles PASS\n");
    }
    {
        // Overlapping chain, tied candidates, competing key and ambient.
        // B is weaker than A but stronger than C. A and C must both survive.
        LightSelection selection;
        bindings::WorldLighting reference{};
        unsigned order[]={0,1,2,3,4,5,6,7};
        unsigned trials=0;
        do {
            selection.clear();
            for (auto i:order) {
                const float type=i<4?5.f:i<6?3.f:1.f;
                const float score=i==0?3.f:i==1?2.f:1.f;
                selection.offer({{6.f*i,1,0,type},{1,float(i),0,0},{0,0,0,28},{0,0,0,-1}},score);
            }
            bindings::WorldLighting result{};
            selection.resolve(result);
            if (!trials) reference=result;
            if (memcmp(reference.sources,result.sources,sizeof(result.sources)) ||
                memcmp(&reference.ambient,&result.ambient,sizeof(result.ambient)) ||
                result.sources[1].vector.x!=0 || !result.sources[2].vector.w ||
                result.sources[3].vector.w) return 224;
            ++trials;
        } while (std::next_permutation(order,order+8));
        printf("Light selection: %u permutations matched\n",trials);
    }
    {
        // Synthetic Win32 records exercise the same capture function as
        // the hook, including the shadow variants of each native light.
        for (unsigned type=0;type<=8;++type) {
            unsigned char data[0x164]{};
            data[0xc4]=1; data[0xc5]=static_cast<unsigned char>(type);
            auto set=[&](unsigned at,float value){std::memcpy(data+at,&value,4);};
            set(0xf8,.5f); set(0xfc,.25f); set(0x108,1);
            set(0x130,1); set(0x13c,2); set(0x150,2); set(0x154,.5f); set(0x158,.75f);
            SceneDrawCmd draw{};
            em2dx::scene::capture_light(data,0xfeed1234,draw);
            if(type==1 || type==8) {
                if(draw.surface.light_count) return 227;
                continue;
            }
            auto e=bindings::WorldEmitter::from_native(draw.surface.lights[0],draw.native_cone(0));
            if(draw.surface.light_count!=1 || e.vector.w!=(type==0?1:type>=5?type-3:type) ||
               e.energy.x!=(type==0?.125f:.5f)) return 227;
            if(e.vector.w==4 && (e.cone.x!=1 || e.cone.w!=4 || e.energy.w!=.5f ||
               e.node!=0xfeed1234 || e.falloff.w!=2)) return 227;
            if(type==0) {
                LightSelection selection;
                selection.offer(e,.125f);
                bindings::WorldLighting scene{};
                selection.resolve(scene);
                if(scene.ambient.x!=.125f) return 227;
            }
        }
        printf("Native capture: ambient, point, directional, spot and shadow variants matched\n");
        // Keep seven equal emitters in view, then replace all of them.
        // Energy must transfer to the new positions without an all-dark frame.
        unsigned bad=0;
        for (unsigned hz:{30u,60u,120u,144u,240u}) {
            BounceHistory history{};
            float low=7,high=7;
            double first=0,settled=0;
            for (unsigned frame=0;frame<=hz;++frame) {
                bindings::WorldLighting s{};
                for (unsigned i=1;i<=7;++i)
                    s.sources[i]={{10.f*i,0.f,frame?10.f:0.f,5.f},{1,.5f,.25f,0},{0,0,0,28},{0,0,0,-1}};
                const double elapsed=1000.*frame/hz;
                stabilize_bounce(s,history,1000.+elapsed);
                float sum=0,replacement=0;
                for (auto& e:s.sources) if (e.vector.w) {
                    float power=e.energy.x*s.intensity[&e-s.sources].value;
                    sum+=power;
                    if (e.vector.z==10.f) replacement+=power;
                    else if (e.vector.z!=0.f) ++bad;
                }
                low=(std::min)(low,sum); high=(std::max)(high,sum);
                if (!first && replacement>0) first=elapsed;
                if (!settled && replacement>=6.9999f) settled=elapsed;
            }
            printf("Light turnover %u Hz: energy %.5f..%.5f first %.2f ms full %.2f ms\n",
                   hz,low,high,first,settled);
            if (low<6.999f || high>7.001f || !first || first>34 || !settled || settled>240) ++bad;
        }
        // Pan back mid-fade, lose a baked light for a short interval,
        // then make a hard camera cut and check that no stale light survives.
        BounceHistory history{};
        auto sample=[&](double time,float x,float eye=0.f) {
            bindings::WorldLighting s{};
            s.eye.x=eye;
            if (x) for (unsigned i=1;i<=7;++i)
                s.sources[i]={{x,10.f*i,0,5},{9,1,1,0},{0,0,0,28},{0,0,0,-1}};
            stabilize_bounce(s,history,time);
            float total=0,second=0;
            for (unsigned i=1;i<15;++i) if (s.sources[i].vector.w) {
                if (s.sources[i].energy.x!=9) ++bad;
                total+=s.intensity[i].value;
                if (s.sources[i].vector.x==2) second+=s.intensity[i].value;
            }
            if (fabsf(total-7)>1e-4f) ++bad;
            return second;
        };
        sample(1000,1);
        float firstStep=sample(1040,2);
        if (firstStep<=0 || sample(1080,2)<=firstStep ||
            fabsf(sample(1120,1)-firstStep)>1e-4f) ++bad;
        for (unsigned i=0;i<60;++i) sample(1160+10*i,i%2?2.f:1.f);
        if (sample(1760,2,25)!=7 || sample(1960,0,25)!=7 ||
            sample(2500,1,25)!=0) ++bad;
        printf("Light turnover reversal, dropout and cuts: %u failures\n",bad);
        // A returns while its replacement B remains visible. C drops
        // out instead. Neither A nor B should lose energy during this pan.
        for (unsigned hz:{30u,60u,120u,144u,240u}) {
            BounceHistory pan{};
            float lastA=0,lastB=0,low=1,start=0;
            unsigned dips=0;
            for (unsigned frame=0;frame<=hz;++frame) {
                bindings::WorldLighting s{};
                bool both=frame*1000>=80*hz;
                for (unsigned i=1;i<=7;++i) {
                    float x=i==1?(frame?80.f:10.f):(i==2 && both?10.f:10.f*i);
                    s.sources[i]={{x,0,0,5},{1,.5f,.25f,0},{0,0,0,28},{0,0,0,-1}};
                }
                stabilize_bounce(s,pan,1000.+1000.*frame/hz);
                float a=0,b=0,total=0;
                for(unsigned i=1;i<15;++i) if (s.sources[i].vector.w) {
                    float power=s.intensity[i].value;
                    total+=power;
                    if(s.sources[i].vector.x==10) a+=power;
                    if(s.sources[i].vector.x==80) b+=power;
                }
                if (fabsf(total-7)>1e-4f || a>1.00001f || b>1.00001f) ++bad;
                if (both) {
                    if (!start) start=lastA;
                    low=(std::min)(low,a);
                    if (a+.00001f<lastA || b+.00001f<lastB) ++dips;
                    if (frame*1000>320*hz && (a<.9999f || b<.9999f)) ++bad;
                }
                lastA=a; lastB=b;
            }
            printf("Light return %u Hz: prior %.5f minimum %.5f dips %u\n",hz,start,low,dips);
            bad+=dips;
        }
        // More than 14 possible sources, with the visible seven changing
        // before the previous set has finished fading. Then hold on a third set.
        for (unsigned hz:{30u,60u,120u,144u,240u}) {
            BounceHistory sweep{};
            float peak=0,drift=0;
            unsigned settled=0;
            for (unsigned frame=0;frame<3*hz;++frame) {
                bindings::WorldLighting s{};
                const unsigned base=frame<2*hz?((frame*73/hz)*5)%21:21;
                for (unsigned i=1;i<=7;++i) {
                    unsigned id=base==21?21+i:1+(base+i-1)%21;
                    s.sources[i]={{float(10*id),0,0,5},{1,.5f,.25f,0},{0,0,0,28},{0,0,0,-1}};
                }
                stabilize_bounce(s,sweep,1000.+1000.*frame/hz);
                float total=0,finalSet=0;
                unsigned ids=0;
                for (unsigned i=1;i<15;++i) if (s.sources[i].vector.w) {
                    unsigned id=unsigned(s.sources[i].vector.x/10);
                    if (id<1 || id>28 || (ids&(1u<<id))) { ++bad; continue; }
                    ids|=1u<<id;
                    float power=s.intensity[i].value;
                    if (!(power>0 && power<=1)) ++bad;
                    total+=power;
                    if (id>21) finalSet+=power;
                }
                drift=(std::max)(drift,fabsf(total-7));
                peak=(std::max)(peak,finalSet);
                if (finalSet>6.9999f && !settled) settled=frame-2*hz;
            }
            printf("Light sweep %u Hz: drift %.7f settled %.2f ms\n",hz,drift,1000.*settled/hz);
            if (drift>.0001f || !settled || 1000.*settled/hz>450 || peak<6.9999f) ++bad;
        }
        // A short point or spot effect can push the seventh room light
        // out of selection. The effect ends before the room sample returns.
        for (unsigned hz:{30u,60u,120u,144u,240u}) {
            unsigned cases=0;
            float over=0,late=0,stale=0;
            for (float type:{2.f,4.f,5.f,6.f})
            for (unsigned duration:{1u,hz/10,hz/3})
            for (bool restore:{false,true}) {
                BounceHistory pulse{};
                float last=0;
                for (unsigned frame=0;frame<=hz*2;++frame) {
                    bindings::WorldLighting s{};
                    const double age=(double(frame)-duration)*1000./hz;
                    const bool on=frame && frame<=duration;
                    if (age<800) {
                        for (unsigned i=1;i<=6;++i)
                            s.sources[i]={{10.f*i,0,0,5},{1,1,1,0},{0,0,0,28},{0,0,0,-1}};
                        if (!frame || (restore && age>=80))
                            s.sources[7]={{70,0,0,5},{1,1,1,0},{0,0,0,28},{0,0,0,-1}};
                        if (on) s.sources[7]={{80,0,0,type},{1,1,1,0},{1,0,0,14},{0,0,-1,4}};
                    }
                    stabilize_bounce(s,pulse,1000.+1000.*frame/hz);
                    float effect=0,total=0;
                    for(unsigned i=1;i<15;++i) if(s.sources[i].vector.w) {
                        total+=s.intensity[i].value;
                        if (s.sources[i].vector.x==80) effect+=s.intensity[i].value;
                    }
                    if (on && !(effect>0)) ++bad;
                    if (age>0) over=(std::max)(over,effect-last);
                    if (age>=185) late=(std::max)(late,effect);
                    if (age>=1500) stale=(std::max)(stale,total);
                    if (age>=400 && age<800 && restore && fabsf(total-7)>.0001f) ++bad;
                    last=effect;
                }
                ++cases;
            }
            printf("Light pulse %u Hz: %u cases rise %.6f late %.6f stale %.6f\n",
                   hz,cases,over,late,stale);
            if (over>.00001f || late>.00001f || stale>.00001f) ++bad;
        }
        // At 100 ms all frame rates must spend exactly 60 ms fading.
        // Also exercise the outgoing path with a fully lit room replacement.
        for(unsigned hz:{30u,60u,120u,144u,240u}) {
            for(unsigned replacement:{0u,1u,2u}) {
                BounceHistory history{};
                double elapsed=0;
                float drift=0;
                for(unsigned frame=0;frame<=hz/2;++frame) {
                    bindings::WorldLighting s{};
                    for(unsigned i=1;i<=6;++i)
                        s.sources[i]={{10.f*i,0,frame && replacement==2?10.f:0.f,5},
                                      {1,1,1,0},{0,0,0,28},{0,0,0,-1}};
                    if(!frame) s.sources[7]={{80,0,0,6},{1,1,1,0},{1,0,0,14},{0,0,-1,4}};
                    else if(replacement) s.sources[7]={{70,0,0,5},{1,1,1,0},{0,0,0,28},{0,0,0,-1}};
                    if (frame) {
                        double next=elapsed+1000./hz;
                        elapsed=elapsed<100 && next>=99.999999?100:next;
                    }
                    stabilize_bounce(s,history,1000.+elapsed);
                    float effect=0,total=0;
                    for(unsigned i=1;i<15;++i) if(s.sources[i].vector.w) {
                        total+=s.intensity[i].value;
                        if (s.sources[i].vector.x==80) effect+=s.intensity[i].value;
                    }
                    if(replacement) drift=(std::max)(drift,fabsf(total-7));
                    if(!replacement && elapsed==100) {
                        constexpr float t=85.f/145.f;
                        drift=fabsf(effect-t*t*(3-2*t));
                    }
                    if(elapsed>=185 && effect>.00001f) ++bad;
                }
                printf("Light lifetime %u Hz replacement %u error %.7f\n",hz,unsigned(replacement),drift);
                if(drift>.0001f) ++bad;
            }
        }
        // Two real scene lights cross at the same point and swap ranking.
        // Position and color must stay attached to each source through a hitch.
        for (unsigned hz:{30u,60u,120u,144u,240u}) {
            unsigned misses=0,ghosts=0,tinted=0;
            for (unsigned type:{2u,4u}) {
                BounceHistory history{};
                for (unsigned frame=0;frame<=hz;++frame) {
                    LightSelection selection;
                    const float x=48.f*(float(frame)/hz-.5f)+(frame>3*hz/4?5.f:0.f);
                    for(unsigned n=0;n<2;++n) {
                        em2dx::render_ipc::SceneLight source{{n?-x:x,0,0,float(type)},
                            {float(!n),0,float(n),0},{1,0,.1f,0}};
                        source.set_node_id(0xfabc0000u+12+n);
                        auto e=bindings::WorldEmitter::from_native(source);
                        if (e.node!=0xfabc0000u+12+n) ++bad;
                        selection.offer(e,1.f+float(n^(frame&1)));
                        selection.offer(e,1.f);
                    }
                    bindings::WorldLighting s{};
                    selection.resolve(s);
                    stabilize_bounce(s,history,1000.+1000.*frame/hz+(frame>3*hz/4?100.:0.));
                    unsigned count=0;
                    for(unsigned i=1;i<15;++i) if(s.sources[i].vector.w) {
                        auto& light=s.sources[i];
                        bool blue=light.node==0xfabc000du;
                        if(light.vector.x!=(blue?-x:x) || s.intensity[i].value<.99999f) ++ghosts;
                        if(light.energy.x!=float(!blue) || light.energy.z!=float(blue)) ++tinted;
                        ++count;
                    }
                    if(count!=2) ++misses;
                }
            }
            printf("Light motion %u Hz: wrong counts %u ghosts %u tinted %u\n",hz,misses,ghosts,tinted);
            bad+=misses+ghosts+tinted;
        }
        // A prop pass also reports the red point without its node ID.
        // Reconcile the duplicate even if it wins the initial ranking.
        for(float score:{.5f,1.f,2.f}) {
            LightSelection selection;
            selection.offer({{2,3,4,2},{1,0,0,0},{},{},12},1);
            selection.offer({{2,3,4,2},{0,0,1,0},{},{},13},1);
            selection.offer({{2,3,4,5},{1,0,0,0}},score);
            bindings::WorldLighting result{};
            selection.resolve(result);
            if(score<=1 && (!result.sources[1].has_node() || !result.sources[2].has_node())) ++bad;
            if(result.sources[3].vector.w ||
               result.sources[1].energy.x+result.sources[2].energy.x!=1 ||
               result.sources[1].energy.z+result.sources[2].energy.z!=1) ++bad;
        }
        // Follow one point and two crossing spots across native-only,
        // prop-only and combined submissions, with opposite array orders.
        unsigned propFrames=0;
        for(unsigned hz:{30u,60u,120u,144u,240u}) {
            BounceHistory tracked{};
            for(unsigned frame=0;frame<=hz;++frame) {
                SceneSurface native{};
                native.light_count=3;
                SceneDrawCmd prop{};
                auto& s=prop.surface;
                s.light_count=3; s.shader_flags=kProp|4096;
                s.harmonics[8][3]=1;
                const float x=48.f*(float(frame)/hz-.5f);
                for (unsigned i=0;i<3;++i) {
                    auto& l=native.lights[2-i];
                    l.vector[3]=i?4.f:2.f;
                    l.vector[0]=i==2?-x:x;
                    l.color[i]=1;
                    l.set_node_id(0xfedc0010u+i);
                    if (!i) {
                        s.harmonics[0][3]=x;
                        s.harmonics[6][3]=12;
                        s.lights[3].vector[3]=1;
                    } else {
                        auto& spot=prop.spot[i-1];
                        spot.position[0]=l.vector[0]; spot.position[3]=.75f;
                        spot.color[i]=1; spot.direction[2]=-1; spot.direction[3]=4;
                        spot.attenuation[3]=10;
                    }
                }
                em2dx::scene::attach_prop_nodes(prop,native);
                if (s.harmonics[8][3]!=1) ++bad;
                LightSelection selection;
                for (unsigned i=0;i<3;++i) {
                    const auto raw=bindings::WorldEmitter::from_native(native.lights[2-i]);
                    const auto packed=bindings::WorldEmitter::from_prop(prop,i);
                    if (!packed.same_node(raw) || packed.falloff.w!=(i?10:12)) ++bad;
                    if(frame%3!=1) selection.offer(raw,1);
                    if(frame%3!=0) selection.offer(packed,1);
                }
                bindings::WorldLighting world{};
                selection.resolve(world);
                stabilize_bounce(world,tracked,1000.+frame*1000./hz);
                unsigned found=0;
                for(unsigned i=1;i<15;++i) if(world.sources[i].vector.w) {
                    const auto& e=world.sources[i];
                    for(unsigned j=0;j<3;++j) {
                        const auto raw=bindings::WorldEmitter::from_native(native.lights[2-j]);
                        if (!e.same_node(raw)) continue;
                        if (e.vector.x!=raw.vector.x || world.intensity[i].value!=1 ||
                            e.energy.x!=raw.energy.x || e.energy.y!=raw.energy.y ||
                            e.energy.z!=raw.energy.z || (found&(1u<<j))) ++bad;
                        if (j && frame%3 && (e.vector.w!=6 || e.energy.w!=.75f ||
                            e.cone.z!=-1 || e.cone.w!=4)) ++bad;
                        found|=1u<<j;
                    }
                }
                if(found!=7 || world.sources[4].vector.w) ++bad;
                ++propFrames;
            }
        }
        SceneDrawCmd ambiguous{};
        ambiguous.surface.shader_flags=kProp;
        ambiguous.surface.light_count=2;
        SceneSurface duplicate{};
        duplicate.light_count=2;
        for(unsigned i=0;i<2;++i) {
            duplicate.lights[i].vector[3]=4;
            duplicate.lights[i].set_node_id(100+i);
        }
        em2dx::scene::attach_prop_nodes(ambiguous,duplicate);
        if (ambiguous.spot[0].node_id()) ++bad;
        printf("Prop nodes: %u mixed frames, %u failures\n",propFrames,bad);
        if (bad) return 225;
    }
    std::ofstream output;
    if (samples) {
        output.open(samples);
        if (!output) return 55;
        output<<"program,variant,reverse,step,band,rgba\n";
    }
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC desc{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
        FAILED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))) ||
        FAILED(device->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue)))) {
        fprintf(stderr,"D3D12 WARP initialization failed\n");
        return 10;
    }
    ShmTransport shm;
    AssetArenaHandle geometry;
    TexArenaHandle textures;
    const auto prefix=L"Local\\EM2DX_Test_"+std::to_wstring(GetCurrentProcessId());
    if (!shm.create_or_open((prefix+L"_scene").c_str()) ||
        !geometry.open_or_create((prefix+L"_geometry").c_str()) ||
        !textures.open_or_create((prefix+L"_textures").c_str())) return 11;
    // Simulate a late event from a timed-out effect while the next draw
    // is waiting. The stale event must neither win nor end the new wait.
    shm.respond(1,true);
    std::thread helper([&] {
        Sleep(8);
        shm.respond(2,true);
    });
    const bool received=shm.await_response(2,500);
    helper.join();
    if (!received) return 18;
    shm.respond(3,false);
    if (shm.await_response(3,500)) return 19;
    shm.respond(3,true);
    if (shm.await_response(4,2)) return 20;
    // The publication is authoritative even if an earlier wait consumed the
    // event or the publishing thread was preempted before SetEvent.
    shm.respond(5,true);
    ResetEvent(shm.ready());
    if (!shm.await_response(5,0) || shm.await_response(6,0)) return 20;
    using Reply=ShmTransport::Reply;
    std::thread cold([&] { Sleep(320); shm.respond(6,true); });
    const auto startup=shm.await_frame(6,true);
    cold.join();
    if(startup!=Reply::Ready || shm.await_frame(7,false)!=Reply::Late) return 20;
    shm.respond(7,true);
    shm.respond(8,false);
    if(shm.await_frame(8,false)!=Reply::Failed) return 20;
    shm.respond(9,true);
    if(shm.await_frame(9,false)!=Reply::Ready) return 20;
    int polls=0;
    if (wait_completion(shm.ready(),2,[&] {
            return ++polls==1?Completion::Pending:Completion::Ready;
        })!=Completion::Ready || polls!=2) return 20;
    ComPtr<ID3D12Fence> delayed;
    if (FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&delayed)))) return 20;
    // Leave the first registration outstanding. Its signal must neither
    // complete the second copy nor force an early CPU transfer.
    if (await_fence(delayed.Get(),shm.ready(),1,2)!=Completion::Pending ||
        FAILED(delayed->Signal(1))) return 20;
    std::thread signal([&] { Sleep(10); delayed->Signal(2); });
    const auto result=await_fence(delayed.Get(),shm.ready(),2,500);
    signal.join();
    if (result!=Completion::Ready || fence_state(UINT64_MAX,2)!=Completion::Failed ||
        await_fence(delayed.Get(),shm.ready(),3,2)!=Completion::Pending ||
        FAILED(delayed->Signal(3)) || await_fence(delayed.Get(),shm.ready(),3,0)!=Completion::Ready)
        return 20;
    printf("GPU fence: late event, delayed completion, removal sentinel and timeout recovery passed\n");
    printf("IPC late response, render failure and timeout checks passed\n");
    LiveRenderer renderer;
    if (!renderer.init(device.Get(),queue.Get(),vs,ps)) return 12;

    constexpr UINT w=64,h=16;
    LiveVertex vertices[4]{};
    for (unsigned i=0;i<4;++i) {
        vertices[i].pos={(i&1)?1.f:-1.f,(i&2)?-1.f:1.f,0.5f};
        vertices[i].nrm={1,0,0};
    }
    uint16_t indices[]={0,1,2,1,3,2};
    auto& a=*geometry.get();
    auto& mesh=a.meshes[0];
    mesh.mesh_id=1; mesh.vb_stride=sizeof(LiveVertex);
    mesh.vb_bytes=sizeof(vertices); mesh.ib_bytes=sizeof(indices);
    mesh.pos_type=2; mesh.pos_offset=0; mesh.nrm_offset=12; mesh.uv_offset=24;
    mesh.ib_data_offset=sizeof(vertices);
    memcpy(a.data,vertices,sizeof(vertices));
    memcpy(a.data+sizeof(vertices),indices,sizeof(indices));
    mesh.ready=2; a.mesh_count=1;

    auto& t=*textures.get();
    auto& tex=t.textures[0];
    tex.tex_id=1; tex.width=w; tex.height=h; tex.mip_count=1;
    tex.format=TexFormat::RGBA8; tex.row_pitch=4*w; tex.data_bytes=w*h*4;
    // Eight constant bands, with the test pixels away from filtering edges.
    for (unsigned i=0;i<w*h;++i) {
        memset(t.data+4*i,255,3);
        t.data[4*i+3]=16+32*((i%w)/8);
    }
    tex.ready=2;
    auto& noise=t.textures[1];
    noise.tex_id=2; noise.width=w; noise.height=h; noise.mip_count=1;
    noise.format=TexFormat::RGBA8; noise.row_pitch=4*w; noise.data_bytes=w*h*4;
    noise.data_offset=tex.data_bytes;
    for (unsigned i=0;i<w*h;++i) {
        auto* pixel=t.data+noise.data_offset+i*4;
        pixel[0]=i%w<w/2?32:192; pixel[1]=pixel[2]=0;
        pixel[3]=i/w<h/2?64:240;
    }
    noise.ready=2;
    // Red base, blue detail, independent decal mask. Its alpha must have
    // no influence on the projected paint coverage from texture 1.
    for (unsigned id=3;id<=5;++id) {
        auto& entry=t.textures[id-1];
        entry.tex_id=id; entry.width=entry.height=entry.mip_count=1;
        entry.format=TexFormat::RGBA8; entry.row_pitch=entry.data_bytes=4;
        entry.data_offset=2*tex.data_bytes+4*(id-3);
        auto* pixel=t.data+entry.data_offset;
        pixel[0]=id==3?255:0; pixel[1]=id==5?64:0; pixel[2]=id==4?255:0;
        pixel[3]=id==5?0:255;
        entry.ready=2;
    }
    t.tex_count=5;
    unsigned tests=0,errors=0,frames=0;
    SceneDrawCmd original[2]{};
    std::array<uint32_t,w*h> reference[2]{};
    unsigned pairedPixels=0,pairedRequests=0;
    for (bool inset:{false,true}) for (unsigned reverse:{0u,1u}) for (int step=0;step<=8;++step) {
        const float progress=step/8.f;
        const float x=fabsf((1.f-reverse)-progress);
        const float start=fmaxf(1-2*x,0);
        const float end=fminf(2-2*x,1);
        const float scale=1/fmaxf(end-start,.01f);
        for (unsigned variant:{512u,1024u,2048u,4096u,8192u,4097u}) {
            const bool layered=variant==4097;
            renderer.set_visuals(variant==4096 || layered?0:kAllVisuals);
            const unsigned program=layered?4096:variant;
            auto* slot=shm.begin_write(0);
            if (!slot) return 13;
            auto& header=slot->header;
            header=SceneSnapshotHeader{};
            header.frame_index=++frames;
            header.draw_count=1; header.width=w; header.height=h;
            header.scene_target=1;
            auto& cmd=slot->draws[0];
            cmd=SceneDrawCmd{};
            cmd.target=1; cmd.camera.flags=1;
            cmd.camera.viewport[2]=cmd.camera.viewport[3]=1;
            cmd.camera.camera_pos[2]=10000;
            for (int i:{0,5,10,15}) cmd.world[i]=cmd.camera.view_proj[i]=1;
            if (inset) {
                cmd.camera.view_proj[0]=cmd.camera.view_proj[5]=.5f;
                cmd.camera.view_proj[12]=.125f;
                cmd.camera.camera_pos[0]=5773.5f; // dot(N,V) = 0.5
            }
            cmd.mesh_hash=1; cmd.material_hash=1;
            cmd.index_count=6; cmd.depth=3|(4<<2); cmd.cull=1;
            cmd.surface.shader_flags=program;
            auto& rows=cmd.surface.harmonics;
            rows[0][0]=.5f; rows[3][3]=1;
            rows[4][0]=start; rows[5][0]=scale;
            rows[6][0]=float(1-reverse);
            rows[7][0]=2; rows[8][0]=.75f;
            if (program==512) {
                rows[6][0]=.75f; rows[7][0]=-.5f;
                rows[6][1]=.25f; rows[7][1]=.5f;
            }
            if (program==8192) {
                cmd.material_hash|=uint64_t(2)<<16;
                rows[7][0]=.6f; rows[7][1]=1-progress;
                rows[8][0]=step%2?.75f:.25f; rows[8][1]=.75f;
                rows[8][2]=1.5f; rows[8][3]=reverse?1.5f:.5f;
            }
            if (program==4096) {
                // The game can request an RGB-only EQUAL pass against its
                // prepass. Our independent depth buffer starts cleared.
                if (inset) {
                    cmd.depth=1|(3<<2);
                    cmd.color_mask=7;
                }
                cmd.material_hash=3|(uint64_t(1)<<48);
                if (inset) {
                    cmd.material_hash|=(uint64_t(4)<<16)|(uint64_t(5)<<32);
                    cmd.surface.shader_flags|=8|16|32;
                }
                memcpy(cmd.ear_rows,rows,sizeof(cmd.ear_rows));
                rows[8][0]=rows[6][0];
            }
            if (layered) {
                // A wall behind the disappearing object must show through
                // holes only, regardless of which mesh was submitted first.
                header.draw_count=2;
                auto& wall=slot->draws[1];
                wall=cmd;
                wall.material_hash=4;
                wall.world[14]=.25f;
                wall.surface=SceneSurface{};
                wall.depth=3|(4<<2);
                wall.color_mask=15;
                if (step%2) {
                    const auto copy=cmd;
                    cmd=wall;
                    wall=copy;
                }
            }
            shm.channel()->rgba[0]=0x12345678;
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 14;
            if (program==512 || program==1024) {
                const int index=program==512?0:1;
                original[index]=cmd;
                memcpy(reference[index].data(),shm.channel()->rgba,sizeof(reference[index]));
            }
            const RECT box=shm.channel()->color_region;
            if (inset && program!=4096) {
                if (box.left!=18 || box.right!=55 || box.top!=2 || box.bottom!=15 ||
                    shm.channel()->rgba[0]!=0x12345678) return 16;
            } else if (box.left || box.top || box.right!=w || box.bottom!=h) return 17;
            for (unsigned i=0;i<8;++i) {
                auto pixel=shm.channel()->rgba[w*(h/2)+(inset?22+i*4:i*8+4)];
                if (samples && program!=4096)
                    output<<program<<','<<inset<<','<<reverse<<','<<step<<','<<i<<','<<pixel<<'\n';
                float distance=1-(16+32*i)/255.f-start;
                float ramp=fminf(1,fmaxf(0,distance*scale));
                float side=fabsf(float(1-reverse)-(ramp>.4f?1.f:0.f));
                float edge=distance<0 ? 1 : fminf(1,fabsf(ramp-.4f)/.265f);
                float alpha=program==512?1-edge:program==1024?side*.75f*(inset?.25f:1.f):1-side;
                auto check=[&](unsigned shift,float expected) {
                    int actual=(pixel>>shift)&255;
                    ++tests;
                    if (fabsf(actual-expected*255)>2) {
                        if (++errors<10) fprintf(stderr,"program=%u reverse=%u step=%d band=%u channel=%u got=%d expected=%.1f\n",
                            program,reverse,step,i,shift/8,actual,expected*255);
                    }
                };
                if (program==8192) {
                    alpha=fminf(1,1.2f*side*(1-progress));
                    check(0,(step%2?192.f:112.f)/255);
                    check(8,(reverse?240.f:152.f)/255);
                    check(16,1);
                }
                if (program==4096) {
                    const auto depth=shm.channel()->depth[w*(h/2)+(inset?22+i*4:i*8+4)];
                    ++tests;
                    if (!std::isfinite(depth) || fabsf(depth-(alpha>0?.5f:layered?.75f:1.f))>1e-5f) ++errors;
                }
                if (program==4096 && alpha>0) {
                    check(0,inset?191.f/255:1.f);
                    check(8,0);
                    check(16,inset?64.f/255:0.f);
                }
                if (layered && alpha==0) {
                    check(0,0); check(8,0); check(16,1);
                }
                check(24,layered?1:alpha);
                if (program==512) { check(0,.75f-.5f*edge); check(8,.25f+.5f*edge); }
            }
        }
        for (int order:{0,1}) {
            auto first=original[order];
            auto next=original[1-order];
            // Start with matching tagged state so each single-field change
            // below tests that field, not merely presence of a tag.
            MaskSampling{}.store(first);
            MaskSampling{}.store(next);
            TransitionPairs pairs;
            using Action=TransitionPairs::Action;
            SceneDrawCmd predicted{};
            auto observe=[&](const SceneDrawCmd& draw, unsigned frame, unsigned index, unsigned sequence) {
                return pairs.observe(draw,16,frame,index,0,w,h,sequence,predicted);
            };
            if (observe(first,1,1,0)!=Action::Single || observe(next,1,2,1)!=Action::Single ||
                observe(first,2,1,2)!=Action::Batch) return 21;
            auto* slot=shm.begin_write(0);
            if (!slot) return 22;
            auto& header=slot->header;
            header=SceneSnapshotHeader{};
            header.frame_index=++frames;
            header.draw_count=2; header.width=w; header.height=h; header.scene_target=1;
            slot->draws[0]=first;
            slot->draws[1]=predicted;
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 23;
            ++pairedRequests;
            pairs.delivered(3);
            const auto saved=pairs;
            if (observe(next,2,2,3)!=Action::Reuse) return 24;
            for (int mutation=0;mutation<12;++mutation) {
                pairs=saved;
                auto changed=next;
                if (mutation==0) changed.camera.view_proj[12]+=.1f;
                if (mutation==1) changed.material_hash++;
                if (mutation==2) changed.surface.harmonics[4][0]+=.2f;
                if (mutation==3) changed.surface.harmonics[7][0]+=.3f;
                if (mutation==4) changed.world[12]+=1;
                if (mutation==5) changed.mesh_hash++;
                if (mutation==8) changed.surface.projection_samplers(3);
                if (mutation==9) MaskSampling{0,0xff558811u,0}.store(changed);
                if (mutation==10) MaskSampling{0,0,-1.25f}.store(changed);
                if (mutation==11) MaskSampling{2,0,0}.store(changed);
                if (observe(changed,2,mutation==6?3:2,mutation==7?4:3)==Action::Reuse) return 25;
            }
            for (int layer:{0,1}) {
                auto* channel=shm.channel();
                const auto box=layer?channel->companion_region:channel->color_region;
                auto* pixels=layer?channel->companion:channel->rgba;
                if (box.left!=(inset?18:0) || box.right!=(inset?55:w) ||
                    box.top!=(inset?2:0) || box.bottom!=(inset?15:h)) return 26;
                for (LONG y=box.top;y<box.bottom;++y) for (LONG x=box.left;x<box.right;++x) {
                    ++pairedPixels;
                    if (pixels[y*w+x]!=reference[order^layer][y*w+x]) return 27;
                }
            }
        }
    }
    // A constant projector samples outside each axis and on either side
    // of a texel edge. Mask 1 has horizontal bands, mask 2 vertical halves.
    {
        unsigned checks=0,failed=0;
        renderer.set_visuals(0);
        for (bool native:{false,true})
        for (unsigned program:{2048u,4096u}) for (unsigned state=0;state<8;++state)
        for (unsigned trial=0;trial<8;++trial) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 210;
            slot->header.frame_index=++frames;
            slot->header.draw_count=1;
            auto& dc=slot->draws[0];
            dc=original[0];
            dc.camera.view_proj[0]=dc.camera.view_proj[5]=1;
            dc.camera.view_proj[12]=0;
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=program;
            const bool vertical=trial==1 || trial==5;
            const unsigned filters=trial==6?4u:trial==7?8u:(state&4)*3u;
            const unsigned address=trial==4?32u:trial==5?64u:(state&3);
            dc.surface.projection_samplers(native?
                paint_sampler(address&32?2:address&1?3:1,address&64?2:address&2?3:1,
                              filters&4?1:2,filters&8?1:2,0,1):address|filters|16u);
            const auto mask=vertical?2ull:1ull;
            dc.material_hash=program==2048?mask:3ull|(mask<<48);
            auto& rows=dc.surface.harmonics;
            rows[3][0]=trial==0 || trial==4?.625f:vertical?0.f:-.25f/64.f;
            rows[3][1]=vertical?.625f:0.f;
            rows[3][3]=1;
            rows[4][0]=trial==2 || trial>=6?.14f:trial==3?.8f:0.f;
            rows[5][0]=trial==3?-2.f:1.f;
            rows[6][0]=1;
            if (program==4096) {
                memcpy(dc.ear_rows,rows,sizeof(dc.ear_rows));
                rows[8][0]=1;
            }
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 211;
            const unsigned pos=w*(h/2)+w/2;
            const bool present=(shm.channel()->rgba[pos]>>24)>127;
            const bool expected=trial==0?!(state&1):trial==1?!(state&2):trial==2?(state&4)!=0:trial==7;
            if (present!=expected || (program==4096 &&
                fabsf(shm.channel()->depth[pos]-(expected?.5f:1.f))>.00001f)) ++failed;
            ++checks;
        }
        // The independently scrolling distortion samples use stage 1.
        // Deliberately make its address modes opposite to the mask's.
        for (bool native:{false,true})
        for (unsigned program:{512u,1024u,8192u}) for (unsigned address=0;address<4;++address) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 212;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc=original[0];
            dc.camera.view_proj[0]=dc.camera.view_proj[5]=1;
            dc.camera.view_proj[12]=0;
            dc.camera.camera_pos[0]=0;
            dc.material_hash=1ull|(2ull<<16);
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=program;
            if (native) dc.surface.projection_samplers(
                paint_sampler(address&1?3:1,address&2?3:1,2,2,1,1),
                paint_sampler(address&1?1:3,address&2?1:3,2,2,2,1));
            else dc.surface.projection_samplers(address|16,(address^3)|16);
            auto& rows=dc.surface.harmonics;
            rows[3][0]=.6875f;
            rows[3][3]=1;
            // 1.1875 wraps into band 1. Clamp reads the last band.
            rows[4][0]=program==512?1-48.f/255-.4f:0;
            rows[5][0]=1;
            rows[7][0]=1;
            rows[7][1]=.5f;
            rows[8][0]=rows[8][1]=program==8192?1.25f:1.f;
            rows[8][2]=rows[8][3]=2.5f;
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 213;
            const auto pixel=shm.channel()->rgba[w*(h/2)+w/2];
            if (abs(int(pixel>>24)-((address&1)?0:255))>1) ++failed;
            ++checks;
            if (program==8192) {
                if ((pixel&255)!=((address&1)?32:192)) ++failed;
                if (((pixel>>8)&255)!=((address&2)?64:240)) ++failed;
                checks+=2;
            }
        }
        // Keep the edge mask outside U and both scrolling detail taps
        // outside V. Alternating colors must survive sampler descriptor reuse.
        for (unsigned program:{512u,1024u,2048u,8192u}) for (unsigned pass=0;pass<4;++pass) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 212;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc=original[0];
            dc.camera.view_proj[0]=dc.camera.view_proj[5]=1;
            dc.camera.view_proj[12]=0;
            dc.camera.camera_pos[0]=0;
            dc.material_hash=1ull|(2ull<<16);
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=program;
            dc.surface.projection_samplers(paint_sampler(4,1,2,2,0,1),
                program==8192?paint_sampler(1,4,2,2,0,1):0);
            const unsigned alpha=pass&1?255:48;
            const unsigned noise=pass&2?0xc0415223u:0x84231465u;
            MaskSampling{0,alpha<<24,0}.store(dc);
            if (program==8192) MaskSampling{0,noise,0}.store(dc,1);
            auto& rows=dc.surface.harmonics;
            rows[3][0]=.6875f; rows[3][3]=1;
            rows[4][0]=program==512?1-48.f/255-.4f:0;
            rows[5][0]=1; rows[6][0]=program==2048?1.f:0.f;
            rows[7][0]=1; rows[7][1]=.5f;
            rows[8][0]=rows[8][1]=program==8192?1.25f:1.f;
            rows[8][2]=rows[8][3]=2.5f;
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 213;
            const auto pixel=shm.channel()->rgba[w*(h/2)+w/2];
            if (abs(int(pixel>>24)-(pass&1?0:255))>1 ||
                (program==8192 && ((pixel&255)!=((noise>>16)&255) || ((pixel>>8)&255)!=(noise>>24)))) {
                printf("Animated border mismatch program=%u pass=%u rgba=%08x\n",program,pass,pixel);
                ++failed;
            }
            ++checks;
        }
        // A two-level opacity map. A 1.3 texel footprint selects level
        // zero with nearest mip and crosses the threshold with mip blending.
        auto& levels=t.textures[11];
        levels.tex_id=12; levels.width=w; levels.height=h; levels.mip_count=2;
        levels.format=TexFormat::RGBA8; levels.row_pitch=w*4;
        levels.data_offset=3*tex.data_bytes; levels.data_bytes=w*h*5;
        memset(t.data+levels.data_offset,0,w*h*4);
        memset(t.data+levels.data_offset+w*h*4,255,w*h);
        levels.ready=2; t.tex_count=12;
        // Distortion reads the detail map twice. A forced mip must affect
        // both samples, leaving the independent mask at level zero.
        for (unsigned level:{0u,1u,0u}) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 230;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc=original[0];
            dc.camera.view_proj[0]=dc.camera.view_proj[5]=1;
            dc.camera.view_proj[12]=0;
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=8192;
            dc.surface.projection_samplers(paint_sampler(1,1,1,1,1,1),paint_sampler(1,1,1,1,1,1));
            dc.material_hash=12ull|(12ull<<16);
            auto& rows=dc.surface.harmonics;
            rows[3][3]=rows[5][0]=rows[7][0]=1;
            rows[7][1]=.5f;
            MaskSampling{}.store(dc);
            MaskSampling{level,0,0}.store(dc,1);
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 231;
            const auto pixel=shm.channel()->rgba[w*(h/2)+w/2];
            if ((pixel>>24)!=255 || (pixel&65535)!=(level?65535u:0u)) {
                printf("Distortion mip mismatch level=%u rgba=%08x\n",level,pixel);
                ++failed;
            }
            ++checks;
        }
        for (unsigned program:{2048u,4096u}) for (unsigned mip:{0u,1u,2u})
        for (float scale:{1.3f,1.8f}) for (unsigned variant=0;variant<4;++variant) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 230;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc=original[0];
            dc.camera.view_proj[0]=dc.camera.view_proj[5]=1;
            dc.camera.view_proj[12]=0;
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=program;
            dc.surface.projection_samplers(paint_sampler(1,1,2,2,mip,1));
            dc.material_hash=program==2048?12ull:3ull|(12ull<<48);
            auto& rows=dc.surface.harmonics;
            rows[0][0]=rows[1][1]=scale*.5f;
            rows[3][3]=rows[5][0]=rows[6][0]=1;
            rows[4][0]=.35f;
            if (program==4096) {
                memcpy(dc.ear_rows,rows,sizeof(dc.ear_rows));
                rows[8][0]=1;
            }
            if (variant) MaskSampling{variant==1?1u:0u,0,variant==2?2.f:variant==3?-2.f:0.f}.store(dc);
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 231;
            const bool present=(shm.channel()->rgba[w*(h/2)+w/2]>>24)>127;
            if (present!=(mip==0 || variant==3 || (!variant && mip==1 && scale<1.4f))) {
                printf("Projector mismatch program=%u mip=%u footprint=%.1f visible=%u\n",
                       program,mip,scale,unsigned(present));
                ++failed;
            }
            ++checks;
        }
        t.tex_count=5;
        SceneSurface packed{};
        packed.projection_samplers(paint_sampler(5,2,1,2,1,1),paint_sampler(3,1,3,2,2,12));
        auto first=bindings::projection_sampler(packed.depth_source,0);
        auto second=bindings::projection_sampler(packed.depth_source,1);
        if (first.AddressU!=D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE ||
            first.AddressV!=D3D12_TEXTURE_ADDRESS_MODE_MIRROR ||
            first.Filter!=D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT ||
            second.Filter!=D3D12_FILTER_ANISOTROPIC || second.MaxAnisotropy!=12 ||
            second.AddressU!=D3D12_TEXTURE_ADDRESS_MODE_CLAMP) ++failed;
        ++checks;
        printf("Projector sampling: %u probes, %u failures\n",checks,failed);
        errors+=failed;
    }
    ComPtr<ID3DBlob> composite;
    if (FAILED(D3DCompile(sketchCode,strlen(sketchCode),nullptr,nullptr,nullptr,
                          "main","ps_3_0",0,0,&composite,nullptr))) return 28;
    composite.Reset();
    if (FAILED(D3DCompile(layerCode,strlen(layerCode),nullptr,nullptr,nullptr,
                          "main","ps_3_0",0,0,&composite,nullptr))) return 75;
    composite.Reset();
    if (FAILED(D3DCompile(depthLayerCode,strlen(depthLayerCode),nullptr,nullptr,nullptr,
                          "main","ps_3_0",0,0,&composite,nullptr))) return 101;
    unsigned outlineChecks=0;
    for (bool full:{false,true}) {
        SketchHistory history;
        SceneDrawCmd objects[12]{};
        for (unsigned i=0;i<12;++i) {
            auto& dc=objects[i];
            dc=original[0];
            dc.material_hash=0;
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=kSketch;
            dc.surface.harmonics[0][0]=1.f+(i%3);
            dc.surface.harmonics[1][0]=(i+1)/12.f;
            dc.camera.view_proj[0]=full?1.f:.125f;
            dc.camera.view_proj[5]=full?1.f:.25f;
            dc.camera.view_proj[12]=0;
            dc.world[14]=.02f*i;
            history.observe(dc,1,1,w,h);
        }
        auto* slot=shm.begin_write(0);
        if (!slot) return 29;
        auto& header=slot->header;
        header=SceneSnapshotHeader{};
        header.frame_index=++frames; header.width=w; header.height=h; header.scene_target=1;
        history.observe(objects[0],2,1,w,h);
        header.draw_count=history.prepare(objects[0],slot->draws,[](uint64_t){return true;});
        if (header.draw_count!=12) return 30;
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 31;
        auto* channel=shm.channel();
        history.uploaded(channel->sketches,[full](uint64_t){return !full;});
        for (unsigned i=0;i<12;++i) {
            const auto tile=history.observe(objects[i],2,1,w,h);
            if (full && i>=4) {
                if (tile.channel) return 32;
                continue;
            }
            if (!tile.channel || tile.channel>4) return 33;
            const int x=int(w/2)+tile.dx,y=int(h/2)+tile.dy;
            if (x<0 || y<0 || x>=int(w) || y>=int(h)) return 34;
            const auto actual=(channel->rgba[y*w+x]>>(8*(tile.channel-1)))&255;
            const auto expected=255*powf(.5f,1.f+i%3)*(i+1)/12.f;
            if (fabsf(actual-expected)>2) {
                fprintf(stderr,"Sketch object=%u got=%u expected=%.2f\n",i,actual,expected);
                return 35;
            }
            ++outlineChecks;
            auto changed=objects[i];
            changed.surface.harmonics[1][0]+=1;
            if (history.observe(changed,2,1,w,h).channel) return 36;
            changed=objects[i]; changed.camera.view_proj[0]+=.1f;
            if (history.observe(changed,2,1,w,h).channel) return 37;
        }
        if (bool(history.observe(objects[0],3,1,w,h).channel)==full) return 39;
        if (history.observe(objects[0],3,2,w,h).channel) return 38;
    }
    // Match the largest observed Mean Street sketch draw count. This is a
    // synthetic workload, not a replay of the level's geometry.
    constexpr unsigned sw=640,sh=480,count=92;
    SketchHistory crowd;
    std::array<SceneDrawCmd,count> items{};
    for (unsigned i=0;i<count;++i) {
        auto& dc=items[i];
        dc=original[0];
        dc.material_hash=0;
        dc.surface=SceneSurface{};
        dc.surface.shader_flags=kSketch;
        dc.surface.harmonics[0][0]=1;
        dc.surface.harmonics[1][0]=(i+1.f)/count;
        dc.camera.view_proj[0]=.175f;
        dc.camera.view_proj[5]=.175f;
        dc.camera.view_proj[12]=0;
        dc.world[14]=(i%9)*.02f;
        crowd.observe(dc,10,2,sw,sh);
        dc.camera.view_proj[12]=.25f;
    }
    auto* batch=shm.begin_write(0);
    if (!batch) return 40;
    auto& hdr=batch->header;
    hdr=SceneSnapshotHeader{};
    hdr.frame_index=++frames; hdr.width=sw; hdr.height=sh; hdr.scene_target=1;
    crowd.observe(items[0],11,2,sw,sh);
    const auto stable=[](uint64_t){return true;};
    hdr.draw_count=crowd.prepare(items[0],batch->draws,stable);
    if (hdr.draw_count!=count) return 41;
    shm.end_write(0);
    renderer.poll_shm_frame(shm);
    if (!renderer.capture_bmp(shm,geometry,textures,nullptr,sw,sh,false)) return 42;
    crowd.uploaded(shm.channel()->sketches,stable);
    unsigned occupiedChannels=0;
    for (unsigned i=0;i<count;++i) {
        auto tile=crowd.observe(items[i],11,2,sw,sh);
        if (!tile.channel || tile.channel>4) return 43;
        occupiedChannels|=1u<<(tile.channel-1);
        const int x=400+tile.dx,y=240+tile.dy;
        if (x<0 || x>=int(sw) || y<0 || y>=int(sh)) return 44;
        auto v=(shm.channel()->rgba[y*sw+x]>>(8*(tile.channel-1)))&255;
        if (samples) output<<kSketch<<",0,0,0,"<<i<<','<<(0xffffffu|(v<<24))<<'\n';
        if (fabsf(v-127.5f*(i+1)/count)>2) return 45;
    }
    for (const auto& item:items) if (!crowd.observe(item,12,2,sw,sh).channel) return 46;
    if (occupiedChannels!=15) return 47;
    // One static and one screen-aligned PaintHose quad. The billboard
    // vertices coincide until the native VS expands the three float4 inputs.
    auto& environment=t.textures[5];
    environment.tex_id=6; environment.width=w; environment.height=h;
    environment.format=TexFormat::RGBA8; environment.mip_count=1;
    environment.data_offset=3*tex.data_bytes; environment.row_pitch=4*w;
    environment.data_bytes=4*w*h;
    for (unsigned i=0;i<w*h;++i) {
        auto* pixel=t.data+environment.data_offset+i*4;
        pixel[0]=i%w<w/2?32:192;
        pixel[1]=i/w<h/2?64:240;
        pixel[2]=120; pixel[3]=208;
    }
    environment.ready=2; t.tex_count=6;
    unsigned hoseChecks=0,coverageChecks=0;
    for (bool billboard:{false,true}) for (bool additive:{false,true}) {
        const unsigned id=billboard?3:2;
        auto& entry=a.meshes[id-1];
        entry.mesh_id=id; entry.vb_stride=billboard?kHoseStride:sizeof(LiveVertex);
        entry.vb_bytes=4*entry.vb_stride; entry.ib_bytes=sizeof(indices);
        entry.pos_type=2; entry.pos_offset=0; entry.nrm_offset=12; entry.uv_offset=24;
        entry.flags=7;
        entry.vb_data_offset=id*1024; entry.ib_data_offset=entry.vb_data_offset+entry.vb_bytes;
        for (int step=0;step<(billboard && !additive?9:6);++step) {
            const float opacity=fminf(1,step*.2f);
            const bool shifted=step>=6;
            const bool bump=step%2!=0;
            for (unsigned i=0;i<4;++i) {
                const float sx=(i&1)?1.f:-1.f,sy=(i&2)?-1.f:1.f;
                float values[24]={billboard?0.f:sx,billboard?0.f:sy,.5f,0,0,1,.5625f,.5f,
                                  .25f,.375f,.5f,opacity,
                                  1,1,0,1,sx,sy,0,0,0,1,0,.75f};
                if (shifted) {
                    values[13]=.5f;
                    values[14]=step==7?1.f:0.f;
                    values[15]=step==7?0.f:1.f;
                    values[18]=.25f;
                    values[19]=-.5f;
                    values[23]=.5f;
                }
                memcpy(a.data+entry.vb_data_offset+i*entry.vb_stride,values,entry.vb_stride);
            }
            const uint16_t partial[6]={0,1,2,0,1,2};
            memcpy(a.data+entry.ib_data_offset,step==4?partial:indices,sizeof(indices));
            entry.update_seq=step+1+(additive?10:0); entry.ready=2; a.mesh_count=id;
            auto* slot=shm.begin_write(0);
            if (!slot) return 48;
            auto& header=slot->header;
            header=SceneSnapshotHeader{};
            header.frame_index=++frames; header.width=w; header.height=h;
            header.draw_count=1; header.scene_target=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.camera.flags=1; dc.target=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.index_count=6; dc.mesh_hash=id; dc.material_hash=1|(uint64_t(6)<<16);
            const unsigned hoseProgram=kHose|(additive?kHoseAdd:0);
            dc.surface.shader_flags=hoseProgram|(billboard?kHoseBillboard:0);
            dc.ear_rows[0][2]=2; dc.ear_rows[3][2]=1; dc.ear_rows[5][1]=1;
            auto& rows=dc.surface.harmonics;
            rows[0][0]=rows[1][1]=rows[2][2]=1;
            rows[0][2]=rows[1][2]=-.5f;
            rows[3][0]=bump?1.f:0.f;
            rows[4][0]=.1f; rows[5][0]=2.5f;
            rows[6][0]=step%2; rows[6][1]=1;
            if (step==8) {
                // Camera up is +X, giving right=-Y. Turn with the camera.
                dc.ear_rows[5][0]=1; dc.ear_rows[5][1]=0; rows[6][0]=1;
                dc.ear_rows[4][0]=1;
            }
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 49;
            if (shifted) {
                // Invert the three fixture transforms at D3D9 integer pixel
                // centers. Exclude exact edges where the top-left rule applies.
                for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
                    const float px=2.f*x/w-1,py=1-2.f*y/h;
                    // Retail combines each corner with both axes, yielding
                    // a diamond when the two scale coefficients are equal.
                    float u=(px+.125f)+2*(py-.125f),v=-(px+.125f)+2*(py-.125f);
                    if (step==7) {
                        u=(px-.125f)-2*(py-.125f);
                        v=(px-.125f)+2*(py-.125f);
                    }
                    if (step==8) {
                        u=(-py+.125f)+2*(px-.125f);
                        v=(py-.125f)+2*(px-.125f);
                    }
                    if (fabsf(fabsf(u)-1)<.001f || fabsf(fabsf(v)-1)<.001f) continue;
                    const bool expected=fabsf(u)<1 && fabsf(v)<1;
                    const bool actual=(shm.channel()->rgba[y*w+x]>>24)!=0;
                    if (expected!=actual) {
                        fprintf(stderr,"Hose pivot step=%d x=%u y=%u coverage=%d expected=%d\n",
                                step,x,y,actual,expected);
                        return 51;
                    }
                    ++coverageChecks;
                }
                continue;
            }
            const float t0=fminf(1,fmaxf(0,(144.f/255*opacity-.1f)*2.5f));
            const float expected[]={((bump!=billboard)?192.f:32.f)*.5f,
                (bump||billboard?64.f:240.f)*.75f,120.f,208*(additive?opacity*144.f/255:t0*t0*(3-2*t0))};
            for (unsigned sample:{5*w+22,11*w+42}) {
                auto pixel=shm.channel()->rgba[sample];
                if (samples && sample==5*w+22)
                    output<<hoseProgram<<','<<billboard<<",0,"<<step<<",0,"<<pixel<<'\n';
                for (unsigned k=0;k<4;++k) {
                    const unsigned value=(pixel>>(k*8))&255;
                    const float want=step==4 && sample==11*w+42?0:expected[k];
                    if (fabsf(value-want)>2) {
                        fprintf(stderr,"Hose billboard=%u step=%d sample=%u component=%u got=%u expected=%.2f\n",
                                unsigned(billboard),step,sample,k,value,want);
                        return 50;
                    }
                    ++hoseChecks;
                }
            }
        }
    }
    // Single-channel AddBlend/AlphaBlend particles. Soft draws share a single
    // depth capture per frame while geometry and texture transforms change.
    // A second RGBA map with independent colors and opacity by quadrant.
    auto& paletteMap=t.textures[7];
    paletteMap.tex_id=8; paletteMap.width=paletteMap.height=2; paletteMap.mip_count=1;
    paletteMap.format=TexFormat::RGBA8; paletteMap.row_pitch=8; paletteMap.data_bytes=16;
    paletteMap.data_offset=4*tex.data_bytes+16;
    const uint8_t palettePixels[]={64,192,96,32, 208,32,160,240, 96,144,224,160, 224,112,48,64};
    memcpy(t.data+paletteMap.data_offset,palettePixels,sizeof(palettePixels));
    paletteMap.ready=2; t.tex_count=8;
    unsigned spriteChecks=0;
    for (unsigned tube=0;tube<=1;++tube)
    for (unsigned palette=0;palette<=1;++palette)
    for (unsigned mode=0;mode<=15;++mode) for (unsigned soft=0;soft<=1;++soft)
    for (unsigned bright=0;bright<=(mode?0u:2u);++bright)
    for (unsigned step=0;step<4;++step) {
        if (tube && mode!=9) continue;
        if (mode>=14 && soft) continue;
        if (palette && mode!=1 && mode!=5 && mode!=6 && mode!=7) continue;
        if (soft && mode && mode!=1 && mode!=4 && mode<10) continue;
        const unsigned program=particle_flags(ParticleMode(mode))|(tube?kTube:0)|(palette?kSpritePalette:0)|(soft?kSoft:0)|(bright==1?kBright:0)|(bright==2?kClampParticle:0);
        const uint64_t group=frames+1;
        const unsigned variants=tube?2u:mode==15?4u:palette?2u:mode==9?3u:mode==7?1u:mode?2u:bright==2?1u:3u;
        for (unsigned variant=0;variant<variants;++variant) {
            const unsigned shape=mode==15?variant%2:mode==9 && variant==2?1:variant;
            const unsigned id=shape?3:2;
            auto& entry=a.meshes[id-1];
            for (unsigned i=0;i<4;++i) {
                const float x=(i&1)?1.f:-1.f,y=(i&2)?-1.f:1.f;
                float vertex[24]={shape?0.f:.625f*x,shape==1?0.f:.625f*y,.5f,
                    0,0,1,.25f,.25f,.25f,.375f,.5f,.875f,
                    1,1,0,1,x,y,0,0,0,1,0,.625f};
                if (mode) vertex[11]=(step+1)*.25f;
                if (mode==14) {
                    vertex[6]=.5f+.375f*x;
                    vertex[7]=.5f+((step&1)?-.125f:.125f)*x+((step&2)?.25f:-.25f)*y;
                }
                if (palette) vertex[6]=(step&1)?.75f:.25f;
                if (mode==12 || mode==13) {
                    vertex[8]=step*.25f;
                    vertex[9]=(step&1)?.75f:.25f;
                    vertex[10]=(step&2)?.875f:.375f;
                }
                if (shape==2) {
                    vertex[12]=0; vertex[15]=0;
                    vertex[16]=.625f; vertex[17]=x; vertex[18]=1;
                }
                memcpy(a.data+entry.vb_data_offset+i*entry.vb_stride,vertex,entry.vb_stride);
            }
            memcpy(a.data+entry.ib_data_offset,indices,sizeof(indices));
            ++entry.update_seq;
            auto* slot=shm.begin_write(0);
            if (!slot) return 94;
            auto& header=slot->header;
            header=SceneSnapshotHeader{};
            ++frames;
            header.frame_index=group; header.width=w; header.height=h;
            header.draw_count=1; header.scene_target=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.camera.flags=1; dc.target=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.index_count=6; dc.mesh_hash=id; dc.material_hash=6;
            dc.surface.shader_flags=program|(shape?kHoseBillboard:0)|(shape==2?kRibbon:0);
            dc.ear_rows[0][2]=2; dc.ear_rows[3][2]=1; dc.ear_rows[5][1]=1;
            auto& rows=dc.surface.harmonics;
            rows[0][0]=rows[1][1]=1;
            rows[0][2]=(step&1)?.5f:1.f;
            rows[2][0]=.5f; rows[2][1]=.375f; rows[2][2]=.25f; rows[2][3]=.75f;
            rows[3][2]=4; rows[4][3]=1;
            rows[5][0]=.5f; rows[5][1]=1; rows[5][2]=rows[5][3]=.5f;
            rows[6][0]=rows[6][1]=1; rows[6][2]=float(step&1); rows[7][2]=1; rows[8][2]=2;
            if (mode==10 || mode==11) {
                rows[8][0]=-.375f; rows[8][1]=.5f; rows[8][2]=.625f;
            }
            if (mode>=5 && mode<=8) rows[0][2]=0;
            if (mode>=5 && mode<=7) {
                rows[2][0]=.375f;
                rows[3][0]=2.f;
            }
            if (mode==8 || mode==9) {
                dc.material_hash=2|(uint64_t(6)<<16);
                rows[3][0]=.8f; rows[3][1]=.6f; rows[3][2]=.9f; rows[3][3]=.875f;
                rows[5][3]=0;
                rows[7][0]=1; rows[7][2]=(step&1)?0.f:.5f;
                rows[8][1]=1; rows[8][2]=0;
                if (variant==2) {
                    rows[6][3]=1;
                    dc.camera.view_proj[11]=2;
                }
            }
            if (palette) {
                rows[0][0]=3; rows[0][2]=0;
                rows[1][1]=(step&2)?3.f:1.f;
                if (mode!=6) dc.material_hash|=uint64_t(8)<<16;
            }
            if (tube) {
                dc.material_hash=6|(uint64_t(8)<<16);
                rows[1][2]=(step&2)?.5f:0.f;
                rows[8][2]=(step&1)?.5f:0.f;
                auto& ramp=dc.surface.diffuse;
                ramp[0]=.25f; ramp[1]=3.f; ramp[2]=.1f; ramp[3]=.75f*.875f;
            }
            if (mode==14) {
                rows[0][2]=0;
                rows[2][0]=.375f+.125f*step;
                rows[3][0]=16;
            }
            if (mode==15 && variant<2) rows[0][2]=0;
            if (mode==12) rows[0][2]=0;
            if (mode==13) {
                dc.material_hash|=uint64_t(8)<<16;
                auto& surface=dc.surface;
                surface.diffuse[0]=1; surface.diffuse[1]=0; surface.diffuse[2]=(step&1)?0.f:.5f;
                surface.ambient[0]=0; surface.ambient[1]=1; surface.ambient[2]=(step&2)?.5f:0.f;
                surface.emissive[0]=-.25f; surface.emissive[1]=.125f; surface.emissive[2]=.5f;
                rows[8][0]=.625f; rows[8][1]=.25f; rows[8][2]=.125f;
            }
            if (soft) {
                dc.surface.depth_source=11;
                if (!shape) {
                    // Both filtering modes, first upload and same-size update.
                    const bool full=!mode && !bright && step<2;
                    const unsigned tw=full?2560:w,th=full?1440:h;
                    header.shadow_width=tw; header.shadow_height=th;
                    for (unsigned y=0;y<th;++y) for (unsigned x=0;x<tw;++x) {
                        float value=x<tw/2?.125f:((step&2)?.875f:.5f);
                        memcpy(slot->shadow+y*tw+x,&value,4);
                    }
                }
            }
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 95;
            for (unsigned side=0;side<2;++side) {
                const auto pixel=shm.channel()->rgba[h/2*w+(side?40:24)];
                if (samples) output<<program<<','<<variant<<",0,"<<step<<','<<side<<','<<pixel<<'\n';
                const float fade=!soft?1.f:(!side?0.f:((step&2)?1.f:.7515f));
                if ((!mode && abs(int(pixel>>24)-int(roundf(((step&1)||bright==2?192:32)*.875f*.75f*fade)))>1) ||
                    !(pixel&255)) {
                    fprintf(stderr,"Particle mismatch program=%08x variant=%u step=%u side=%u rgba=%08x fade=%.4f\n",
                            unsigned(program),unsigned(variant),unsigned(step),side,unsigned(pixel),fade);
                    return 96;
                }
                ++spriteChecks;
            }
            if (soft && shape==2) {
                const auto last=dc;
                for (unsigned stale=0;stale<2;++stale) {
                    auto* invalid=shm.begin_write(0);
                    if (!invalid) return 97;
                    invalid->header=SceneSnapshotHeader{};
                    invalid->header.frame_index=group+stale;
                    invalid->header.draw_count=1; invalid->header.scene_target=1;
                    invalid->header.width=w; invalid->header.height=h;
                    invalid->draws[0]=last;
                    if (!stale) invalid->draws[0].surface.depth_source++;
                    shm.end_write(0); renderer.poll_shm_frame(shm);
                    if (renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 98;
                    ++frames;
                }
            }
        }
    }
    unsigned maskSamples=0;
    for (unsigned mode=0;mode<34;++mode) for (unsigned variant=0;variant<4;++variant) {
        const bool billboard=variant==1,fade=variant==2;
        const bool ribbon=variant==3;
        if ((fade && mode!=5 && mode!=6) || (ribbon && mode!=13) ||
            (billboard && ((mode>=24 && mode<32 && mode!=26 && mode!=28 && mode!=30) || mode==2 || (mode>=10 && mode<16 && mode!=13 && mode!=14)))) continue;
        using em2dx::scene::MaskUV;
        const auto mapping=mode>=32?MaskUV::RawMatrix:mode==24 || mode==25?MaskUV::Matrix:mode==27?MaskUV::Beam:
            mode==26 || mode==30 || mode==31?MaskUV::Raw:mode==16 || mode==17?MaskUV::CenterScale:
            mode==21?MaskUV::Reversed:mode>=18?MaskUV::Dual:mode==0 || (mode==5 && !billboard)?MaskUV::Matrix:
            mode>=1 && mode<=4?MaskUV::RawMatrix:mode==6?MaskUV::ScaleOffset:
            mode==7?MaskUV::Dual:mode==8?MaskUV::Reversed:mode==12?MaskUV::Caustics:
            mode==13?MaskUV::Beam:mode==15?MaskUV::RawMatrix:MaskUV::Raw;
        for (unsigned swap=0;swap<2;++swap) for (unsigned step=0;step<8;++step) {
            const unsigned id=(billboard || ribbon)?3:2;
            auto& entry=a.meshes[id-1];
            for (unsigned i=0;i<4;++i) {
                const float x=(i&1)?1.f:-1.f,y=(i&2)?-1.f:1.f;
                float vertex[24]={billboard?0.f:.625f*x,billboard?0.f:.625f*y,.925f+.01f*step,
                    0,0,1,(step&1)?.75f:.25f,(step&2)?.75f:.25f,
                    (step&4)?.875f:.375f,.625f,.75f,(step+1)*.125f,
                    1,1,0,1,x,y,0,0,0,1,0,.625f};
                if (ribbon) {
                    vertex[0]=0; vertex[12]=vertex[15]=0;
                    vertex[16]=.625f; vertex[17]=x; vertex[18]=1;
                }
                if (mode==14) vertex[9]=.125f;
                if (mode>=32) {
                    vertex[9]=step&2?1.25f:.125f;
                    vertex[10]=(step&3)==0?0.f:(step&3)==3?1.f:((step&2)?240.f:64.f)/255.f;
                }
                memcpy(a.data+entry.vb_data_offset+i*entry.vb_stride,vertex,entry.vb_stride);
            }
            memcpy(a.data+entry.ib_data_offset,indices,sizeof(indices));
            ++entry.update_seq;
            auto* slot=shm.begin_write(0);
            if (!slot) return 109;
            auto& header=slot->header;
            header=SceneSnapshotHeader{};
            header.frame_index=++frames; header.width=w; header.height=h;
            header.draw_count=1; header.scene_target=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.camera.flags=1; dc.target=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.index_count=6; dc.mesh_hash=id;
            const auto slots=particle_textures(masked_program(mode));
            dc.material_hash=swap?6:8;
            if (slots>=2) dc.material_hash|=uint64_t(swap?8:6)<<16;
            dc.surface.shader_flags=masked_program(mode)|((billboard || ribbon)?kHoseBillboard:0)|(ribbon?kRibbon:0);
            dc.ear_rows[0][2]=2; dc.ear_rows[3][2]=1; dc.ear_rows[5][1]=1;
            auto& rows=dc.surface.harmonics;
            float data[6][4]={{1,0,.5f,0},{0,1,0,0},{1,0,0,0},{0,1,.5f,0},{1,0,.5f,0},{0,1,.5f,0}};
            if (mode==12) {
                const float offsets[6][4]={{.5f,0},{0,.5f},{.5f,.5f},{1,1},{1,1},{1,1}};
                memcpy(data,offsets,sizeof(data));
            }
            if (mode==6) {
                const float scale[4][4]={{.5f,0},{0,.5f},{swap?3.f:1.f,1},{1,swap?3.f:1.f}};
                memcpy(data,scale,sizeof(scale));
            }
            if (mode==16 || mode==17) data[0][0]=swap?-.75f:2.5f;
            em2dx::scene::pack_mask_uv(dc.surface,mapping,data);
            const float ps[3][4]={{.875f,.75f,.5f,.625f},{.5f,1.5f,.75f,.875f},
                                   {mode==5?-.375f:.75f,.125f,.375f,1}};
            memcpy(rows[2],ps,sizeof(ps));
            if (mode>=16 && mode!=27 && mode!=29 && mode!=30) {
                float ext[7][4]={{.125f,.25f,.375f,.625f},{.375f,.25f,.5f,1},
                    {.75f,.25f,.5f,1},{.5f,.375f,.125f,0},{.125f,.25f,.375f,0},
                    {0,0,0,.75f},{.625f,.5f,.25f,0}};
                if (mode<=17) { ext[0][0]=(step&3)*.25f+.125f; ext[1][0]=1.25f; }
                if (mode==24 || mode==25) ext[0][0]=step/8.f;
                if (mode==33) ext[1][3]=swap?.5f:1.5f;
                if (mode==31) { ext[0][0]=.5f; ext[0][1]=-.5f; }
                if (mode==22 || mode==23 || mode==26) {
                    const float uv[4][4]={{1,0,-.5f},{0,1,.5f},{1,0,0},{0,1,0}};
                    memcpy(ext,uv,sizeof(uv));
                }
                em2dx::scene::pack_mask_constants(dc.surface,ext);
                if (mode==18 || mode==19) {
                    rows[4][0]=.8f; rows[4][1]=1.25f; rows[4][2]=(step+1)*.5f;
                }
            }
            if (slots==3) {
                dc.material_hash|=uint64_t(2)<<32;
                dc.surface.specular[0]=1; dc.surface.specular[1]=float(step&1);
            }
            if (ribbon) { rows[4][0]=rows[4][1]=0; rows[4][2]=2; }
            rows[5][0]=rows[5][2]=1;
            rows[5][1]=float((step&4)!=0); rows[5][3]=float((step&2)!=0);
            rows[6][0]=rows[6][1]=1; rows[6][2]=float(fade);
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 110;
            const auto pixel=shm.channel()->rgba[h/2*w+w/2];
            if (!(pixel&0xffffffu)) return 111;
            if (samples) output<<masked_program(mode)<<','<<variant<<','<<swap<<','<<step<<",0,"<<pixel<<'\n';
            ++maskSamples;
        }
    }
    {
        // Track the same patch through disappearance and reappearance.
        // All splat passes must agree on opacity, even across the diagonal.
        auto& entry=a.meshes[1];
        for (unsigned i=0;i<4;++i) {
            float corner[14]={(i&1)?1.f:-1.f,(i&2)?-1.f:1.f,(i&1)?.75f:.25f,
                              0,0,1,float(i&1),float((i>>1)&1),1,0,0,1};
            memcpy(a.data+entry.vb_data_offset+i*entry.vb_stride,corner,sizeof(corner));
        }
        ++entry.update_seq;
        unsigned checks=0;
        // Change the pixels under an existing texture ID, then restore
        // them in a second generation. Neither copy may reuse stale data.
        for (int frame=-1;frame<=16;++frame) for (unsigned pass=0;pass<4;++pass) {
            if (!pass && frame<=0) for (unsigned i=3;i<sizeof(palettePixels);i+=4)
                t.data[paletteMap.data_offset+i]=frame<0?255-palettePixels[i]:palettePixels[i];
            auto* slot=shm.begin_write(0);
            if (!slot) return 136;
            slot->header=SceneSnapshotHeader{};
            auto& head=slot->header;
            head.frame_index=++frames; head.width=w; head.height=h;
            head.draw_count=1; head.scene_target=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.target=1; dc.index_count=6; dc.mesh_hash=2; dc.material_hash=8;
            dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            auto& rows=dc.surface.harmonics;
            head.texture_generation=frame<0?1:0;
            float fade=frame<0?0.f:1-abs(frame-8)/8.f;
            if (pass<2) {
                dc.surface.shader_flags=masked_program(24+pass);
                rows[0][0]=rows[1][1]=rows[5][0]=rows[5][1]=1;
                dc.surface.diffuse[0]=fade;
            } else if (pass==3) {
                dc.surface.shader_flags=scroll_program(21);
                dc.material_hash|=uint64_t(6)<<16;
                dc.ear_rows[0][0]=dc.ear_rows[1][1]=1;
                for (int i=2;i<4;++i) dc.ear_rows[i][0]=dc.ear_rows[i][1]=1;
                rows[0][0]=rows[1][1]=rows[2][2]=rows[3][0]=rows[4][1]=1;
                rows[5][0]=fade; rows[6][0]=.625f; rows[7][0]=2;
            } else {
                dc.surface.shader_flags=scroll_program(20);
                dc.material_hash|=(uint64_t(6)<<16)|(uint64_t(2)<<32);
                dc.ear_rows[0][0]=dc.ear_rows[1][1]=1;
                for (int i=2;i<5;++i) dc.ear_rows[i][0]=dc.ear_rows[i][1]=1;
                rows[0][0]=rows[1][1]=rows[2][2]=rows[3][0]=rows[4][1]=1;
                rows[5][0]=.7f; rows[6][0]=fade;
                dc.surface.emissive[2]=2;
            }
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 137;
            for (unsigned y=1;y<h;++y) for (unsigned x=1;x<w;++x) {
                unsigned pixel=shm.channel()->rgba[y*w+x];
                int opacity=palettePixels[4*((x>=w/2)+2*(y>=h/2))+3];
                if (frame<0) opacity=255-opacity;
                float expected=fmaxf(0,opacity-255*fade);
                if (pass==3) {
                    float t=fminf(1,expected*2/255);
                    expected=255*t*t*(3-2*t);
                }
                if (fabsf(float(pixel>>24)-expected)>.51f) {
                    printf("Splat mismatch frame=%d pass=%u pixel=%u,%u rgba=%08x expected alpha=%f\n",
                        frame,pass,x,y,pixel,expected);
                    return 138;
                }
                if (!pass) {
                    unsigned packed=((pixel&255)<<16)|(pixel&0xff00)|((pixel>>16)&255);
                    if (fabsf(packed/16777215.f-(.25f+.5f*x/w))>1.e-5f) return 139;
                }
                ++checks;
            }
        }
        printf("Splat decals: %u spatial fade checks across depth, color, lit and particle passes\n",checks);
    }
    printf("Masked particles: %u samples across 34 passes, billboard, ribbon, mesh and depth fade\n",maskSamples);
    printf("Particle layers: %u mesh, ribbon and billboard samples, stale depth rejected\n",spriteChecks);
    // Use overlapping quads with contrasting depths and normals, leaving
    // an uncovered border to detect leakage into Gamebryo-owned pixels.
    constexpr unsigned vw=128,vh=80;
    auto& panel=a.meshes[3];
    panel.mesh_id=4; panel.vb_stride=sizeof(LiveVertex); panel.vb_bytes=sizeof(vertices);
    panel.ib_bytes=sizeof(indices); panel.vb_data_offset=4096; panel.ib_data_offset=4096+sizeof(vertices);
    panel.pos_type=2; panel.pos_offset=0; panel.nrm_offset=12; panel.uv_offset=24;
    for(auto& v:vertices) v.nrm={0,0,1};
    memcpy(a.data+4096,vertices,sizeof(vertices));
    memcpy(a.data+panel.ib_data_offset,indices,sizeof(indices));
    panel.ready=2; a.mesh_count=4;
    // Isolate the baked-light, specular and material mask paths of the
    // static environments. No added dynamic-light contribution or shadows.
    renderer.set_visuals(0);
    auto& neutral=t.textures[6];
    neutral.tex_id=7; neutral.width=neutral.height=neutral.mip_count=1;
    neutral.format=TexFormat::RGBA8; neutral.row_pitch=neutral.data_bytes=4;
    neutral.data_offset=4*tex.data_bytes;
    const uint32_t neutralPixel=0xffff8080u;
    memcpy(t.data+neutral.data_offset,&neutralPixel,4);
    neutral.ready=2; t.tex_count=8;
    auto& reflection=t.textures[8];
    reflection.tex_id=9; reflection.width=reflection.height=2; reflection.mip_count=1;
    reflection.format=TexFormat::RGBA8; reflection.row_pitch=8; reflection.data_bytes=16;
    reflection.data_offset=4*tex.data_bytes+32;
    const uint8_t reflectionPixels[]={32,64,96,255, 128,32,16,255, 64,160,32,255, 48,96,176,255};
    memcpy(t.data+reflection.data_offset,reflectionPixels,sizeof(reflectionPixels));
    reflection.ready=2; t.tex_count=9;
    for (unsigned kind=0;kind<22;++kind) for (unsigned step=0;step<=(kind>=11?10:8);++step) {
        for (auto& v:vertices) {
            v.color={.25f,.32f,.4f,step/8.f};
            v.uv={.125f,.125f};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        panel.update_seq=kind*9+step+1;
        auto* slot=shm.begin_write(0);
        if (!slot) return 70;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=4; dc.material_hash=3;
        if (kind) dc.material_hash|=(uint64_t(4)<<16)|(uint64_t(5)<<32);
        dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        dc.camera.camera_pos[2]=10000;
        for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        auto& surface=dc.surface;
        surface.shader_flags=4|256|(kind?8|16:0)|(kind==2?32:0);
        surface.harmonics[1][2]=1;
        surface.harmonics[2][0]=12;
        surface.harmonics[3][0]=.2f;
        // Plain blends interpolate the two pigments by vertex alpha alone.
        // The non-DL program uses unscaled vertex RGB for its highlight.
        if (kind>=16) {
            // Exercise the captured register banks with active point and cone lights.
            const bool cheap=kind>=19;
            const unsigned layout=(kind-16)%3, count=layout==2?4:layout+1;
            const unsigned spots=count-1, point=1+4*spots, mask=cheap?3:4;
            const bool full=kind==18 && step<2;
            head.shadow_width=full?2560:2; head.shadow_height=full?1440:2;
            for (unsigned i=0;i<head.shadow_width*head.shadow_height;++i)
                slot->shadow[i]=(uint32_t(step*16)<<24)|0x4080c0u;
            surface.shader_flags=4|128|(cheap?0:256);
            surface.harmonics[7][2]=cheap?9:8;
            surface.harmonics[6][0]=step/8.f;
            surface.harmonics[6][3]=107;
            dc.material_hash=3ull|(7ull<<16)|((step&1?3ull:4ull)<<32);
            surface.emission_texture=9;
            float v[16][4]{},p[18][4]{};
            v[0][0]=7500; v[0][2]=10000;
            v[point][0]=-6000; v[point][2]=8000;
            v[point+1][0]=.8f; v[point+1][1]=.00002f; v[point+1][3]=20000;
            p[0][0]=12; p[1][0]=.55f;
            for (unsigned i=0;i<spots;++i) {
                const unsigned a=1+4*i, b=mask+spots+1+2*i;
                v[a][0]=p[b][0]=-6000; v[a][2]=p[b][2]=8000;
                v[a+1][2]=-1;
                v[a+2][0]=.7f; v[a+2][3]=20000;
                v[a+3][1]=.55f+.0625f*i;
                v[point+2][i]=2;
                p[mask+i][i]=1;
                p[mask+i][3]=.125f;
                p[b+1][0]=.38f; p[b+1][2]=.52f;
            }
            const unsigned color=mask+1+3*spots;
            p[color][0]=.2f; p[color][2]=.35f;
            p[color+2][0]=1; p[color+3][0]=3;
            em2dx::scene::pack_floor_lights(dc,count,v,p,cheap);
        } else if (kind==14 || kind==15) {
            surface.shader_flags=4|(kind==14?256:0);
            surface.harmonics[7][2]=float(kind-6);
            surface.harmonics[6][0]=step/8.f;
            surface.harmonics[6][3]=107;
            for (int i=0;i<3;++i) surface.harmonics[0][i]=.125f;
            dc.material_hash=3ull|(7ull<<16)|((step&1?3ull:4ull)<<32);
            surface.emission_texture=9;
            dc.camera.camera_pos[0]=(step&2)?-7500.f:7500.f;
            dc.camera.camera_pos[2]=(step&4)?-10000.f:10000.f;
            if (step==8) {
                for (int i:{0,10}) dc.world[i]=dc.camera.view_proj[i]=-1;
                for (int i:{0,2}) dc.camera.camera_pos[i]*=-1;
            }
        } else if (kind==13) {
            surface.shader_flags=4|256;
            surface.harmonics[7][2]=7;
            surface.harmonics[4][0]=surface.harmonics[5][1]=1;
            surface.harmonics[6][2]=step/8.f;
            dc.material_hash=3ull|(7ull<<16)|(3ull<<32);
            surface.emission_texture=(step&1)?3:5;
        } else if (kind==9) {
            surface.shader_flags=4|256;
            surface.harmonics[7][2]=3;
            surface.harmonics[4][0]=surface.harmonics[5][1]=1;
            surface.harmonics[6][2]=step/8.f;
            dc.material_hash=3ull|(7ull<<16)|(4ull<<32);
            surface.emission_texture=(step&1)?3:4;
        } else if (kind==10) {
            surface.shader_flags=4|256;
            surface.harmonics[7][2]=4;
            surface.alpha_flags=512|(6<<10);
            surface.alpha_ref=32;
            dc.material_hash=3ull|(7ull<<16)|(5ull<<32);
        } else if (kind==11 || kind==12) {
            surface.shader_flags=4;
            surface.harmonics[7][2]=kind==11?5.f:6.f;
            surface.harmonics[0][0]=surface.harmonics[1][1]=.5f;
            surface.harmonics[0][3]=surface.harmonics[1][3]=.25f;
            surface.harmonics[1][2]=0;
            surface.harmonics[2][0]=1;
            surface.harmonics[3][0]=surface.harmonics[4][0]=1;
            surface.harmonics[3][1]=step/8.f;
            surface.harmonics[3][2]=.25f;
            surface.harmonics[5][0]=surface.harmonics[5][1]=step/8.f;
            surface.harmonics[6][0]=surface.harmonics[6][2]=1;
            dc.material_hash=kind==11?(2ull|(2ull<<16)):5ull;
        } else if (kind==5 || kind==6) {
            dc.material_hash=3|(uint64_t(4)<<16);
            surface.shader_flags=4|8|256;
            if (kind==6) surface.harmonics[3][0]=.5f;
        } else if (kind==7 || kind==8) {
            bool metal=kind==8;
            dc.material_hash=3|(uint64_t(7)<<16)|(uint64_t(metal && (step&1)?3:4)<<32);
            surface.shader_flags=4|256;
            surface.emission_texture=metal?4:7;
            surface.harmonics[7][2]=metal?2.f:1.f;
            surface.harmonics[4][0]=surface.harmonics[5][1]=1;
            surface.harmonics[6][0]=step/8.f;
        } else if (kind>=3) {
            dc.material_hash=3|(uint64_t(7)<<16)|(uint64_t(5)<<32);
            surface.shader_flags=4|256|kEmission;
            surface.emission_texture=6;
            surface.harmonics[4][0]=(step&1)?.5f:-1.f;
            surface.harmonics[4][1]=(step&2)?-.5f:1.f;
            surface.harmonics[4][2]=2.f;
            const float tint[4]={.75f,.5f,.25f,.625f};
            for (int i=0;i<4;++i) surface.harmonics[5][i]=kind==4?tint[i]:1.f;
        }
        if (step>8) {
            dc.material_hash|=1ull<<48;
            surface.shader_flags|=4096;
            dc.ear_rows[3][0]=-.25f; dc.ear_rows[3][3]=1;
            dc.ear_rows[5][0]=1;
            surface.harmonics[8][0]=float(step==9);
        }
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 71;
        auto pixel=shm.channel()->rgba[h/2*w+w/2];
        if ((pixel>>24)!=((kind==10 && step<4) || step==10?0u:255u)) { printf("Static coverage mismatch kind=%u step=%u rgba=%08x\n",kind,step,pixel); return 72; }
        if (samples && step<=8) output<<90001+kind<<",0,0,"<<step<<",0,"<<pixel<<'\n';
    }
    unsigned propReference=0;
    for (unsigned pass=0;pass<40;++pass) {
      const bool maskedGlint=pass>=36;
      const bool metal=pass>=32 && !maskedGlint;
      const bool glint=pass>=28 && !metal;
      unsigned kind=metal?5:glint?2:pass%7;
      const unsigned layout=pass<28?pass/7:em2dx::scene::prop_light_layout(em2dx::scene::prop_bank(pass));
      for (unsigned trial=0;trial<(kind>=5?36:20);++trial) {
        const unsigned count=kind>=5?32:16;
        const unsigned step=trial<count?trial:count-1;
        auto& entry=a.meshes[2];
        for (unsigned i=0;i<4;++i) {
            float v[24]={(i&1)?1.f:-1.f,(i&2)?-1.f:1.f,.5f,
                0,(step&4)?.6f:0.f,(step&4)?.8f:1.f,(step&1)?.75f:.25f,(step&2)?.75f:.25f,
                .375f,.5f,.25f,maskedGlint && !(step&4)?.25f:.75f,1,0,0,(step&8)?-1.f:1.f};
            memcpy(a.data+entry.vb_data_offset+i*entry.vb_stride,v,sizeof(v));
        }
        ++entry.update_seq;
        auto* slot=shm.begin_write(0);
        if (!slot) return 140;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        head.shadow_width=head.shadow_height=2;
        for (unsigned i=0;i<4;++i) slot->shadow[i]=(uint32_t((step%16)*16)<<24)|0x4080c0u;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=3;
        dc.material_hash=8|(6ull<<16)|(kind>=2?8ull<<32:0);
        dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        dc.surface.shader_flags=kProp|128;
        float vs[15][4]{},ps[17][4]{};
        vs[0][0]=vs[1][1]=vs[2][2]=1;
        vs[3][0]=90; vs[4][0]=75; vs[5][0]=120; vs[6][2]=2;
        for (int j=7;j<15;++j) for (int c=0;c<3;++c) vs[j][c]=float((j+1)*(c+1)-17);
        ps[0][0]=ps[1][0]=ps[1][1]=.5f;
        unsigned d=kind==1;
        ps[2][0]=.625f; ps[2+d][2]=1;
        ps[3+d][0]=3; ps[4+d][0]=.625f;
        ps[5+d][0]=.375f; ps[5+d][1]=.25f; ps[5+d][2]=.125f;
        ps[6+d][0]=.5f; ps[6+d][2]=.75f;
        if (!d) {ps[7][0]=1; ps[7][1]=.5f; ps[7][2]=.25f; ps[7][3]=.75f;}
        ps[8][0]=.75f; ps[8][1]=.625f; ps[8][2]=.5f;
        if (kind>=5) {
            dc.material_hash=2|(6ull<<16)|(9ull<<32);
            dc.surface.emission_texture=8;
            auto& state=dc.surface.lights[1].attenuation;
            state[0]=float(step<16); state[1]=float((step&4)!=0); state[2]=float((step&8)!=0);
            memset(ps,0,sizeof(ps));
            ps[0][0]=ps[1][1]=ps[2][2]=1;
            ps[3][0]=1.625f; ps[4][1]=1;
            ps[5][0]=ps[6][0]=ps[6][1]=.5f; ps[7][2]=1;
            ps[8][0]=2; ps[9][0]=.375f;
            ps[10][0]=.5f; ps[10][1]=.375f; ps[10][2]=.25f;
            ps[11][0]=.5f; ps[11][2]=.75f;
            ps[12][0]=1; ps[12][1]=.75f; ps[12][2]=.5f; ps[12][3]=.625f;
            ps[13][0]=.75f;
            unsigned extra=kind==6;
            ps[13+extra][0]=.4f; ps[14+extra][0]=.875f; ps[15+extra][0]=6;
        }
        auto metalDraw=[&](const float v[][4],const float p[][4]) {
            float m[27][4]{};
            memcpy(m,p,48);
            memcpy(m[3],p[5],32);
            constexpr float opacity[]={.875f,.625f,.75f,1.f,191.f/255,192.f/255,254.f/255,.5f};
            m[5][0]=opacity[step%8];
            memcpy(m[6],p[3],32);
            const unsigned offset=layout==3?10:layout==2?4:layout;
            memcpy(m[8],p[7],(5+offset)*16);
            auto floor=m[13+offset];
            floor[0]=.08f; floor[1]=.05f; floor[2]=.1f;
            m[14+offset][0]=.75f; m[15+offset][0]=2; m[16+offset][0]=.25f;
            em2dx::scene::pack_metal_prop(dc,layout,v,m);
        };
        auto glintDraw=[&](const float v[][4],const float p[][4]) {
            float g[21][4]{};
            memcpy(g,p,32);
            g[2][0]=(step&1)?.5f:0.f; g[2][1]=(step&2)?.5f:0.f;
            g[3][0]=g[4][1]=.5f;
            g[3][3]=g[4][3]=.25f;
            const unsigned spots=layout==3?3:layout==2?1:0;
            const unsigned extras=spots*3+(layout!=0);
            memcpy(g[5],p[3+extras],32);
            memcpy(g[7],p[3+spots],16*(extras-spots));
            memcpy(g[7+extras-spots],p[2],16*(1+spots));
            memcpy(g[8+extras],p[5+extras],32);
            g[10+extras][3]=step/24.f;
            em2dx::scene::pack_glint_prop(dc,layout,v,g,maskedGlint);
            if (maskedGlint) {
                dc.material_hash=8|(6ull<<16)|(9ull<<32);
                dc.surface.emission_texture=8;
            }
            dc.surface.specular[3]=1;
        };
        if (layout) {
            float litVS[20][4]{},litPS[18][4]{};
            memcpy(litVS,vs,48);
            litVS[3][0]=litVS[4][1]=litVS[5][2]=1;
            memcpy(litVS[6],vs[3],64);
            litVS[10][0]=.75f; litVS[10][2]=1.5f+float(step%4)*2;
            litVS[11][0]=1; litVS[11][1]=.04f; litVS[11][2]=.01f; litVS[11][3]=1.25f;
            memcpy(litVS[12],vs[7],128);
            unsigned slot=kind>=5?8:kind==1?4:3;
            for (unsigned i=0;i<17;++i) memcpy(litPS[i+(i>=slot)],ps[i],16);
            litPS[slot][0]=.75f; litPS[slot][1]=.5f; litPS[slot][2]=.375f;
            if (layout>=2) {
                const unsigned spots=layout==3?3:1;
                float sv[33][4]{},sp[27][4]{};
                memcpy(sv,litVS[6],48);
                sv[3][0]=4;
                memcpy(sv[4],litVS,96);
                memcpy(sv[10],litVS[9],16);
                sv[11][0]=.5f; sv[11][2]=3;
                sv[12][2]=(step%4==3)?1.f:-1.f;
                sv[13][0]=1; sv[13][1]=.05f; sv[13][2]=.01f; sv[13][3]=1;
                sv[14][1]=(step&4)?.8f:.5f;
                memcpy(sv[11+4*spots],litVS[10],160);
                for (unsigned i=0;i<18;++i) memcpy(sp[i+(i>=slot?3*spots:0)],litPS[i],16);
                sp[slot][step%3]=1;
                sp[slot+spots][0]=.5f; sp[slot+spots][2]=3;
                auto* color=sp[slot+spots+1];
                color[0]=.875f; color[1]=.75f; color[2]=.625f;
                if (spots==3) {
                    sv[3][1]=3; sv[3][2]=2;
                    sv[15][0]=-.75f; sv[15][2]=2;
                    sv[16][2]=step%4==3?1.f:-1.f;
                    sv[17][0]=.9f; sv[17][2]=.02f; sv[17][3]=2;
                    sv[18][1]=.4f;
                    sv[19][1]=.75f; sv[19][2]=4;
                    sv[20][2]=step%4==3?1.f:-1.f;
                    sv[21][0]=1; sv[21][1]=.1f; sv[21][3]=3;
                    sv[22][1]=.6f;
                    sp[slot+1][(step+1)%3]=.5f; sp[slot+1][3]=.125f;
                    sp[slot+2][(step+2)%3]=1;
                    memcpy(sp[slot+5],sv[15],16); sp[slot+6][1]=.625f;
                    memcpy(sp[slot+7],sv[19],16); sp[slot+8][2]=.75f;
                }
                if (metal) metalDraw(sv,sp); else if (glint) glintDraw(sv,sp); else em2dx::scene::pack_spot_prop(dc,kind,sv,sp,spots);
            } else if (metal) metalDraw(litVS,litPS);
            else if (glint) glintDraw(litVS,litPS);
            else em2dx::scene::pack_lit_prop(dc.surface,kind,litVS,litPS);
        } else if (metal) metalDraw(vs,ps);
        else if (glint) glintDraw(vs,ps);
        else em2dx::scene::pack_prop(dc.surface,kind,vs,ps);
        if (trial==count || trial==count+1) {
            dc.surface.shader_flags|=4096;
            dc.material_hash|=1ull<<48;
            dc.ear_rows[3][0]=-.25f; dc.ear_rows[3][3]=1;
            dc.ear_rows[5][0]=1;
            dc.surface.harmonics[8][3]=float(trial==count);
        } else if (trial>=count+2) {
            dc.surface.alpha_flags=512|(4<<10);
            // The last masked sample has green 96 and vertex alpha
            // .75. After the VS doubles alpha, GREATER must switch at 144.
            dc.surface.alpha_ref=maskedGlint?(trial==count+2?143:144):(trial==count+2?0:255);
        }
        // Exercise the real prop packers with native IDs before checking
        // the rendered material, projection and alpha against the archive.
        if (layout) {
            SceneSurface native{};
            native.light_count=dc.surface.light_count;
            for (unsigned i=0;i<native.light_count && i<4;++i) {
                auto& light=native.lights[native.light_count-1-i];
                const auto packed=bindings::WorldEmitter::from_prop(dc,i);
                light.vector[0]=packed.vector.x; light.vector[1]=packed.vector.y;
                light.vector[2]=packed.vector.z; light.vector[3]=i?4.f:2.f;
                light.set_node_id(0xabcd0010u+i);
            }
            em2dx::scene::attach_prop_nodes(dc,native);
            for (unsigned i=0;i<native.light_count && i<4;++i)
                if (!bindings::WorldEmitter::from_prop(dc,i).same_node(
                    bindings::WorldEmitter::from_native(native.lights[native.light_count-1-i]))) return 226;
        }
        // A nearer draw on an unrelated texture must not appear over a
        // clipped prop, even with Z writes off. Alternate submission order.
        if (trial==count+1 || trial==count+3) {
            head.draw_count=2;
            slot->draws[1]=dc;
            auto& other=slot->draws[trial==count+1?0:1];
            other.target=2;
            other.depth=1|(4<<2);
            other.surface.shader_flags=kProp|128;
            other.surface.alpha_flags=0;
            other.world[14]=-.25f;
        }
        shm.end_write(0); renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 141;
        auto pixel=shm.channel()->rgba[h/2*w+w/2];
        if (trial>=count) {
            if (pixel!=(trial%2?0:propReference)) return 143;
            continue;
        }
        propReference=pixel;
        if (!pixel) return 142;
        if (trial==0 || ((metal || maskedGlint) && trial<16)) {
            renderer.set_visuals(kWorldLighting | ((metal || maskedGlint) && trial>=8?kAllVisuals:0));
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 173;
            auto relit=shm.channel()->rgba[h/2*w+w/2];
            // opaque_overlay.hpp writes ink depth on exact alpha 254.
            // The two 254/255 metal probes must retain that source byte
            // in Classic and escape it to 255 in either World composite.
            const bool reserved=metal && step%8==6;
            const bool opacityOK=reserved ? (pixel>>24)==254 && (relit>>24)==255 :
                (pixel>>24)==(relit>>24) && (relit>>24)!=254;
            if (!opacityOK || (trial==0 && (!(relit&0xffffff) || pixel==relit))) {
                fprintf(stderr,"World prop %u failed, original=%08x relit=%08x\n",pass,pixel,relit);
                ++errors;
            }
            renderer.set_visuals(0);
            ++frames;
        }
        if (samples) output<<91000+pass<<",0,0,"<<step<<",0,"<<pixel<<'\n';
    }
    }
    printf("Props: 832 lighting, reflection, metal and glint samples plus 160 projector and alpha test checks\n");
    printf("World lighting: 40 prop variants, 64 metal and 64 masked glint opacity checks across both composites\n");
    printf("Target isolation: 72 foreign color draws with depth writes disabled excluded\n");
    // Run all bloom programs with the enhancement stack enabled to detect
    // accidental processing of this intermediate target. Vary UVs and RGBA.
    renderer.set_visuals(kAllVisuals);
    std::array<SceneDrawCmd,16> glowCommands{};
    std::vector<SceneDrawCmd> environmentDraws[2];
    auto remember=[&](const SceneDrawCmd& dc) {
        environmentDraws[depth_layer(dc.surface.shader_flags)].push_back(dc);
    };
    for (unsigned mode=0;mode<16;++mode) for (unsigned trial=0;trial<(mode==4?16u:8u);++trial) {
        const unsigned step=trial%8;
        const bool tinted=trial>=8;
        for (auto& v:vertices) {
            v.uv={(step&1)?.75f:.25f,(step&2)?.75f:.25f};
            v.color=mode==13?DirectX::XMFLOAT4{1,0,0,(step&4)?-1.f:1.f}:
                DirectX::XMFLOAT4{.625f,.25f,(step&4)?.75f:.125f,step/7.f};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        panel.update_seq=118+mode*16+trial;
        auto* slot=shm.begin_write(0);
        if (!slot) return 73;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=4;
        dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        dc.surface.shader_flags=glow_program(mode);
        for(unsigned i=0;i<glow_textures(dc.surface.shader_flags);++i) {
            unsigned id=mode==13 && i==2?5:6;
            dc.material_hash|=uint64_t(id)<<(16*i);
        }
        float rows[9][4]={{.5f,.75f,.375f,.875f},{.75f,.5f,.875f,.25f},{.125f,.625f,.375f,0}};
        for (int i=0;i<4;++i) rows[6][i]=tinted?.5f:1.f;
        if (mode==9) rows[0][1]=.5f;
        if (mode==12) { rows[0][0]=2; rows[2][0]=.25f; rows[2][1]=-.25f; }
        if (mode==13) {
            for (int j=0;j<5;++j) for (int i=0;i<4;++i) rows[j][i]=float(i==j%3);
            rows[5][0]=.125f;
        }
        if (mode==14) {
            rows[6][1]=rows[6][2]=0; rows[7][1]=1; rows[8][0]=.5f;
            rows[0][0]=1;
        }
        memcpy(dc.surface.harmonics,rows,sizeof(rows));
        if (trial==5) glowCommands[mode]=dc;
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 74;
        auto pixel=shm.channel()->rgba[h/2*w+w/2];
        if (samples) output<<glow_program(mode)<<','<<unsigned(tinted)<<",0,"<<step<<",0,"<<pixel<<'\n';
    }
    // Measure the raw opaque surface before the presentation composite.
    renderer.set_visuals(0);
    // Red title and blue image with distinct green masks. The nonuniform
    // 2x2 mask alternates between title and image to expose UV errors.
    for (unsigned step=0;step<32;++step) {
        for (auto& v:vertices) v.uv={(step&1)?.75f:.25f,(step&2)?.75f:.25f};
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        auto* slot=shm.begin_write(0);
        if (!slot) return 223;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=4;
        dc.camera.flags=1; dc.cull=1; dc.depth=1|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        auto& s=dc.surface;
        s.shader_flags=kProjectorScreen;
        dc.material_hash=3ull|(uint64_t((step&4)?5:9)<<16)|(2ull<<32)|(4ull<<48);
        s.emission_texture=(step&4)?9:5;
        s.harmonics[0][0]=(step%5)*.25f;
        s.harmonics[0][1]=(step%3)*.25f;
        s.harmonics[0][3]=step?1.f:0.f;
        s.harmonics[1][0]=1-(step%4)*.125f;
        s.harmonics[2][0]=(step&8)?.375f:0;
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 224;
        const auto pixel=shm.channel()->rgba[h/2*w+w/2];
        if ((pixel>>24)!=255 || (!step && (pixel&0xffffff)) || (step && !(pixel&0xffffff))) return 225;
        if (samples) output<<kProjectorScreen<<",0,0,"<<step<<",0,"<<pixel<<'\n';
    }
    printf("Projector screen: 32 title, blend, fade, warp and image samples\n");
    // Gen3_VertexColor uses only position and COLOR0, including zero input alpha.
    for (unsigned step=0;step<16;++step) {
        for (auto& v:vertices)
            v.color={step/16.f,(15-step)/32.f,((step*7)%16)/16.f,(step&1)?1.f:0.f};
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        auto* slot=shm.begin_write(0);
        if (!slot) return 220;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=4;
        dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        dc.surface.shader_flags=kVertexColor;
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 221;
        auto pixel=shm.channel()->rgba[h/2*w+w/2];
        if ((pixel>>24)!=255 || abs(int(pixel&255)-int(roundf(255.f*(std::min)(1.f,step/8.f))))>1) {
            fprintf(stderr,"Vertex color mismatch step=%u output=%08x\n",step,pixel);
            return 222;
        }
        if (samples) output<<kVertexColor<<",0,0,"<<step<<",0,"<<pixel<<'\n';
    }
    renderer.set_visuals(kAllVisuals);
    printf("Vertex color: 16 untextured passes with opaque output verified\n");
    for (unsigned mode=0;mode<=21;++mode) for (unsigned step=0;step<16;++step) {
        if (mode==19) continue; // Separate depth writer layouts below.
        for (auto& v:vertices) {
            v.uv={(step&1)?.75f:.25f,(step&2)?.75f:.25f};
            v.color={.125f,.375f,.25f,(step+1)/16.f};
            if (mode==20) v.color={(step&8)?-1.f:1.f,0,0,1};
            v.nrm={0,0,1};
            if (mode==21) v.nrm={0,1,0};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        auto* slot=shm.begin_write(0);
        if (!slot) return 73;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=4;
        dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        dc.surface.shader_flags=scroll_program(mode);
        const unsigned maps[]={8,6,2};
        for (unsigned i=0;i<scroll_textures(mode);++i)
            dc.material_hash|=uint64_t(maps[i])<<(16*i);
        auto& rows=dc.surface.harmonics;
        const float shift=(step&4)?.5f:-.5f;
        rows[0][0]=shift; rows[1][1]=shift; rows[2][0]=rows[2][1]=shift;
        rows[6][2]=2;
        rows[7][0]=1.25f; rows[7][1]=2; rows[7][2]=(step&8)?.75f:.25f;
        dc.ear_rows[0][0]=dc.ear_rows[1][1]=1;
        dc.ear_rows[0][2]=shift;
        if (mode==21) {
            memset(rows,0,sizeof(rows));
            rows[0][0]=rows[1][1]=rows[2][2]=rows[3][0]=rows[4][1]=1;
            rows[5][0]=.0625f; rows[6][0]=(step&8)?1.f:.375f; rows[7][0]=2;
        }
        if (mode==20) {
            memset(rows,0,sizeof(rows));
            rows[0][0]=rows[1][1]=rows[2][2]=rows[3][0]=rows[4][1]=1;
            rows[5][0]=.7f; rows[5][1]=.25f;
            rows[6][0]=step/16.f;
            for (int j=0;j<3;++j) {
                rows[7][j]=.0625f; rows[8][j]=.25f;
                dc.surface.ambient[j]=.5f;
            }
            dc.surface.diffuse[0]=2;
            dc.surface.emissive[2]=2;
        }
        if (mode==16) dc.ear_rows[0][0]=shift;
        if (mode==17) {
            dc.ear_rows[2][0]=dc.ear_rows[3][1]=dc.ear_rows[4][0]=dc.ear_rows[5][1]=1;
            dc.ear_rows[3][2]=shift; dc.ear_rows[4][2]=-shift;
        }
        if (mode==18) {
            memset(rows,0,sizeof(rows));
            rows[0][0]=.625f; rows[0][1]=.25f; rows[0][2]=.375f; rows[0][3]=.875f;
            rows[1][2]=shift; rows[2][2]=(step&2)?.5f:-.5f; rows[3][2]=1;
        }
        for (unsigned i=0;i<3;++i) {
            auto* state=mode==17?rows[3+i]:dc.ear_rows[2+i];
            state[0]=1;
            state[1]=float((step>>i)&1);
        }
        if (mode==2) {
            rows[0][0]=rows[1][1]=rows[2][0]=rows[3][1]=1;
            rows[2][1]=0; rows[4][0]=shift; rows[5][1]=shift;
        }
        if (mode==3 || mode==7 || mode==11) {
            unsigned n=scroll_textures(mode);
            rows[n][0]=3; rows[n+1][0]=.5f; rows[n+2][0]=.2f;
        }
        if (scroll_depth(mode)) rows[mode==12?0:scroll_textures(mode)][0]=.32f;
        if (mode==5 || mode==9 || mode==13) {
            unsigned n=mode==13?0:scroll_textures(mode);
            rows[n][0]=.5f; rows[n+1][0]=.32f;
        }
        if (step==5) remember(dc);
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 118;
        auto pixel=shm.channel()->rgba[h/2*w+w/2];
        if (samples) output<<scroll_program(mode)<<",0,0,"<<step<<",0,"<<pixel<<'\n';
    }
    printf("Environment: 21 paired passes, 336 scrolling, cutoff and vertex color samples\n");
    for (unsigned layout=0;layout<4;++layout) for (unsigned step=0;step<16;++step) {
        constexpr float green[]={.1f,.479f,.48f,.7f,.899f,.9f,.95f,1.f};
        for (auto& v:vertices) {
            v.pos.z=.25f+.025f*step;
            v.uv={.25f,.75f};
            v.color={.625f,green[step%8],.25f,1};
            v.nrm={0,0,1};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        auto* slot=shm.begin_write(0);
        if (!slot) return 130;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=4;
        dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        dc.camera.view_proj[15]=(step&8)?1.25f:1.f;
        dc.surface.shader_flags=scroll_program(19);
        auto& rows=dc.surface.harmonics;
        rows[8][0]=float(layout);
        if (layout==1) {
            for (unsigned i=0;i<3;++i) dc.ear_rows[i][i]=1;
            dc.ear_rows[2][3]=.125f;
            dc.ear_rows[5][3]=-.2f;
        } else if (layout>=2) {
            rows[0][0]=step*.8f;
            rows[1][0]=-.65f*step; rows[2][0]=.2f;
            rows[3][0]=4; rows[3][1]=2;
        }
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 131;
        auto pixel=shm.channel()->rgba[h/2*w+w/2];
        if ((pixel>>24)!=255) return 132;
        if (samples) output<<scroll_program(19)<<','<<layout<<",0,"<<step<<",0,"<<pixel<<'\n';
    }
    printf("Depth writer: 64 rigid, ear, lava and pool samples\n");
    unsigned waveSamples=0;
    for (unsigned mode=0;mode<7;++mode) for (unsigned wave=0;wave<2;++wave) {
      if (mode!=1 && wave!=(mode==4 || mode==5)) continue;
      for (unsigned reverse=0;reverse<2;++reverse) for (unsigned step=0;step<=8;++step) {
        for (auto& v:vertices) {
            v.pos.z=.37f;
            v.uv={.25f,step==3?.25f:.75f};
            v.color={1,1,1,reverse && step%2?.25f:.875f};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        auto* slot=shm.begin_write(0);
        if (!slot) return 73;
        slot->header=SceneSnapshotHeader{};
        auto& head=slot->header;
        head.frame_index=++frames; head.width=w; head.height=h;
        head.draw_count=1; head.scene_target=1;
        auto& dc=slot->draws[0];
        dc=SceneDrawCmd{};
        dc.target=1; dc.index_count=6; dc.mesh_hash=4;
        dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
        dc.camera.viewport[2]=dc.camera.viewport[3]=1;
        for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
        dc.surface.shader_flags=alpha_program(mode)|(wave?kWave:0);
        dc.material_hash=6|(mode==2 || mode==5?0:1<<16);
        auto& rows=dc.surface.harmonics;
        rows[0][0]=.5f; rows[3][3]=1;
        rows[4][0]=step/8.f-.15f; rows[5][0]=2;
        rows[6][0]=mode==1?float(reverse):.75f;
        rows[6][1]=.25f; rows[7][0]=-.5f; rows[7][1]=.5f;
        float phases[6][4]{}, params[19][4]{};
        constexpr unsigned offsets[]={0,13,16,4,7,10};
        for (int i=0;i<6;++i) {
            unsigned j=offsets[i];
            phases[i][0]=.37f*i+.13f*step;
            params[j][0]=.015f*(i+1);
            params[j+1][0]=.6f+.1f*i;
            params[j+2][0]=1+.2f*i; params[j+2][1]=-.5f;
        }
        params[3][0]=reverse?1-step/8.f:step/8.f;
        if (wave) pack_waves(dc,phases,params);
        if (!reverse && step==5) remember(dc);
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 74;
        for (unsigned band=0;band<8;++band) {
            auto pixel=shm.channel()->rgba[h/2*w+band*8+4];
            if (!pixel) return 102;
            if (samples) output<<alpha_program(mode)<<','<<wave<<','<<reverse<<','<<step<<','<<band<<','<<pixel<<'\n';
            ++waveSamples;
        }
      }
    }
    printf("Wave masks: %u samples including rigid depth, dual wave banks and color edges\n",waveSamples);
    for (auto& v:vertices) v.pos.z=.5f;
    for (auto& v:vertices) {v.uv={.125f,.125f}; v.color={.25f,.32f,.4f,1};}
    memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
    ++panel.update_seq;
    {
        // Render the same screen region sixteen times with different materials.
        // Distinct tiles must retain overlapping pixels, including fractional alpha.
        constexpr UINT aw=256,ah=192;
        auto& rigid=a.meshes[4];
        rigid.mesh_id=5; rigid.vb_stride=sizeof(LiveVertex);
        rigid.vb_bytes=sizeof(vertices); rigid.ib_bytes=sizeof(indices);
        rigid.vb_data_offset=8192; rigid.ib_data_offset=8192+sizeof(vertices);
        rigid.pos_type=2; rigid.pos_offset=0; rigid.nrm_offset=12; rigid.uv_offset=24;
        for (unsigned i=0;i<4;++i) {
            vertices[i].uv={(i&1)?.875f:.125f,(i&2)?.875f:.125f};
            vertices[i].color={1,.25f,.375f,.625f};
        }
        memcpy(a.data+rigid.vb_data_offset,vertices,sizeof(vertices));
        memcpy(a.data+rigid.ib_data_offset,indices,sizeof(indices));
        rigid.ready=2; a.mesh_count=5;
        SketchHistory glowHistory;
        auto stable=[](uint64_t id){return id==5;};
        auto begin=[&]() {
            auto* slot=shm.begin_write(0);
            if (slot) {
                slot->header=SceneSnapshotHeader{};
                auto& head=slot->header;
                head.frame_index=++frames; head.width=aw; head.height=ah;
                head.draw_count=1; head.scene_target=1;
            }
            return slot;
        };
        auto submit=[&]() {
            shm.end_write(0); renderer.poll_shm_frame(shm);
            return renderer.capture_bmp(shm,geometry,textures,nullptr,aw,ah,false);
        };
        unsigned matched=0, drawsChecked=0, submissions=0;
        for (auto& group:environmentDraws) {
            for (size_t base=0;base<group.size();base+=8) {
                SketchHistory history;
                std::vector<uint32_t> pixels;
                const auto end=(std::min)(base+8,group.size());
                for (size_t i=base;i<end;++i) {
                    auto& dc=group[i];
                    dc.mesh_hash=5;
                    dc.camera.view_proj[0]=dc.camera.view_proj[5]=.15625f;
                    dc.camera.view_proj[12]=.0234375f;
                    auto* single=begin();
                    if (!single) return 119;
                    single->draws[0]=dc;
                    if (!submit()) return 120;
                    for(int y=80;y<112;++y) for(int x=110;x<152;++x)
                        pixels.push_back(shm.channel()->rgba[y*aw+x]);
                    history.observe(dc,1,1,aw,ah,1);
                }
                auto* batch=begin();
                if (!batch) return 121;
                const auto& first=group[base];
                history.observe(first,2,1,aw,ah,1);
                batch->header.draw_count=history.prepare(first,batch->draws,stable);
                if (batch->header.draw_count!=end-base || !submit()) return 122;
                ++submissions;
                history.uploaded(shm.channel()->sketches,stable);
                unsigned index=0;
                for (size_t i=base;i<end;++i) {
                    const auto tile=history.observe(group[i],2,1,aw,ah,1);
                    if (tile.channel!=1) return 123;
                    for (int y=80;y<112;++y) for (int x=110;x<152;++x) {
                        const int u=x+tile.dx,v=y+tile.dy;
                        if (u<0 || v<0 || u>=shm.channel()->color_region.right ||
                            v>=shm.channel()->color_region.bottom ||
                            pixels[index++]!=shm.channel()->rgba[v*aw+u]) return 124;
                        ++matched;
                    }
                    ++drawsChecked;
                    auto change=group[i];
                    change.ear_rows[0][0]+=.25f;
                    if (history.observe(change,2,1,aw,ah,1).channel) return 125;
                    change=group[i]; change.surface.harmonics[7][1]+=.1f;
                    if (history.observe(change,2,1,aw,ah,1).channel) return 126;
                    change=group[i]; change.texture_flags^=1;
                    if (history.observe(change,2,1,aw,ah,1).channel) return 127;
                }
                for (size_t i=base;i<end;++i)
                    if (!history.observe(group[i],3,1,aw,ah,1).channel) return 128;
            }
        }
        if (drawsChecked!=29) return 129;
        printf("Environment atlas: %u draws in %u submissions, %u identical pixels\n",drawsChecked,submissions,matched);
        std::array<std::vector<uint32_t>,16> individual;
        auto* channel=shm.channel();
        for (unsigned i=0;i<16;++i) {
            auto& dc=glowCommands[i];
            dc.mesh_hash=5;
            dc.camera.view_proj[0]=dc.camera.view_proj[5]=.15625f;
            dc.camera.view_proj[12]=.0234375f;
            auto* slot=begin();
            if (!slot) return 76;
            slot->draws[0]=dc;
            if (!submit()) return 77;
            auto box=channel->color_region;
            if (box.left>110 || box.right<152 || box.top>80 || box.bottom<112) return 78;
            for(int y=80;y<112;++y) for(int x=110;x<152;++x)
                individual[i].push_back(channel->rgba[y*aw+x]);
            glowHistory.observe(dc,1,1,aw,ah,1);
        }
        auto* slot=begin();
        if (!slot) return 79;
        auto& first=glowCommands[0];
        glowHistory.observe(first,2,1,aw,ah,1);
        slot->header.draw_count=glowHistory.prepare(first,slot->draws,stable);
        if (slot->header.draw_count!=16 || !submit()) return 80;
        glowHistory.uploaded(channel->sketches,stable);
        unsigned compared=0, different=0, worst=0;
        for (unsigned i=0;i<16;++i) {
            const auto tile=glowHistory.observe(glowCommands[i],2,1,aw,ah,1);
            if (tile.channel!=1 || tile.dx%2 || tile.dy%2) return 81;
            unsigned n=0;
            for (int y=80;y<112;++y) for (int x=110;x<152;++x) {
                const int u=x+tile.dx,v=y+tile.dy;
                if (u<0 || v<0 || u>=channel->color_region.right || v>=channel->color_region.bottom) return 82;
                if (individual[i][n++]!=channel->rgba[v*aw+u]) {
                    auto ref=individual[i][n-1],got=channel->rgba[v*aw+u];
                    unsigned delta=0;
                    for (unsigned b=0;b<32;b+=8) {
                        unsigned diff=unsigned(abs(int((ref>>b)&255)-int((got>>b)&255)));
                        if (diff>delta) delta=diff;
                    }
                    if (different++<4 || delta>worst)
                        fprintf(stderr,"Glow atlas mismatch mode=%u x=%d y=%d delta=%u %08x %08x offset=%d,%d\n",i,x,y,delta,ref,got,tile.dx,tile.dy);
                    if (delta>worst) worst=delta;
                }
                ++compared;
            }
        }
        if (different) {
            fprintf(stderr,"Glow differences=%u worst=%u\n",different,worst);
            return 83;
        }
        auto changed=first;
        changed.surface.harmonics[2][1]+=.1f;
        if (glowHistory.observe(changed,2,1,aw,ah,1).channel) return 84;
        changed=first; changed.material_hash^=1;
        if (glowHistory.observe(changed,2,1,aw,ah,1).channel) return 85;
        changed=first; changed.camera.view_proj[12]+=.1f;
        if (glowHistory.observe(changed,2,1,aw,ah,1).channel) return 86;
        for (const auto& dc:glowCommands)
            if (!glowHistory.observe(dc,3,1,aw,ah,1).channel) return 87;
        if (glowHistory.observe(first,3,1,aw,ah,2).channel) return 88;
        // Missing assets never claim space. A full-page draw blocks the
        // following candidate, which must stay eligible for a fresh request.
        slot=begin();
        if (!slot) return 89;
        slot->header.draw_count=3;
        for (int i=0;i<3;++i) {
            slot->draws[i]=first;
            slot->draws[i].surface.rgba_tile=1;
        }
        slot->draws[0].material_hash=0;
        auto& full=slot->draws[1].camera;
        full.view_proj[0]=full.view_proj[5]=1;
        full.view_proj[12]=0;
        if (!submit() || channel->sketches[0].channel || channel->sketches[1].channel!=1 ||
            channel->sketches[2].channel) return 90;
        slot=begin();
        if (!slot) return 91;
        slot->draws[0]=first;
        slot->draws[0].surface.rgba_tile=1;
        if (!submit() || channel->sketches[0].channel!=1 || channel->sketches[0].dx ||
            channel->sketches[0].dy || channel->sketches[1].channel) return 92;
        if (channel->rgba[96*aw+131]!=individual[0][16*42+21]) return 93;
        printf("Glow atlas: 16 draws in one submission, %u identical RGBA pixels, 16 static hits, stale inputs, overflow and missing assets checked\n",compared);
    }
    {
        // A non-unit normal moves the whole quad outside the original bounds.
        // Verify that both extremes survive readback while still cropping.
        auto& moving=a.meshes[5];
        moving.mesh_id=6; moving.vb_stride=sizeof(LiveVertex); moving.vb_bytes=sizeof(vertices);
        moving.ib_bytes=sizeof(indices); moving.vb_data_offset=12288;
        moving.ib_data_offset=12288+sizeof(vertices);
        moving.flags=2; moving.pos_type=2; moving.pos_offset=0; moving.nrm_offset=12; moving.uv_offset=24;
        for (unsigned i=0;i<4;++i) {
            vertices[i].pos={(i&1)?.1f:-.1f,(i&2)?-.25f:.25f,.5f};
            vertices[i].nrm={2,0,0}; vertices[i].color={1,1,1,1};
            vertices[i].uv={.25f,.75f};
        }
        memcpy(a.data+moving.vb_data_offset,vertices,sizeof(vertices));
        memcpy(a.data+moving.ib_data_offset,indices,sizeof(indices));
        moving.ready=2; a.mesh_count=6;
        for (int sign:{-1,1}) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 103;
            slot->header=SceneSnapshotHeader{};
            auto& head=slot->header;
            head.frame_index=++frames; head.width=w; head.height=h;
            head.draw_count=1; head.scene_target=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.target=1; dc.index_count=6; dc.mesh_hash=6; dc.material_hash=6;
            dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.surface.shader_flags=alpha_program(5)|kWave;
            dc.ear_rows[0][2]=sign*1.57079633f; dc.ear_rows[0][3]=.2f;
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 104;
            const auto& rect=shm.channel()->color_region;
            const int x=32+sign*13;
            if (rect.left<=0 || rect.right>=int(w) || rect.left>x || rect.right<=x ||
                (shm.channel()->rgba[h/2*w+x]>>24)!=240 || shm.channel()->rgba[h/2*w+32]) return 105;
        }
        for (int layout:{1,2,3}) for (int sign:{-1,1}) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 133;
            slot->header=SceneSnapshotHeader{};
            auto& head=slot->header;
            head.frame_index=++frames; head.width=w; head.height=h;
            head.draw_count=1; head.scene_target=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.target=1; dc.index_count=6; dc.mesh_hash=6;
            dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.surface.shader_flags=scroll_program(19);
            auto& rows=dc.surface.harmonics;
            rows[8][0]=float(layout);
            if (layout==1) {
                for (unsigned i=0;i<3;++i) dc.ear_rows[i][i]=1;
                dc.ear_rows[0][3]=sign*.4f;
            } else {
                rows[0][0]=sign*1.57079633f; rows[1][0]=sign>0?3.14159265f:0;
                rows[2][0]=.2f;
            }
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false)) return 134;
            const auto& rect=shm.channel()->color_region;
            const int x=32+sign*13;
            if (rect.left<=0 || rect.right>=int(w) || rect.left>x || rect.right<=x ||
                (shm.channel()->rgba[h/2*w+x]>>24)!=255 || shm.channel()->rgba[h/2*w+32]) return 135;
        }
        printf("Depth bounds: both displacement extremes for ears, lava and pools passed\n");
        printf("Wave bounds: both displacement extremes retained in cropped readbacks\n");
    }
    {
        auto& quad=a.meshes[6];
        quad.mesh_id=7; quad.vb_stride=sizeof(LiveVertex); quad.vb_bytes=sizeof(vertices);
        quad.ib_bytes=sizeof(indices); quad.vb_data_offset=16384;
        quad.ib_data_offset=quad.vb_data_offset+quad.vb_bytes;
        quad.pos_type=2; quad.pos_offset=0; quad.nrm_offset=12; quad.uv_offset=24;
        for (unsigned i=0;i<4;++i) {
            float x=float(i&1),y=float(i>>1);
            vertices[i].pos={x,y,0}; vertices[i].uv={x,y};
        }
        memcpy(a.data+quad.vb_data_offset,vertices,sizeof(vertices));
        memcpy(a.data+quad.ib_data_offset,indices,sizeof(indices));
        quad.ready=2; a.mesh_count=7;
        // Multiple snapshots share the frame number. A missing snapshot
        // must never reuse a previously successful composite.
        const auto frame=frames+1;
        unsigned opaque=0,partial=0,clear=0;
        for (unsigned step=0;step<9;++step) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 106;
            ++frames;
            auto& head=slot->header;
            head=SceneSnapshotHeader{};
            head.width=w; head.height=h; head.frame_index=frame; head.draw_count=1; head.scene_target=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.target=1; dc.index_count=6; dc.mesh_hash=7; dc.material_hash=6|(8u<<16);
            dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            dc.surface.shader_flags=kPaintScreen;
            auto& rows=dc.surface.harmonics;
            const unsigned tw=step<4?w:w/2,th=step<4?h:h/2;
            rows[0][0]=-1.f/w; rows[0][1]=1.f/h;
            rows[0][2]=1.5f/tw; rows[0][3]=1.5f/th;
            for (int i=1;i<=3;++i) rows[i][0]=rows[i][1]=1;
            rows[1][0]=float(step&1);
            rows[1][1]=float((step>>1)&1);
            if (step!=8) {
                head.shadow_width=tw; head.shadow_height=th;
                for (unsigned y=0;y<th;++y) for (unsigned x=0;x<tw;++x) {
                    unsigned blue=(x*7+y*11+step*5)%37;
                    unsigned green=100+((y+step)%3)*28,red=105+((x+step)%3)*24;
                    slot->shadow[y*tw+x]=0xff000000u|(red<<16)|(green<<8)|blue;
                }
            }
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            bool ok=renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false);
            if (ok!=(step!=8)) return 107;
            if (!ok) continue;
            for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
                auto pixel=shm.channel()->rgba[y*w+x];
                if (!(pixel>>24)) ++clear;
                else if ((pixel>>24)==208) ++opaque;
                else ++partial;
                if (samples) output<<kPaintScreen<<','<<x<<",0,"<<step<<','<<y<<','<<pixel<<'\n';
            }
        }
        // Compare a point-sampled quadrant mask across source sizes. The
        // bottom half crosses the old pixel limit. Change it without resizing,
        // then make sure oversized metadata cannot return the previous result.
        std::array<uint32_t,w*h> control{};
        const SceneDrawCmd paint=shm.channel()->slots[0].draws[0];
        for (unsigned pass=0;pass<5;++pass) {
            const unsigned idx=pass%kRingSlots;
            auto* slot=shm.begin_write(idx);
            if (!slot) return 106;
            auto& head=slot->header;
            head=SceneSnapshotHeader{};
            head.frame_index=frame; head.width=w; head.height=h;
            head.draw_count=1; head.scene_target=1;
            ++frames;
            const unsigned tw=pass?2560:w,th=pass?1440:h;
            head.shadow_width=tw; head.shadow_height=th+(pass==4);
            slot->draws[0]=paint;
            auto& rows=slot->draws[0].surface.harmonics;
            rows[0][2]=rows[0][3]=0;
            rows[1][0]=rows[1][1]=1;
            if (pass!=4) for (unsigned y=0;y<th;++y) for (unsigned x=0;x<tw;++x) {
                const bool filled=((x>=tw/2)!=(y>=th/2))!=(pass==2);
                slot->shadow[y*tw+x]=0xff808000u|(filled?255u:0u);
            }
            shm.end_write(idx); renderer.poll_shm_frame(shm);
            const bool ok=renderer.capture_bmp(shm,geometry,textures,nullptr,w,h,false);
            if (ok!=(pass!=4)) return 107;
            if (!ok) continue;
            unsigned covered=0;
            for (unsigned i=0;i<w*h;++i) {
                const uint32_t pixel=shm.channel()->rgba[i];
                if (!pass) control[i]=pixel;
                if (pass==2 ? bool(pixel>>24)==bool(control[i]>>24) : pixel!=control[i]) return 108;
                covered+=bool(pixel>>24);
            }
            if (covered!=w*h/2) return 108;
        }
        printf("Screen inputs: 2560x1440 paint updated across all slots, overflow rejected, full-size depth and shadow sampled\n");
        if (!opaque || !partial || !clear) return 108;
        printf("Paint screen: %u opaque, %u partial, %u clear, same-frame updates, resize and missing snapshot checked\n",
               opaque,partial,clear);
    }
    constexpr const char* labels[]={"volumetric fog","point scattering","rim light","enamel",
        "bloom","ambient occlusion","ink contours","detail","color grade","color bleed",
        "light streaks","light shafts","wrap lighting","hemisphere bounce","star glints","edge smoothing",
        "combined","world lighting","world + effects","baseline restore"};
    std::vector<uint32_t> baseline(vw*vh);
    std::vector<float> baselineDepth(vw*vh);
    constexpr int combined=int(kVisualCount),restore=combined+3;
    static_assert(sizeof(labels)/sizeof(labels[0])==restore+1);
    for(int effect=-1;effect<=restore;++effect) {
        const UINT mask=effect<0 || effect==restore?0:effect==combined?kAllVisuals:
            effect==combined+1?kWorldLighting:effect==combined+2?(kWorldLighting|kAllVisuals):1u<<effect;
        renderer.set_visuals(mask);
        auto* slot=shm.begin_write(0);
        if(!slot) return 52;
        auto& header=slot->header;
        header=SceneSnapshotHeader{};
        header.frame_index=++frames; header.width=vw; header.height=vh;
        header.draw_count=2; header.scene_target=1;
        for(int i=0;i<2;++i) {
            auto& dc=slot->draws[i];
            dc=SceneDrawCmd{};
            dc.target=1; dc.index_count=6; dc.mesh_hash=i?4:1; dc.material_hash=1;
            dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            dc.camera.camera_pos[2]=420;
            for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.world[0]=i?.26f:.88f; dc.world[5]=i?.48f:.86f;
            dc.world[12]=i?.20f:0; dc.world[14]=i?-.09f:.09f;
            auto& s=dc.surface;
            s.light_count=3;
            auto& ambient=s.lights[0]; ambient.vector[3]=1;
            ambient.color[0]=.14f; ambient.color[1]=.23f; ambient.color[2]=.34f;
            auto& sun=s.lights[1]; sun.vector[2]=1; sun.vector[3]=3;
            sun.color[0]=.50f; sun.color[1]=.35f; sun.color[2]=.18f;
            auto& lamp=s.lights[2]; lamp.vector[0]=.2f; lamp.vector[2]=.9f; lamp.vector[3]=2;
            lamp.color[0]=.3f; lamp.color[1]=.12f; lamp.color[2]=.045f;
            lamp.attenuation[0]=1;
        }
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        if(!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 53;
        auto* channel=shm.channel();
        if(effect<0) {
            memcpy(baseline.data(),channel->rgba,baseline.size()*4);
            memcpy(baselineDepth.data(),channel->depth,baselineDepth.size()*4);
            if(baseline[0] || !baseline[vw*vh/2+vw/2]) return 54;
            continue;
        }
        unsigned changes=0,leaks=0;
        long long delta=0;
        for(unsigned i=0;i<vw*vh;++i) {
            auto old=baseline[i],pixel=channel->rgba[i];
            if((pixel>>24)!=(old>>24) || (!old && pixel) || baselineDepth[i]!=channel->depth[i]) ++leaks;
            if(old!=pixel) ++changes;
            for(unsigned j:{0,8,16}) delta+=int((pixel>>j)&255)-int((old>>j)&255);
        }
        bool good=!leaks && (effect==restore?!changes:changes>0);
        if(effect==5 || effect==6) good=good && delta<0;
        if(effect==1 || effect==2 || effect==3 || effect==4 || effect==9 || effect==10 || effect==11 ||
           effect==12 || effect==13 || effect==14)
            good=good && delta>0;
        printf("Visual %-18s mask=%4u changed=%4u delta=%lld leaks=%u %s\n",labels[effect],mask,changes,delta,leaks,good?"PASS":"FAIL");
        if(!good) ++errors;
    }
    // Isolate the final World resolve with ink, bloom and grading off.
    // Toggling it must preserve both depth and the exact game-facing alpha.
    {
        unsigned changed=0,leaks=0;
        for (unsigned trial=0;trial<3;++trial) {
            renderer.set_visuals(kWorldLighting|(trial==1?32768u:0u));
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 206;
            ++frames;
            auto* channel=shm.channel();
            if (!trial) {
                memcpy(baseline.data(),channel->rgba,baseline.size()*4);
                memcpy(baselineDepth.data(),channel->depth,baselineDepth.size()*4);
                continue;
            }
            for (unsigned i=0;i<vw*vh;++i) {
                const auto pixel=channel->rgba[i],original=baseline[i];
                if ((pixel>>24)!=(original>>24) || baselineDepth[i]!=channel->depth[i] ||
                    ((trial==2 || !(original>>24)) && pixel!=original)) ++leaks;
                if (trial==1 && pixel!=original) ++changed;
            }
        }
        printf("World resolve: %u changed, %u leaks or restore mismatches\n",changed,leaks);
        if (!changed || leaks) ++errors;
        renderer.set_visuals(0);
    }
    // Only the small right-hand object has a point light. Check that its
    // position affects the separate receiver, even with all effects off.
    {
        uint32_t center[5]{};
        for (unsigned trial=0;trial<5;++trial) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 170;
            slot->header.frame_index=++frames;
            auto& receiver=slot->draws[0].surface;
            auto& emitter=slot->draws[1].surface;
            receiver.light_count=2;
            emitter.light_count=3;
            auto& lamp=emitter.lights[2];
            // Receiver is at x=-.49 with a +X normal. Both lamps must
            // be in the lit hemisphere to isolate distance attenuation.
            lamp.vector[0]=trial%2?2.f:-.14f;
            lamp.color[0]=1.8f; lamp.color[1]=.05f; lamp.color[2]=.01f;
            lamp.attenuation[2]=6;
            renderer.set_visuals(trial>=2?kWorldLighting:0);
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 171;
            center[trial]=shm.channel()->rgba[vh/2*vw+vw/4];
        }
        printf("World light receiver: classic=%08x/%08x world=%08x/%08x return=%08x\n",
               center[0],center[1],center[2],center[3],center[4]);
        if (!center[0] || center[0]!=center[1] || center[2]!=center[4] ||
            (center[2]&255)<=(center[3]&255)+2 || (center[2]>>24)!=(center[0]>>24)) return 172;
        renderer.set_visuals(0);
    }
    // An oblique sun casts the right quad onto the left receiver. The
    // probe never intersects the caster in camera space.
    {
        unsigned red[14]{};
        // Exercise the original point-sampled control as well as the wider
        // trace. Finish on trial 7 to leave the interior fixture in place.
        for (unsigned trial:{0u,1u,2u,3u,4u,5u,6u,8u,9u,10u,11u,12u,13u,7u}) {
            renderer.set_replay_mode(trial==8 || trial==9?15:0);
            renderer.set_visuals(kWorldLighting);
            auto* slot=shm.begin_write(0);
            if (!slot) return 173;
            slot->header.frame_index=++frames;
            slot->header.draw_count=trial==5?3:2;
            if (trial==5) {
                auto& caster=slot->draws[2];
                caster=slot->draws[1];
                caster.material_kind=MaterialKind::ActorCaster;
                caster.material_hash=0; // shadow-only fixture
                caster.world[12]=-.18f; caster.world[13]=.50f; caster.world[14]=-.03f;
                caster.surface.light_count=0;
            }
            for (int i=0;i<2;i++) {
                auto& dc=slot->draws[i];
                dc.mesh_hash=1;
                dc.camera.camera_pos[2]=-2;
                dc.camera.camera_pos[0]=trial==3?.001f:0;
                dc.surface.light_count=2;
                auto& sun=dc.surface.lights[1];
                sun.vector[0]=1; sun.vector[2]=-.5f;
                dc.world[14]=i?-.2f:.1f;
                // At .84 the blocker clears the sun ray, but is still
                // in the local cone. At 4 it clears the whole field trace.
                dc.world[12]=i?(trial==1 || trial==8 || trial==11 || trial==13?.84f:trial==10?4.f:.2f):0;
                dc.surface.alpha_flags=i && (trial==2 || trial==9 || trial==12)?512|(1<<10):0;
                if (trial==11 || trial==13) dc.camera.camera_pos[0]=trial==11?.3749f:.3751f; // one grid recenter
            }
            if (trial==7) {
                // A non-casting interior preceding the blocker must not
                // overwrite the transform used by its shadow draw.
                slot->header.draw_count=3;
                slot->draws[2]=slot->draws[1];
                auto& inside=slot->draws[1];
                inside.world[12]=8.f;
                inside.surface.shader_flags=4;
                inside.surface.harmonics[7][2]=6;
                inside.material_hash=5;
            }
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 174;
            red[trial]=shm.channel()->rgba[vh/2*vw+vw*3/10]&255;
        }
        printf("World shadow: covered=%u moved=%u cutout=%u subtexel=%u restored=%u\n",
               red[0],red[1],red[2],red[3],red[4]);
        printf("Character contact: near=%u removed=%u\n",red[5],red[6]);
        printf("Interior before blocker: baseline=%u with interior=%u\n",red[0],red[7]);
        if (red[0]!=red[7]) return 181;
        if (red[5]+3>=red[6] || red[6]!=red[0]) return 176;
        printf("World field: ray-only moved/cutout=%u/%u cone moved=%u recenter=%u/%u clear/cutout=%u/%u\n",
               red[8],red[9],red[1],red[11],red[13],red[10],red[12]);
        if (red[8]!=red[9] || red[10]!=red[2] || red[12]!=red[2] || red[1]>=red[10] ||
            abs(int(red[11])-int(red[13]))>1 || red[0]+4>=red[1] || red[0]!=red[4] ||
            abs(int(red[3])-int(red[0]))>1) return 175;
        renderer.set_visuals(0);
    }
    // Deliberately place the world origin far from the object. Applying
    // separate float transforms would quantize the four corners at this
    // magnitude. Check every covered sample through a subpixel camera pan.
    {
        auto* slot=shm.begin_write(0);
        if (!slot) return 177;
        // Restore the right-hand blocker displaced by the interior fixture.
        // The fullscreen bloom probes below reuse both panels.
        slot->draws[1]=slot->draws[2];
        auto saved=slot->draws[0];
        slot->header.draw_count=1;
        auto& dc=slot->draws[0];
        dc.surface.shader_flags=4;
        dc.world[12]=65536.f;
        dc.camera.view_proj[12]=-65536.f;
        dc.world[14]=65536.f;
        dc.camera.view_proj[14]=-65536.f;
        unsigned samples=0;
        for (int step=-8;step<=8;step++) {
            if (step!=-8) { slot=shm.begin_write(0); if (!slot) return 177; }
            auto& frame=slot->draws[0];
            memcpy(frame.object_clip,frame.world,64);
            frame.object_clip[12]=float(step)/vw;
            frame.object_clip[14]=.09f+step*.0001f;
            slot->header.frame_index=++frames;
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 178;
            for (unsigned y=vh/4;y<3*vh/4;y++) for (unsigned x=vw/4;x<3*vw/4;x++) {
                auto i=y*vw+x;
                if (!shm.channel()->rgba[i] || fabsf(shm.channel()->depth[i]-(.59f+step*.0001f))>2e-6f) return 179;
                ++samples;
            }
        }
        slot=shm.begin_write(0);
        if (!slot) return 180;
        slot->header.draw_count=2;
        slot->draws[0]=saved;
        slot->header.frame_index=++frames;
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        printf("Camera pan: %u depth and coverage samples across 17 views PASS\n",samples);
    }
    // Remove all point-light gradients for the separability check. Each
    // column through the panel center is now constant across the X kernel.
    auto* flat=shm.begin_write(0);
    if (!flat) return 58;
    flat->header.frame_index=++frames;
    for (int i=0;i<2;++i) {
        auto& surface=flat->draws[i].surface;
        surface.light_count=0;
        for(int k=0;k<3;++k) surface.diffuse[k]=i?.95f:.20f;
    }
    shm.end_write(0);
    renderer.poll_shm_frame(shm);
    if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 59;
    memcpy(baseline.data(),shm.channel()->rgba,baseline.size()*4);
    // Draw the production fullscreen PSOs directly to readback, with
    // exactly the same source and no intervening filter.
    using Probe=LiveRenderer::Probe;
    constexpr const char* entries[]={"SkyVSMain + SkyPSMain","BloomExtractPS","BloomBlurPS X","BloomBlurPS Y","BloomCompositePS"};
    unsigned index=0;
    for(auto probe:{Probe::Sky,Probe::Extract,Probe::BlurX,Probe::BlurY,Probe::Composite}) {
        renderer.set_offscreen_probe(probe);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 57;
        auto* pixels=shm.channel()->rgba;
        ++frames;
        bool passed=true;
        auto red=[&](unsigned x,unsigned y){return int(pixels[y*vw+x]&255);};
        if (probe==Probe::Sky) {
            passed=red(64,75)>red(64,4) && (pixels[0]>>24)==255;
        } else if (probe==Probe::Extract) {
            passed=red(18,40)<3 && red(77,40)>150;
        } else if (probe==Probe::Composite) {
            passed=!memcmp(pixels,baseline.data(),baseline.size()*4);
        } else {
            int xSpread=0,ySpread=0;
            for(unsigned x=0;x<vw;++x)
                xSpread+=abs(red(x,40)-int(baseline[40*vw+x]&255));
            for(unsigned y=0;y<vh;++y)
                ySpread+=abs(red(77,y)-int(baseline[y*vw+77]&255));
            printf("Blur spread horizontal=%d vertical=%d\n",xSpread,ySpread);
            passed=probe==Probe::BlurX ? xSpread>100 && ySpread<20 : ySpread>100 && xSpread<20;
        }
        printf("Fullscreen %-24s %s\n",entries[index++],passed?"PASS":"FAIL");
        if (!passed) ++errors;
    }
    renderer.set_offscreen_probe(Probe::None);
    // Check invariants separately from the lit composite. With no emitters
    // or contrast the full-screen filters must return the exact input.
    for (int sign:{-1,1}) {
        for (unsigned i=0;i<4;++i) {
            vertices[i].pos={(i&1)?1.f:-1.f,(i&2)?-1.f:1.f,.5f};
            vertices[i].nrm={0,float(sign),0};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        auto* neutral=shm.begin_write(0);
        if (!neutral) return 112;
        neutral->header.frame_index=++frames;
        neutral->header.draw_count=1;
        auto& dc=neutral->draws[0];
        dc.mesh_hash=4;
        dc.surface=SceneSurface{};
        for (unsigned k=0;k<3;++k) dc.surface.diffuse[k]=.25f;
        shm.end_write(0);
        renderer.poll_shm_frame(shm);
        auto render=[&](unsigned mask) {
            renderer.set_visuals(mask);
            ++frames;
            return renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false);
        };
        if (!render(0)) return 113;
        memcpy(baseline.data(),shm.channel()->rgba,baseline.size()*4);
        if ((baseline[40*vw+64]&255)!=64) return 114;
        for (unsigned mask:{4096u,16384u,32768u}) {
            if (!render(mask) || memcmp(shm.channel()->rgba,baseline.data(),baseline.size()*4)) return 115;
        }
        if (!render(8192)) return 116;
        const auto center=shm.channel()->rgba[40*vw+64];
        const int red=int(center&255),blue=int((center>>16)&255);
        if ((blue-red)*sign<=0 || red<64 || blue<64) return 117;
    }
    // Read the actual material target. Full coverage alone must never
    // make a matte receiver reflective or leave the prior frame's value.
    {
        renderer.set_visuals(kWorldLighting);
        renderer.set_offscreen_probe(Probe::Reflection);
        unsigned response[5]{};
        for (unsigned trial=0;trial<5;++trial) {
            for (auto& v:vertices) v.nrm=trial==4?
                DirectX::XMFLOAT3{v.pos.x*.4f,1.f,v.pos.y*.4f}:trial==2?DirectX::XMFLOAT3{0,0,1}:DirectX::XMFLOAT3{0,1,0};
            memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
            ++panel.update_seq;
            auto* slot=shm.begin_write(0);
            if (!slot) return 188;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc.material_hash=1ull|(1ull<<32);
            // The previous shadow scene uses nonuniform scale. Make screen
            // coordinates coincide with local coordinates for the analytic test.
            if (trial==4) dc.world[0]=dc.world[5]=dc.world[10]=1;
            dc.surface.shader_flags=trial==1?256:0;
            dc.surface.harmonics[3][0]=0;
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 189;
            response[trial]=shm.channel()->rgba[40*vw+64]&255;
            if (trial==4) {
                // Two planar triangles with smoothly varying signed normals.
                // The shared diagonal must not affect the reflection direction.
                unsigned bad=0;
                for (unsigned y=8;y<vh-8;++y) for (unsigned x=8;x<vw-8;++x) {
                    const float nx=.4f*(2.f*x/vw-1),nz=.4f*(1-2.f*y/vh);
                    const float gain=127.5f/sqrtf(1+nx*nx+nz*nz);
                    const auto pixel=shm.channel()->rgba[y*vw+x];
                    if (fabsf(float((pixel>>8)&255)-(128+nx*gain))>2 ||
                        fabsf(float((pixel>>16)&255)-(128+nz*gain))>2) ++bad;
                }
                printf("Reflection normals: %u pixels, %u mismatches, sample %08x\n",
                       (vw-16)*(vh-16),bad,shm.channel()->rgba[20*vw+32]);
                if (bad) ++errors;
            }
        }
        renderer.set_offscreen_probe(Probe::None);
        printf("Reflection target: polished=%u matte=%u wall=%u restored=%u\n",
               response[0],response[1],response[2],response[3]);
        if (response[0]<240 || response[1] || response[2] || response[3]!=response[0]) ++errors;
    }
    // Isolate both normals from the pigments by keeping s0 and s2 identical.
    {
        auto& tilted=t.textures[9];
        tilted.tex_id=10; tilted.width=tilted.height=tilted.mip_count=1;
        tilted.format=TexFormat::RGBA8; tilted.row_pitch=tilted.data_bytes=4;
        tilted.data_offset=4*tex.data_bytes+128;
        const uint32_t slope=0xffe580ccu;
        memcpy(t.data+tilted.data_offset,&slope,4);
        tilted.ready=2; t.tex_count=10;
        renderer.set_visuals(kWorldLighting);
        unsigned values[4]{};
        for (unsigned i=0;i<4;++i) {
            for (unsigned j=0;j<4;++j) {
                auto& v=vertices[j];
                v.pos={(j&1)?1.f:-1.f,(j&2)?-1.f:1.f,.5f};
                v.nrm={0,0,1}; v.uv=v.uv2={float(j&1),float(j>>1)};
                v.color={1,1,1,float(i/2)};
            }
            memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
            panel.update_seq=10000+i;
            auto* slot=shm.begin_write(0);
            if (!slot) return 185;
            slot->header=SceneSnapshotHeader{};
            slot->header.frame_index=++frames; slot->header.draw_count=1;
            slot->header.scene_target=1; slot->header.width=vw; slot->header.height=vh;
            auto& dc=slot->draws[0]; dc=SceneDrawCmd{};
            dc.target=1; dc.mesh_hash=4; dc.index_count=6; dc.cull=1; dc.depth=19;
            dc.camera.flags=1; dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            dc.camera.camera_pos[2]=4;
            for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.material_hash=1ull|(1ull<<16)|(uint64_t(i%2?10:7)<<48);
            dc.surface.emission_texture=i%2?7:10;
            dc.surface.shader_flags=12;
            dc.surface.harmonics[7][0]=dc.surface.harmonics[7][1]=1;
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 186;
            values[i]=shm.channel()->rgba[(vh/2)*vw+vw/2];
        }
        printf("World blend normals: %08x %08x %08x %08x\n",values[0],values[1],values[2],values[3]);
        if (values[0]==values[1] || values[0]!=values[3] || values[1]!=values[2]) return 187;
    }
    // Keep UV derivatives fixed. A rotating signed tangent must rotate the
    // perturbation on both ordinary and blended static surfaces.
    {
        auto& m=a.meshes[7];
        m.mesh_id=8; m.vb_stride=kStaticBasisStride; m.vb_bytes=4*m.vb_stride;
        m.ib_bytes=sizeof(indices); m.vb_data_offset=8192; m.ib_data_offset=8192+m.vb_bytes;
        m.pos_type=2; m.pos_offset=0; m.nrm_offset=12; m.uv_offset=24;
        memcpy(a.data+m.ib_data_offset,indices,sizeof(indices));
        m.ready=2; a.mesh_count=8;
        auto& green=t.textures[10];
        green.tex_id=11; green.width=green.height=green.mip_count=1;
        green.format=TexFormat::RGBA8; green.row_pitch=green.data_bytes=4;
        green.data_offset=4*tex.data_bytes+144;
        const unsigned slope=0xffe5cc80u;
        memcpy(t.data+green.data_offset,&slope,4);
        green.ready=2; t.tex_count=11;
        renderer.set_replay_mode(3);
        renderer.set_visuals(kWorldLighting);
        unsigned probes[2][10]{}, adjacent[2][2]{};
        for (unsigned blend=0;blend<2;++blend) for (unsigned i=0;i<10;++i) {
            for (unsigned j=0;j<4;++j) {
                auto* dst=a.data+m.vb_data_offset+j*m.vb_stride;
                memcpy(dst,&vertices[j],sizeof(LiveVertex));
                const bool turn=i==1 || (i==4 && (j&1));
                // A normal component must not affect U. Opposite signs or U
                // directions can cancel inside the triangle at the center.
                const float tangent[4]={i==9 && (j&1)?-1.f:float(!turn && i!=5),float(turn),
                    i==6?.75f:i==7?-.75f:0.f,i==3 || (i==8 && (j&1))?-1.f:1.f};
                memcpy(dst+sizeof(LiveVertex),tangent,sizeof(tangent));
            }
            ++m.update_seq;
            auto* slot=shm.begin_write(0);
            if (!slot) return 190;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc.mesh_hash=8;
            const unsigned normal=i==2 || i==3 || i==8?11:10;
            dc.material_hash=blend?1ull|(1ull<<16)|(7ull<<48):1ull|(uint64_t(normal)<<16);
            dc.surface.emission_texture=blend?normal:0;
            dc.surface.shader_flags=blend?12:4;
            shm.end_write(0);
            renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 191;
            probes[blend][i]=shm.channel()->rgba[vh/2*vw+vw/2+(i>=8?2:0)];
            if (i>=8) adjacent[blend][i-8]=shm.channel()->rgba[vh/2*vw+vw/2-3];
        }
        for (unsigned b=0;b<2;++b) {
            auto& p=probes[b];
            printf("Static axes %u: reference=%08x tilt=%08x/%08x mirror=%08x/%08x reverse=%08x/%08x\n",
                b,p[0],p[6],p[7],p[8],adjacent[b][0],p[9],adjacent[b][1]);
            if (p[6]!=p[0] || p[7]!=p[0]) ++errors;
            for (unsigned i=0;i<2;++i) {
                const unsigned shift=i?0:8;
                for (auto value:{p[i+8],adjacent[b][i]})
                    if (abs(int((value>>shift)&255)-128)>26) ++errors;
            }
        }
        for (auto& p:probes) {
            printf("Static tangent: X=%08x Y=%08x positive=%08x negative=%08x interpolated=%08x\n",p[0],p[1],p[2],p[3],p[4]);
            if ((p[0]&255)<180 || ((p[1]>>8)&255)<180 || ((p[2]>>8)&255)>80 ||
                ((p[3]>>8)&255)<180 || (p[4]&255)<160 || ((p[4]>>8)&255)<160 ||
                (p[5]&0xffffff)!=0xff8080) ++errors;
        }
        // A steeper authored direction must not lose its lateral component.
        // Neutral, backward and overlength non-normal inputs must stay flat.
        for (unsigned j=0;j<4;++j) {
            auto* dst=a.data+m.vb_data_offset+j*m.vb_stride;
            const float tangent[4]={1,0,0,1};
            memcpy(dst,&vertices[j],sizeof(LiveVertex));
            memcpy(dst+sizeof(LiveVertex),tangent,sizeof(tangent));
        }
        ++m.update_seq;
        constexpr uint32_t slopes[]={0xffe580ccu,0xffcc80e5u,0xffb380f4u,
                                    0xff9980fcu,0xff6680fcu,0xffffffffu,0xff808080u};
        unsigned slopeErrors=0;
        for (unsigned i=0;i<7;++i) {
            const unsigned id=13+i;
            auto& entry=t.textures[id-1];
            entry.tex_id=id; entry.width=entry.height=entry.mip_count=1;
            entry.format=TexFormat::RGBA8; entry.row_pitch=entry.data_bytes=4;
            entry.data_offset=5*tex.data_bytes+i*4;
            memcpy(t.data+entry.data_offset,slopes+i,4);
            entry.ready=2; t.tex_count=id;
        }
        for (unsigned blend=0;blend<2;++blend) {
            unsigned prev=0;
            printf("Static slope %u:",blend);
            for (unsigned i=0;i<7;++i) {
                auto* slot=shm.begin_write(0);
                if (!slot) return 232;
                slot->header.frame_index=++frames;
                auto& dc=slot->draws[0];
                dc.material_hash=blend?1ull|(1ull<<16)|(7ull<<48):1ull|(uint64_t(13+i)<<16);
                dc.surface.emission_texture=blend?13+i:0;
                dc.surface.shader_flags=blend?12:4;
                shm.end_write(0); renderer.poll_shm_frame(shm);
                if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 233;
                const auto pixel=shm.channel()->rgba[vh/2*vw+vw/2];
                const unsigned x=pixel&255;
                printf(" %u",x);
                if (i<4 ? x<200 || x+1<prev : (pixel&0xffffff)!=0xff8080) ++slopeErrors;
                prev=x;
            }
            printf("\n");
        }
        printf("Static slope checks: 14 samples, %u failures\n",slopeErrors);
        errors+=slopeErrors;
        // Isolate layer B. UV0 points right/down, the second chart
        // turns U down, mirrors U, collapses, or keeps the original chart.
        for (bool detail:{false,true}) {
            unsigned chart[10]{}, seam[4][2]{}, maskChecks=0, maskErrors=0;
            for (unsigned i=0;i<10;++i) {
                for (unsigned j=0;j<4;++j) {
                    auto* dst=a.data+m.vb_data_offset+j*m.vb_stride;
                    auto v=vertices[j];
                    v.color.w=detail?1.f:0.f;
                    if (i==1 || i==4) v.uv2={v.uv.y,1-v.uv.x};
                    if (i==2 || i==5) v.uv2={1-v.uv.x,v.uv.y};
                    // Fold the second triangle onto the first along the
                    // shared diagonal. Its U points up and V points left.
                    if (i==3 || (i>=6 && j==3)) v.uv2={0,0};
                    // Only the right triangle collapses. Its two shared
                    // vertices must not pull in the left triangle's frame.
                    if (i>=8 && j==3) v.uv2={.5f,.5f};
                    memcpy(dst,&v,sizeof(v));
                    const float tangent[4]={1,0,0,1};
                    memcpy(dst+sizeof(v),tangent,sizeof(tangent));
                }
                ++m.update_seq;
                auto* slot=shm.begin_write(0);
                if (!slot) return 190;
                slot->header.frame_index=++frames;
                auto& dc=slot->draws[0];
                dc.mesh_hash=8;
                const unsigned slopeTexture=i>=4 && i!=6 && i!=8?11:10;
                dc.surface=SceneSurface{};
                if (detail) {
                    dc.material_hash=1ull|(7ull<<16)|(1ull<<32);
                    dc.surface.shader_flags=0x104;
                    dc.surface.emission_texture=slopeTexture;
                    dc.surface.harmonics[7][2]=1;
                } else {
                    dc.material_hash=1ull|(1ull<<16)|(uint64_t(slopeTexture)<<48);
                    dc.surface.shader_flags=12;
                    dc.surface.emission_texture=7;
                    dc.surface.harmonics[7][0]=dc.surface.harmonics[7][1]=1;
                }
                shm.end_write(0);
                renderer.poll_shm_frame(shm);
                if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 191;
                auto* row=shm.channel()->rgba+vh/2*vw;
                chart[i]=row[vw/2];
                if (i>=6) {
                    seam[i-6][0]=row[vw/2-5];
                    seam[i-6][1]=row[vw/2+5];
                }
                const unsigned reference[]={row[vw/4],row[3*vw/4]};
                const auto unmasked=dc;
                for (int side:{0,1,2}) {
                    slot=shm.begin_write(0);
                    if (!slot) return 207;
                    slot->header.frame_index=++frames;
                    auto& masked=slot->draws[0];
                    masked=unmasked;
                    if (side!=2) {
                        masked.texture_flags=0x1234;
                        attach_projection(masked,1);
                        if ((masked.texture_flags&65535)!=0x1234 ||
                            projected_layer_normal(masked)!=(detail?0u:slopeTexture)) return 208;
                        memset(masked.ear_rows,0,sizeof(masked.ear_rows));
                        masked.ear_rows[0][0]=.5f;
                        masked.ear_rows[3][3]=masked.ear_rows[5][0]=1;
                        masked.surface.harmonics[8][0]=float(1-side);
                    }
                    shm.end_write(0); renderer.poll_shm_frame(shm);
                    if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 209;
                    for (int half=0;half<2;++half) {
                        const unsigned pos=vh/2*vw+(half?3:1)*vw/4;
                        const bool keep=side==2 || half==side;
                        if (shm.channel()->rgba[pos]!=(keep?reference[half]:0u) ||
                            fabsf(shm.channel()->depth[pos]-(keep?.5f:1.f))>.00001f) ++maskErrors;
                        ++maskChecks;
                    }
                }
                // The updated chart uses a dedicated resource. A fresh
                // immutable copy uses shared pages, including split seams.
                auto* channel=shm.channel();
                std::vector<uint32_t> rgba(channel->rgba,channel->rgba+vw*vh);
                std::vector<float> depth(channel->depth,channel->depth+vw*vh);
                const UINT id=9+(detail?10:0)+i;
                auto& fresh=a.meshes[id-1];
                fresh.mesh_id=id; fresh.vb_stride=m.vb_stride; fresh.vb_bytes=m.vb_bytes;
                fresh.ib_bytes=m.ib_bytes; fresh.pos_type=2; fresh.pos_offset=0;
                fresh.nrm_offset=12; fresh.uv_offset=24;
                fresh.vb_data_offset=16384+512*id;
                fresh.ib_data_offset=fresh.vb_data_offset+fresh.vb_bytes;
                memcpy(a.data+fresh.vb_data_offset,a.data+m.vb_data_offset,m.vb_bytes);
                memcpy(a.data+fresh.ib_data_offset,a.data+m.ib_data_offset,m.ib_bytes);
                fresh.update_seq=1; fresh.ready=2; a.mesh_count=id;
                slot=shm.begin_write(0);
                if (!slot) return 222;
                slot->header.frame_index=++frames;
                slot->draws[0]=unmasked;
                slot->draws[0].mesh_hash=id;
                shm.end_write(0); renderer.poll_shm_frame(shm);
                if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 223;
                if (memcmp(rgba.data(),channel->rgba,vw*vh*4) ||
                    memcmp(depth.data(),channel->depth,vw*vh*4)) ++maskErrors;
            }
            printf("%s layer uploads: %u color/depth pixels compared\n",detail?"Detail":"Blend",10*vw*vh);
            printf("%s paint projection: %u color/depth checks, %u failures\n",
                   detail?"Detail":"Blend",maskChecks,maskErrors);
            errors+=maskErrors;
            printf("%s UV2 basis: %08x %08x %08x %08x %08x %08x\n",detail?"Detail":"Blend",chart[0],chart[1],chart[2],chart[3],chart[4],chart[5]);
            printf("UV2 shared seam: %08x %08x %08x %08x\n",seam[0][0],seam[0][1],seam[1][0],seam[1][1]);
            printf("%s collapsed seam: %08x %08x %08x %08x\n",detail?"Detail":"Blend",
                   seam[2][0],seam[2][1],seam[3][0],seam[3][1]);
            if (seam[2][0]!=seam[0][0] || seam[3][0]!=seam[1][0] ||
                seam[2][1]!=chart[3] || seam[3][1]!=chart[3]) ++errors;
            if ((seam[0][0]&255)<180 || ((seam[0][1]>>8)&255)<180 ||
                ((seam[1][0]>>8)&255)>80 || (seam[1][1]&255)>80) ++errors;
            if ((chart[0]&255)<180 || ((chart[1]>>8)&255)>80 || (chart[2]&255)>80 ||
                (chart[3]&0xffffff)!=(detail?0xff7f80:0xff8080) || (chart[4]&255)>80 || ((chart[5]>>8)&255)>80) ++errors;
        }
        renderer.set_replay_mode(0);
    }
    // White base, red detail, or a blue environment filtered by a
    // white/black specular mask. Check each texture's role independently.
    {
        uint32_t samplesByMode[2][8]{};
        for(unsigned mode=0;mode<2;++mode) for(unsigned i=0;i<8;++i) {
            renderer.set_visuals(mode?kWorldLighting:0);
            auto* slot=shm.begin_write(0);
            if (!slot) return 192;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc.mesh_hash=4; // Original UV panel, independent of the zero-tangent probe.
            bool metal=i>=3;
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=4;
            dc.surface.harmonics[7][2]=metal?2.f:1.f;
            dc.surface.harmonics[4][0]=dc.surface.harmonics[5][1]=1;
            dc.surface.harmonics[6][0]=0;
            dc.surface.emission_texture=metal?4:i==2?10:7;
            dc.material_hash=1ull|(7ull<<16)|(uint64_t(metal?(i==4?3:1):i==0?1:3)<<32);
            if(i==5) dc.surface.emission_texture=3;
            if(i>=6) {
                dc.surface.emission_texture=9;
                dc.surface.harmonics[6][3]=i==6?103.f:100.f;
            }
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 193;
            samplesByMode[mode][i]=shm.channel()->rgba[(vh/2)*vw+vw/2];
        }
        for(auto& s:samplesByMode) {
            printf("Material probes: detail=%08x/%08x/%08x metal=%08x/%08x/%08x\n",s[0],s[1],s[2],s[3],s[4],s[5]);
            printf("Static sphere: clamp=%08x wrap=%08x\n",s[6],s[7]);
            if (s[6]==s[7]) return 197;
            for(unsigned x:s) if((x>>24)!=255) return 194;
            if(((s[0]>>8)&255)<=((s[1]>>8)&255) || ((s[3]>>16)&255)<=((s[4]>>16)&255) ||
               (s[5]&255)<=(s[3]&255)) return 195;
        }
        if(samplesByMode[1][1]==samplesByMode[1][2]) return 196;
    }
    // Reuse the same raster state across the early-Z shader and two
    // alpha-tested draws. A rejected fragment must leave depth clear.
    {
        renderer.set_visuals(kWorldLighting);
        unsigned checks=0;
        struct SurfaceCase { unsigned flags; float extra; };
        // All 0x104 draws share the same depth and blend key. Alternate
        // standard scenery with layered and environment variants to catch
        // accidental reuse of the specialized pipeline in either direction.
        constexpr SurfaceCase cases[]={{0x104},{0x104,1},{0x104,2},{0x104,3},
            {0x104,7},{0x104,8},{0x104,9},{0x104},{0x11c},{0x10c},{0x13c},
            {0x20104},{1},{65},{4,5},{4,6}};
        for (const auto& sample:cases) {
            const unsigned flags=sample.flags;
            unsigned solid=0;
            for (int trial=0;trial<6;++trial) {
                auto* slot=shm.begin_write(0);
                if (!slot) return 200;
                slot->header.frame_index=++frames;
                auto& dc=slot->draws[0];
                dc.mesh_hash=4;
                dc.material_kind=(flags==1 || flags==65)?MaterialKind::ActorCaster:MaterialKind::Opaque;
                dc.material_hash=1ull|(1ull<<16)|(1ull<<32)|(7ull<<48);
                dc.surface=SceneSurface{};
                dc.surface.emission_texture=7;
                dc.surface.shader_flags=flags|(trial>=4?4096u:0u);
                dc.surface.harmonics[7][2]=sample.extra;
                if (flags==4) dc.surface.harmonics[3][0]=1;
                if (flags==0x104) {
                    dc.surface.harmonics[3][0]=.6f;
                    dc.surface.harmonics[6][0]=.8f;
                }
                // Green=1 selects the first ear palette. Preserve the panel's
                // geometry while the second set of rows controls mask rejection.
                for (int j=0;j<3;++j) dc.ear_rows[j][j]=1;
                dc.ear_rows[3][3]=1;
                dc.ear_rows[4][0]=dc.ear_rows[5][0]=1;
                dc.surface.harmonics[8][0]=float(trial==5);
                dc.surface.alpha_flags=trial==1?512:trial==2?512|(7<<10):0;
                shm.end_write(0); renderer.poll_shm_frame(shm);
                if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 201;
                const unsigned pixel=shm.channel()->rgba[vh/2*vw+vw/2];
                const float z=shm.channel()->depth[vh/2*vw+vw/2];
                if (!trial) solid=pixel;
                const bool ok=(trial==2 || trial==5) ? !(pixel>>24) && z==1.f :
                    (solid>>24)==255 && solid==pixel && fabsf(z-.5f)<.00001f;
                if (!ok) {
                    printf("Opaque mismatch flags=%x trial=%d color=%08x ref=%08x depth=%.6f\n",
                        flags,trial,pixel,solid,z);
                    ++errors;
                }
                ++checks;
            }
        }
        printf("Opaque depth, alpha and projected masks: %u samples across %u surface cases\n",checks,unsigned(std::size(cases)));
    }
    // CPU skinning may tilt the tangent toward the normal. A pure normal
    // component must not change either mapped axis, including rotated ears.
    {
        renderer.set_visuals(kWorldLighting);
        renderer.set_replay_mode(3);
        unsigned probes=0, failed=0;
        for (int ear:{0,1,2}) for (int hand:{1,-1}) for (unsigned texture:{10u,11u}) {
            unsigned reference=0;
            for (int tilt:{0,1,-1,2}) {
                for (auto& v:vertices) {
                    v.nrm={0,0,1};
                    v.color={tilt==2?0.f:1.f,ear==2?.6f:float(ear),0,tilt==2?1.f:.6f*tilt};
                    v.uv2={float(hand),2};
                }
                memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
                ++panel.update_seq;
                auto* slot=shm.begin_write(0);
                if (!slot) return 202;
                slot->header.frame_index=++frames;
                auto& dc=slot->draws[0];
                dc.material_kind=MaterialKind::ActorCaster;
                dc.mesh_hash=4;
                dc.material_hash=1ull|(uint64_t(texture)<<16);
                dc.surface=SceneSurface{};
                dc.surface.shader_flags=ear?65:1;
                memset(dc.ear_rows,0,sizeof(dc.ear_rows));
                // Right rotates +90 degrees, left -90 via left-minus-right.
                dc.ear_rows[0][1]=-1;
                dc.ear_rows[1][0]=dc.ear_rows[2][2]=1;
                dc.ear_rows[3][1]=2;
                dc.ear_rows[4][0]=-2;
                shm.end_write(0); renderer.poll_shm_frame(shm);
                if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 203;
                const unsigned pixel=shm.channel()->rgba[vh/2*vw+vw/2];
                if (!tilt) reference=pixel;
                int x=int(pixel&255)-128,y=int((pixel>>8)&255)-128;
                int along=texture==10?(ear==0?x:ear==1?y:-y):hand*(ear==0?-y:ear==1?x:-x);
                if (tilt==2 ? pixel!=0xffff8080u : (pixel!=reference || along<65 || (pixel>>24)!=255)) ++failed;
                ++probes;
            }
        }
        printf("Skinned axes: %u probes, %u failures\n",probes,failed);
        errors+=failed;
        // An imported triangle may have opposite signs at its endpoints.
        // Preserve the signed slope at either end and cross zero smoothly.
        for (unsigned j=0;j<4;++j) {
            vertices[j].color={1,0,0,0};
            vertices[j].uv2={(j&1)?-1.f:1.f,2};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        auto* slot=shm.begin_write(0);
        if (!slot) return 204;
        slot->header.frame_index=++frames;
        auto& dc=slot->draws[0];
        dc.surface.shader_flags=1;
        dc.material_hash=1ull|(11ull<<16);
        shm.end_write(0); renderer.poll_shm_frame(shm);
        if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 205;
        auto* row=shm.channel()->rgba+vh/2*vw;
        auto greenAt=[&](unsigned x) { return int((row[x]>>8)&255); };
        int peak=0;
        for (unsigned x=vw/4+1;x<=3*vw/4;++x)
            if (abs(greenAt(x)-greenAt(x-1))>peak) peak=abs(greenAt(x)-greenAt(x-1));
        printf("Skinned seam: %d to %d, peak step %d\n",greenAt(vw/4),greenAt(3*vw/4),peak);
        if (greenAt(vw/4)>65 || greenAt(3*vw/4)<190 || peak>10) ++errors;
        renderer.set_replay_mode(0);
    }
    // A smooth silhouette can cross the eye plane during a camera pan.
    // Keep the panel and its shading normal fixed and move only the eye.
    {
        for (unsigned j=0;j<4;++j) {
            vertices[j].nrm={0,1,0};
            vertices[j].color={1,0,0,0};
            vertices[j].uv2={1,2};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        renderer.set_visuals(kWorldLighting);
        unsigned pixels[3]{};
        for (int i=0;i<3;++i) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 198;
            slot->header.frame_index=++frames;
            auto& dc=slot->draws[0];
            dc.material_kind=MaterialKind::ActorCaster;
            dc.mesh_hash=4;
            dc.material_hash=1ull|(7ull<<16);
            dc.surface=SceneSurface{};
            dc.surface.shader_flags=1;
            dc.camera.camera_pos[1]=.08f*(i-1);
            dc.camera.camera_pos[2]=4;
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 199;
            pixels[i]=shm.channel()->rgba[vh/2*vw+vw/2];
        }
        int peak=0;
        for (unsigned p:pixels) {
            if ((p>>24)!=255 || !(p&0xffffff)) ++errors;
            for (int shift:{0,8,16}) {
                int delta=int((p>>shift)&255)-int((pixels[1]>>shift)&255);
                if (abs(delta)>peak) peak=abs(delta);
            }
        }
        printf("Actor grazing light: %08x %08x %08x peak=%d\n",pixels[0],pixels[1],pixels[2],peak);
        if (peak>8) ++errors;
    }
    // A sloped skinned receiver must remain clear in its own atlas.
    // A copy on the same overhead ray blocks it without writing camera depth.
    {
        for (unsigned j=0;j<4;++j) {
            auto& v=vertices[j];
            v.pos={(j&1)?1.f:-1.f,(j&2)?-1.f:1.f,(j&2)?.1f:.9f};
            v.nrm={0,.4f,-1};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq;
        unsigned failed=0,center[6]{},lit[2]{};
        float z=0;
        for (unsigned i=0;i<8;++i) {
            auto* slot=shm.begin_write(0);
            if (!slot) return 234;
            slot->header.frame_index=++frames;
            slot->header.draw_count=i==0 || i==6?1:2;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.target=1; dc.mesh_hash=4; dc.index_count=6; dc.cull=1; dc.depth=19;
            dc.camera.flags=1; dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            dc.camera.camera_pos[2]=-3;
            dc.camera.camera_pos[0]=i==2?.004f:0;
            for(int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.material_kind=MaterialKind::ActorCaster;
            dc.material_hash=1ull|(7ull<<16);
            dc.surface.shader_flags=1;
            auto& blocker=slot->draws[1];
            blocker=dc;
            blocker.material_hash=0;
            float height=i==3?-.4f:i==4?.005f:i==5?5.f:.45f;
            blocker.world[12]=.43f*height;
            blocker.world[13]=height;
            blocker.world[14]=-.26f*height;
            renderer.set_replay_mode(i<6?13:0);
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 235;
            auto* image=shm.channel();
            const auto pos=vh/2*vw+vw/2;
            if (!i) z=image->depth[pos];
            if (image->depth[pos]!=z || (image->rgba[pos]>>24)!=255) ++failed;
            if (i>=6) { lit[i-6]=image->rgba[pos]&255; continue; }
            center[i]=image->rgba[pos]&255;
            for (unsigned y=vh*3/8;y<vh*5/8;++y)
                for (unsigned x=vw*3/8;x<vw*5/8;++x) {
                    const auto r=image->rgba[y*vw+x]&255;
                    if (i==1 || i==2 ? r>2 : r<253) ++failed;
                }
        }
        printf("Actor self shadow: clear=%u covered=%u shifted=%u behind=%u near=%u far=%u light=%u/%u failures=%u\n",
            center[0],center[1],center[2],center[3],center[4],center[5],lit[0],lit[1],failed);
        if (failed || lit[0]<=lit[1]) ++errors;
    }
    // A saturated patch used to light unrelated surfaces and fog anywhere
    // along its six-unit sphere. Check the old center, edge and ray cases.
    {
        auto& patch=a.meshes[28];
        patch.mesh_id=29; patch.vb_stride=sizeof(LiveVertex); patch.vb_bytes=sizeof(vertices);
        patch.ib_bytes=sizeof(indices); patch.vb_data_offset=9216; patch.ib_data_offset=9216+sizeof(vertices);
        patch.pos_type=2; patch.pos_offset=0; patch.nrm_offset=12; patch.uv_offset=24;
        memcpy(a.data+patch.ib_data_offset,indices,sizeof(indices));
        for (unsigned j=0;j<4;++j) {
            auto v=vertices[j];
            v.pos={float(j&1),-float(j>>1),0};
            v.nrm={-1,0,0};
            v.color={1,.08f,.04f,1};
            memcpy(a.data+patch.vb_data_offset+j*patch.vb_stride,&v,sizeof(v));
            vertices[j].pos={(j&1)?1.f:-1.f,(j&2)?-1.f:1.f,0};
            vertices[j].nrm={0,1,0};
            vertices[j].color={1,1,1,1};
            vertices[j].uv2={0,0};
        }
        memcpy(a.data+panel.vb_data_offset,vertices,sizeof(vertices));
        ++panel.update_seq; patch.ready=2; a.mesh_count=29;
        unsigned red[2][16]{};
        for (unsigned fog=0;fog<2;++fog) for (unsigned j=0;j<16;++j) {
            renderer.set_visuals(kWorldLighting|(fog?2:0));
            auto* slot=shm.begin_write(0);
            if (!slot) return 204;
            slot->header.frame_index=++frames;
            slot->header.draw_count=2;
            for (unsigned i=0;i<2;++i) {
                auto& dc=slot->draws[i];
                dc=SceneDrawCmd{};
                dc.target=1; dc.index_count=6; dc.mesh_hash=i?29:4; dc.material_hash=1;
                dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
                dc.camera.viewport[2]=dc.camera.viewport[3]=1;
                dc.camera.camera_pos[2]=40;
                for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
                dc.camera.view_proj[10]=-1.f/64; dc.camera.view_proj[14]=.75f;
                // Also test a missed sphere, a shorter chord, a light behind
                // the camera and a ray starting at the center of the sphere.
                const float lateral=j==12?6.25f:j==13?3.f:0.f;
                const float lightZ=j==14?47.f:j==15?40.f:17.8f;
                dc.world[12]=i?3.f+lateral:0;
                dc.world[14]=i?lightZ:(j==11?36.f:.75f+.05f*j);
                dc.surface.shader_flags=i?4:0;
                dc.surface.diffuse[0]=.15f;
            }
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 205;
            unsigned pixel=shm.channel()->rgba[vh/2*vw+vw/2];
            if ((pixel>>24)!=255) ++errors;
            red[fog][j]=pixel&255;
        }
        unsigned leaks=0;
        for (unsigned j=0;j<16;++j)
            if (red[1][j]!=red[0][j] || (j<=10 && red[0][j]!=red[0][0])) ++leaks;
        printf("Non-emissive saturated patch: %u light leaks in 16 ray configurations\n",leaks);
        errors+=leaks;
        // A blocker above the old shadow cutoff should interrupt daylight,
        // but never dim a real lamp below it. Remove the roof to ensure
        // the visibility field cannot retain another view's ceiling.
        unsigned room[6]{};
        for (unsigned j=0;j<6;++j) {
            renderer.set_visuals(kWorldLighting);
            auto* slot=shm.begin_write(0);
            if (!slot) return 236;
            slot->header.frame_index=++frames;
            slot->header.draw_count=(j==1 || j==2 || j==5)?2:1;
            auto& floor=slot->draws[0];
            floor=SceneDrawCmd{};
            floor.target=1; floor.index_count=6; floor.mesh_hash=4; floor.material_hash=1;
            floor.camera.flags=1; floor.cull=1; floor.depth=3|(4<<2);
            floor.camera.viewport[2]=floor.camera.viewport[3]=1;
            floor.camera.camera_pos[2]=4;
            for (int k:{0,5,10,15}) floor.world[k]=floor.camera.view_proj[k]=1;
            floor.camera.view_proj[10]=-1.f/64; floor.camera.view_proj[14]=.75f;
            floor.surface.diffuse[0]=.4f;
            auto& roof=slot->draws[1];
            roof=floor;
            roof.world[0]=14; roof.world[5]=0; roof.world[6]=14;
            roof.world[9]=-1; roof.world[10]=0; roof.world[13]=6;
            if (j==2) {
                floor.surface.light_count=1;
                auto& lamp=floor.surface.lights[0];
                lamp.vector[1]=2; lamp.vector[2]=1; lamp.vector[3]=2;
                lamp.color[0]=3; lamp.attenuation[0]=1;
            } else if (j>=4) {
                // The horizontal ray misses the roof. Any reduction here
                // must come from the room field, not the sun shadow map.
                floor.surface.light_count=1;
                auto& key=floor.surface.lights[0];
                key.vector[0]=1; key.vector[3]=3;
                key.color[0]=.001f;
            }
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 237;
            room[j]=shm.channel()->rgba[vh/2*vw+vw/2]&255;
        }
        printf("Daylight: open=%u roof=%u lamp=%u reopened=%u\n",room[0],room[1],room[2],room[3]);
        if (room[0]!=room[3] || !room[1] || room[0]<=room[1]+5 || room[2]<=room[1]+5) ++errors;
        printf("Indirect sky alone: open=%u roof=%u\n",room[4],room[5]);
        if (!room[5] || room[4]<=room[5]+5) ++errors;
        unsigned beam[2][4]{};
        for(unsigned fog=0;fog<2;++fog) for(unsigned j=0;j<4;++j) {
            renderer.set_visuals(kWorldLighting|(fog?2:0));
            auto* slot=shm.begin_write(0);
            if (!slot) return 228;
            slot->header.frame_index=++frames;
            slot->header.draw_count=1;
            auto& dc=slot->draws[0];
            dc=SceneDrawCmd{};
            dc.target=1; dc.index_count=6; dc.mesh_hash=4; dc.material_hash=1;
            dc.camera.flags=1; dc.cull=1; dc.depth=3|(4<<2);
            dc.camera.viewport[2]=dc.camera.viewport[3]=1;
            dc.camera.camera_pos[2]=40;
            for (int k:{0,5,10,15}) dc.world[k]=dc.camera.view_proj[k]=1;
            dc.camera.view_proj[10]=-1.f/64; dc.camera.view_proj[14]=.75f;
            dc.surface.diffuse[0]=.15f;
            dc.surface.light_count=4;
            auto& lamp=dc.surface.lights[j];
            lamp.vector[1]=6; lamp.vector[2]=6; lamp.vector[3]=4;
            lamp.color[0]=j?3.f:0.f; lamp.attenuation[0]=1;
            lamp.set_node_id(0xfabc1234);
            if (j>=2) dc.set_native_cone(j,{{0,j==2?-1.f:1.f,j==2?-1.f:0.f},.4f,.85f,1});
            shm.end_write(0); renderer.poll_shm_frame(shm);
            if (!renderer.capture_bmp(shm,geometry,textures,nullptr,vw,vh,false)) return 229;
            beam[fog][j]=shm.channel()->rgba[vh/2*vw+vw/2]&255;
        }
        for(unsigned fog=0;fog<2;++fog) {
            auto* p=beam[fog];
            printf("Native spot fog=%u: off %u legacy %u aimed %u away %u\n",fog,p[0],p[1],p[2],p[3]);
            if (p[2]<p[0]+3 || p[3]!=p[0] || (!fog && p[1]!=p[2])) ++errors;
        }
    }
    printf("Visual controls: unlit wrap, dark glints, flat edges and both hemisphere directions PASS\n");
    renderer.set_visuals(0);
    printf("PaintHose: %u rotation, pivot and camera-up coverage checks\n",coverageChecks);
    printf("PaintHose: %u channel checks for mesh and billboard, dynamic vertices and indices\n",hoseChecks);
    printf("Sketch stress: %u objects in one 640x480 submission, all four channels, exact static reuse\n",count);
    printf("Sketch opacity: %u independent tiles, overflow and stale draws checked\n",outlineChecks);
    printf("Paired effects: %u submissions, %u identical RGBA pixels, stale inputs rejected\n",
           pairedRequests,pairedPixels);
    printf("WARP transitions: %u frames, %u channel checks, %u failures\n",frames,tests,errors);
    if (samples && !output.flush()) return 56;
    return errors?15:0;
}

