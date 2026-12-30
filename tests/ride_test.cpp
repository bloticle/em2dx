#include "../src/fixes/coop_ride.hpp"
#include <cstdio>
#include <bit>
using namespace em2dx::coop::ride;
using namespace em2dx::net;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"Ride failed line %d\n",__LINE__);return 1;} } while(0)

struct Scene {
    struct Game {
        mutable uint8_t parts[6]{1,0,1,0,1,0};
        Object resolve(unsigned id) const {return id && id<=6?parts+id-1:nullptr;}
        int painted(Object actor) const {return *actor;}
        void force(Object actor,bool paint) const {*actor=uint8_t(paint);}
    } game;
    uint32_t ids[6]{1,2,3,4,5,6};
    int total=3;
    bool ready=true;
    bool spider() const {return ready;}
    const uint32_t* rotators(bool found) const {return found?ids:nullptr;}
    int count(bool) const {return total;}
    bool matches(Object actor,unsigned i) const {return actor==game.parts+i;}
};
RideMasks state(unsigned value) {
    return {63,uint8_t(value),value==0 || value==63?RidePhase::Stunned:RidePhase::Active,1};
}
int main() {
    Gate gate;
    Scene scene;
    unsigned yes=1,no=0;
    float zero=0;
    alignas(4) unsigned char key[24]{};
    Object str=key;
    auto setState=[&](const char* name) {
        auto len=unsigned(strlen(name));
        memcpy(key+4,&len,4);
        memcpy(key+12,name,len);
        gate.read("spiderBoss_State",4,reinterpret_cast<Object>(&str));
    };
    setState("low");
    gate.read("spiderBoss_IsFirstStage",1,reinterpret_cast<Object>(&yes));
    gate.read("spiderBoss_HasReachedTopPlatform",3,reinterpret_cast<Object>(&zero));
    gate.read("spiderBoss_Complete",1,reinterpret_cast<Object>(&no));
    CHECK(!sample(scene,gate).known);
    gate.read("spiderBoss_IgnoreHit",1,reinterpret_cast<Object>(&yes));
    CHECK(!sample(scene,gate).known);
    gate.read("spiderBoss_IgnoreHit",1,reinterpret_cast<Object>(&no));
    CHECK(sample(scene,gate)==state(21));
    scene.total=4;CHECK(!sample(scene,gate).known);
    scene.total=3;scene.ready=false;CHECK(!sample(scene,gate).known);
    scene.ready=true;
    for (unsigned id:{0u,1u,5u,17u}) {
        scene.ids[2]=id;CHECK(!sample(scene,gate).known);
    }
    scene.ids[2]=3;scene.game.parts[2]=255;CHECK(!sample(scene,gate).known);
    scene.game.parts[2]=1;
    CHECK(!apply(scene,gate,state(21),3) && !apply(scene,gate,state(17),2));
    CHECK(apply(scene,gate,state(21),2) && scene.game.parts[1]==1);
    CHECK(!apply(scene,gate,state(21),2));
    setState("stunned");CHECK(!sample(scene,gate).known);
    memset(scene.game.parts,1,6);scene.total=6;
    CHECK(sample(scene,gate)==state(63));
    gate.read("spiderBoss_Complete",1,reinterpret_cast<Object>(&yes));
    CHECK(!sample(scene,gate).known);

    RideRepair repair;
    auto local=state(2),host=state(1),other=host;
    other.platform=2;
    for (unsigned t=0;t<=1000;t+=100) {
        CHECK(!repair.poll(t,t,other,local));
        CHECK(!repair.poll(t,t,host,state(0)));
        CHECK(!repair.poll(t,t,host,local,false));
        CHECK(!repair.poll(t,t,{},local));
    }
    CHECK(!repair.poll(1100,1,host,local));
    CHECK(!repair.poll(1700,1,host,local));
    CHECK(!repair.poll(1800,2,host,local));
    for (unsigned t=1900;t<2400;t+=100) CHECK(!repair.poll(t,t,host,local));
    CHECK(!repair.poll(2400,2200,host,local));
    CHECK(repair.poll(2400,2400,host,local)==1);
    repair.dispatched(2400,1);
    repair.interrupt();
    for (unsigned t=0;t<=2000;t+=100) CHECK(!repair.poll(t+3000,t,host,local));

    // A delayed finishing hit is acknowledged even if the local game
    // has already entered stunned. The same target is legal next round.
    RideRepair round;
    for (unsigned t=0;t<=600;t+=100)
        CHECK(round.poll(t,t,state(63),state(31))==(t==600?32u:0u));
    round.dispatched(600,32);
    round.interrupt();
    for (unsigned t=0;t<=1200;t+=100) CHECK(!round.poll(t+800,t,state(63),state(31)));
    CHECK(!round.poll(2100,1300,state(63),state(63)));
    for (unsigned t=2200;t<=2800;t+=100)
        CHECK(round.poll(t,t,state(63),state(31))==(t==2800?32u:0u));

    unsigned cases=0;
    for (unsigned start=1;start<63;++start) for (unsigned target=0;target<=63;++target) {
        RideRepair policy;
        unsigned n=start,actions=0;
        for (unsigned t=0;t<=2600;t+=100) {
            auto bit=policy.poll(t,t,state(target),state(n));
            if (!bit) continue;
            CHECK(t>=600 && std::has_single_bit(bit) && ((n^target)&bit));
            n^=bit;
            CHECK(n==target || (n && n<63));
            policy.dispatched(t,bit);
            ++actions;
        }
        CHECK(n==target && actions==unsigned(std::popcount(start^target)));
        ++cases;
    }
    Encounter a{},b{};
    a.fight=b.fight=Fight::Ride;
    a.present=b.present=1u<<17;
    a.values[17]=b.values[17]=1;
    a.masks=state(1);b.masks=state(2);
    CHECK(a.valid() && b.valid() && a.difference(b)==(4u<<fieldCount));
    printf("%u Ride mask combinations reached the requested pattern without an early stun\n",cases);
}
