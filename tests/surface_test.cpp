#include "../src/fixes/coop_strokes.hpp"
#include <cstdio>
#include <cstring>
using namespace em2dx::net;
using namespace em2dx::coop::surfaces;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"Surface failed line %d\n",__LINE__);return 1;} } while(0)

struct Scene {
    SurfaceRoom room;
    mutable uint8_t bits[Surfaces::capacity]{};
    unsigned absent=96,wrong=96,blocked=96;
    mutable unsigned calls{};
    Object lookup(const SurfaceRef& ref) const {
        auto i=unsigned(&ref-&surfaceRefs[room.first]);
        return i==absent?nullptr:bits+i;
    }
    int value(Object a,const SurfaceRef& ref,bool restoring=false,Object* body=nullptr) const {
        if (restoring && a==bits+blocked) return -1;
        if (!a || a==bits+wrong || a!=lookup(ref)) return -1;
        if (body) *body=a;
        return *a;
    }
    void force(Object actor,bool paint) const {
        ++calls;
        if (actor!=bits+blocked) *actor=uint8_t(paint);
    }
};

int main() {
    unsigned checked=0,counters=0;
    for (auto room:surfaceRooms) {
        CHECK(room.count && room.count<=96 && room.first==checked);
        CHECK(surfacesFor(room.level).first==room.first);
        Scene game{room};
        for (unsigned i=0;i<room.count;++i) {
            auto ref=surfaceRefs[room.first+i];
            CHECK(ref.model && strchr(ref.name,'.'));
            for (unsigned j=0;j<i;++j) CHECK(_stricmp(ref.name,surfaceRefs[room.first+j].name));
            game.absent=i;
            CHECK(sample(game,room).get(i)==-1 && !apply(game,room,i,1));
            game.absent=96;game.wrong=i;
            CHECK(sample(game,room).get(i)==-1 && !apply(game,room,i,1));
            game.wrong=96;
            CHECK(apply(game,room,i,1) && !apply(game,room,i,1));
            auto s=sample(game,room);
            CHECK(s.size()==room.count && s.valid(room.count) && s.get(i)==1);
            CHECK(apply(game,room,i,0) && !apply(game,room,i,0));
            CHECK(sample(game,room).get(i)==0);
            ++checked;
        }
        unsigned k=0;
        for (unsigned i=0;i<room.count;++i) {
            auto index=surfaceRefs[room.first+i].stroke;
            if (index==255) continue;
            CHECK(index==k++);
            for (int solid:{0,1}) {
                game.bits[i]=uint8_t(solid);
                auto reading=[](Object,Object,int paint){return strokeSample(2.f,paint?5.f:15.f);};
                auto peer=sample(game,room,reading),mine=peer;
                CHECK(peer.valid(room) && peer.stroke[index]==(solid?103:35));
                mine.stroke[index]=1;
                StrokeRepair strokes;
                for (unsigned t=0;t<=200;t+=100)
                    CHECK(strokes.poll(t,t,room,peer,mine)==(t==200?i:StrokeRepair::none));
                mine.stroke[index]=255;
                CHECK(!mine.valid(room));
                mine.record(i,-1);
                mine.stroke[index]=1;
                CHECK(!mine.valid(room));
                game.absent=i;
                mine=sample(game,room,reading);
                CHECK(mine.valid(room) && !mine.stroke[index]);
                CHECK(strokes.poll(300,300,room,peer,mine)==StrokeRepair::none);
                game.absent=96;
                game.bits[i]=0;
            }
            ++counters;
        }
        CHECK(k==room.strokes);
        CHECK(!apply(game,room,room.count,1) && game.calls==2*room.count);
        auto s=sample(game,room);
        s.record(room.count,0);
        CHECK(!s.valid(room.count));
    }
    CHECK(checked==sizeof(surfaceRefs)/sizeof(surfaceRefs[0]));
    CHECK(!surfacesFor(42).count);
    CHECK(modelKey("Environments\\Frontierland\\ftl_gulch_01a_jump_toon_01a.nif")==0x03ea710d3f3eaa78ull);
    for (unsigned count=0;count<=96;++count) {
        Surfaces s;
        for (unsigned i=0;i<count;++i) s.record(i,i&1);
        CHECK(s.valid(count) && s.size()==count);
        if (count) CHECK(!s.valid(count-1));
        if (count<96) {s.painted[count/32]|=1u<<(count%32);CHECK(!s.valid(96));}
    }

    constexpr unsigned none=SurfaceRepair::none;
    auto room=surfacesFor(travel::key("ftl_gulch"));
    CHECK(room.count==50);
    Scene game{room};
    Surfaces host;
    host.record(1,1);host.record(49,1);
    SurfaceRepair repair;
    game.blocked=1;
    unsigned attempts=0;
    for (unsigned t=0;t<=1500;t+=100) {
        auto i=repair.poll(t,1+t,room.count,host,sample(game,room));
        if (i==none) continue;
        CHECK(t==600 || t==700 || t==1200);
        CHECK(i==(t==700?49u:1u));
        if (t==1200) game.blocked=96;
        CHECK(apply(game,room,i,host.get(i))==(t!=600));
        ++attempts;
    }
    CHECK(attempts==3 && game.calls==2 && game.bits[1] && game.bits[49]);
    host.record(1,0);
    for (unsigned t=1600;t<=2100;t+=100)
        CHECK(repair.poll(t,t,room.count,host,sample(game,room))==none);
    CHECK(repair.poll(2200,2100,room.count,host,sample(game,room))==none); // duplicate
    game.absent=1;
    CHECK(repair.poll(2300,2300,room.count,host,sample(game,room))==none);
    game.absent=96;
    for (unsigned t=2400;t<=2900;t+=100)
        CHECK(repair.poll(t,t,room.count,host,sample(game,room))==none);
    CHECK(repair.poll(3300,3300,room.count,host,sample(game,room))==none); // gap
    repair.tracking=false; // hold and resume
    for (unsigned t=3400;t<=4000;t+=100)
        CHECK(repair.poll(t,t,room.count,host,sample(game,room))==(t==4000?1u:none));
    CHECK(apply(game,room,1,0));
    // The source reverses mid-wait. A stale candidate cannot survive.
    host.record(1,1);
    for (unsigned t=4100;t<=5200;t+=100) {
        if (t==4600) host.record(1,0);
        if (t==4700) host.record(1,1);
        CHECK(repair.poll(t,t,room.count,host,sample(game,room))==none);
    }
    CHECK(counters==101);
    CHECK(!strokeSample(-1,5) && !strokeSample(1,NAN) && !strokeSample(NAN,5));
    CHECK(!strokeSample(1,0) && !strokeSample(5,5) && !strokeSample(1,INFINITY));
    for (float limit:{5.f,15.f}) {
        for (unsigned q=1;q<=254;++q) {
            float v=0;
            for (int j=0;j<20;++j) {
                float change=strokeAdjustment(v,limit,uint8_t(q));
                CHECK(change>=0 && change<=.9f);
                v+=change;
                CHECK(v<limit);
            }
            CHECK(strokeSample(v,limit)==q);
            CHECK(!strokeAdjustment(v,limit,0) && !strokeAdjustment(v,limit,255));
            for (int j=0;j<20;++j) v+=strokeAdjustment(v,limit,1);
            CHECK(v==0);
        }
    }
    StrokeRepair strokes;
    Surfaces source{},copy{};
    source.record(0,0);copy.record(0,0);
    source.stroke[0]=150;copy.stroke[0]=60;
    auto poll=[&](unsigned t,unsigned seq){return strokes.poll(t,seq,room,source,copy);};
    CHECK(poll(0,10)==none && poll(100,11)==none && poll(200,11)==none);
    source.stroke[0]=1;
    CHECK(poll(200,12)==none && poll(300,13)==none && poll(400,14)==0);
    CHECK(poll(700,15)==none);
    strokes.tracking=false;
    CHECK(poll(800,16)==none && poll(900,17)==none);
    source.record(0,1);
    CHECK(poll(1000,18)==none);
    copy.record(0,1);
    CHECK(poll(1100,19)==none && poll(1200,20)==none && poll(1300,21)==0);
    source.stroke[0]=64;
    CHECK(poll(1400,22)==none);
    source.record(1,1);copy.record(1,1);
    source.stroke[0]=source.stroke[1]=140;copy.stroke[1]=20;
    CHECK(poll(1500,23)==none && poll(1600,24)==none);
    CHECK(poll(1700,25)==1 && poll(1800,26)==0);
    printf("Verified %u partial counters at both polarities, 508 quantized targets, reversal, gaps and fairness\n",counters);
    printf("Verified %u catalog slots, both polarities, streaming, blocked restore, reversal and stale data\n",checked);
}
