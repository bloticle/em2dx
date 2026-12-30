#include "../src/fixes/coop_armor.hpp"
#include "../src/net/encounter.hpp"
#include <string>
#include <cstdio>

using namespace em2dx::coop::armor;
using namespace em2dx::net;
#define CHECK(expr) do { if (!(expr)) {std::fprintf(stderr,"armor failure line %d\n",__LINE__);return 1;} } while(0)

struct Scene {
    Node nodes[18]{};
    mutable unsigned char actor[18]{};
    mutable unsigned changes{};
    unsigned missing{},replaced{};
    Scene() {
        for (unsigned i=0;i<18;i++) {
            unsigned index=(i*7+3)%18;
            nodes[i]={index+1,(i==8 || i==17)?nullptr:&nodes[i+1]};
            actor[index]=index%2;
        }
    }
    Node* first(std::string_view name) const {
        return const_cast<Node*>(nodes)+(name=="BlotworxDragonArmorPiecesLeft"?0:9);
    }
    Object resolve(uint32_t id) const {
        return !id || id>18 || missing==id?nullptr:actor+id-1;
    }
    uint32_t identify(Object a) const {
        if (a-actor+1==replaced) return 0;
        auto model=models[a-actor];
        return piece(std::string("game\\masters\\FTL_blotworxDragon_01a_DragonBoss")+model+"_TOON.nif");
    }
    int painted(Object a) const {return *a;}
    void force(Object a,bool paint) const {++changes;*a=paint;}
};

int main() {
    constexpr auto all=DragonArmor::all;
    CHECK(!piece("ftl_blotworxdragon_01a_dragonbossleftjaw_toon.nif.bak"));
    CHECK(!piece("dragonbossleftjaw_toon.nif"));
    CHECK(!piece("ftl_blotworxdragon_01a_dragonbossother_toon.nif"));
    Scene scene;
    Roster roster;
    CHECK(roster.collect(scene,all));
    CHECK(roster.state.painted==0x2aaaa);
    for (unsigned i=0;i<18;i++) {
        auto bit=1u<<i;
        CHECK(roster.apply(scene,bit,!(i%2)));
        CHECK(!roster.apply(scene,bit,!(i%2)));
        CHECK(scene.changes==i+1);
    }
    CHECK(roster.collect(scene,all) && roster.state.painted==0x15555);
    CHECK(!roster.apply(scene,3,true));
    scene.replaced=1;
    CHECK(!roster.apply(scene,1,false) && !roster.collect(scene,all));
    scene.replaced=0;
    scene.missing=14;
    CHECK(!roster.collect(scene,all));
    scene.missing=0;
    scene.actor[17]=0xff;
    CHECK(!roster.collect(scene,all));
    CHECK(roster.collect(scene,DragonArmor::bellyAndTail));
    CHECK(!roster.apply(scene,1u<<17,true));
    scene.actor[17]=1;
    scene.nodes[17].next=&scene.nodes[0];
    CHECK(!roster.collect(scene,all));
    scene.nodes[17].next=nullptr;
    scene.nodes[3].id=scene.nodes[2].id;
    CHECK(!roster.collect(scene,all));

    Encounter host{};
    host.fight=Fight::Dragon;host.present=13;host.values[0]=1;host.values[2]=1;
    host.armor={all,1};
    CHECK(host.valid());
    Encounter local=host;
    local.armor.painted=2;
    CHECK(host.difference(local)==(1u<<fieldCount));
    for (float stage:{0.f,2.f,3.f,4.f,6.f,1.5f}) {
        auto bad=host;bad.values[0]=stage;
        CHECK(!bad.valid() && !bad.armorContext(local));
    }
    auto bad=host;bad.fight=Fight::Ride;bad.present=0;
    CHECK(!bad.valid());
    bad=host;bad.armor.painted=all+1;
    CHECK(!bad.valid());
    bad=host;bad.armor.known=0;
    CHECK(!bad.valid());
    bad=host;bad.values[2]=2;
    CHECK(bad.valid() && !host.armorContext(bad));
    bad=host;bad.values[0]=5;
    CHECK(bad.valid() && !host.armorContext(bad));
    bad=host;bad.present&=~4;
    CHECK(!bad.valid());

    DragonPending pending{};
    DragonRepair repair;
    auto poll=[&](unsigned time,unsigned seq=0) {
        return repair.poll(pending,time,seq?seq:time,host.armorContext(local),host.armor,local.armor,
                           host.values[3],local.values[3]);
    };
    CHECK(!poll(100) && !poll(200) && !poll(300) && !poll(400));
    host.armor.painted=2;
    CHECK(!poll(500)); // host reversed the hit before the grace period
    host.armor.painted=1;
    CHECK(!poll(600) && !poll(700) && !poll(800) && !poll(900));
    CHECK(!poll(1000,900)); // no fresh packet
    CHECK(!poll(1200)); // gap resets evidence
    CHECK(!poll(1300) && !poll(1400) && !poll(1500));
    local.values[2]=2;
    CHECK(!poll(1600));
    local.values[2]=1;
    local.values[3]=host.values[3]=-1;
    CHECK(!poll(1700) && !poll(1800) && !poll(1900) && !poll(2000));
    CHECK(poll(2100)==1 && !poll(2200));
    for (unsigned t=2300;t<5000;t+=100) CHECK(!poll(t)); // no callback storm if ignored
    // Reconnect after the model updates but before its script counter.
    repair={};
    local.armor.painted=3;
    for (unsigned t=5000;t<6000;t+=100) CHECK(!poll(t));
    local.values[3]=0;
    for (unsigned t=6000;t<6400;t+=100) CHECK(!poll(t));
    CHECK(poll(6400)==2);
    local=host;CHECK(!poll(6500) && !pending.bit);
    local.armor.painted=0;
    local.values[3]=-2;
    CHECK(!poll(6600) && !poll(6700) && !poll(6800) && !poll(6900));
    CHECK(poll(7000)==1);

    // A different piece changes in ordinary play while the force callback
    // is queued. The new counter alone cannot confirm the requested bit.
    local.values[3]=-1;local.armor.painted=4;
    for (unsigned t=7100;t<8000;t+=100) CHECK(!poll(t) && pending.bit==1);
    local.values[3]=0;local.armor.painted=5;
    CHECK(!poll(8000) && !pending.bit);
    for (unsigned t=8100;t<8400;t+=100) CHECK(!poll(t));
    CHECK(poll(8400)==4);
    // No callback has arrived when the native phase changes.
    host.values[0]=local.values[0]=5;
    CHECK(!poll(8500) && !pending.bit);

    // All possible middle-stage masks, both orders for the model and
    // script changes, with a connection drop between requests.
    unsigned cases=0;
    auto expand=[](unsigned value) {return (value&3)|((value&252)<<4);};
    for (unsigned src=0;src<256;++src) for (unsigned dst=0;dst<256;++dst)
    for (bool modelFirst:{false,true}) {
        DragonArmor a{DragonArmor::bellyAndTail,expand(src)},b{a.known,expand(dst)};
        float here=float(std::popcount(src)-4),goal=float(std::popcount(dst)-4);
        DragonPending lock{};
        DragonRepair planner{};
        unsigned dispatches=0;
        for (unsigned t=100;t<=20000;t+=100) {
            auto bit=planner.poll(lock,t,t,9,b,a,goal,here);
            if (!bit) {
                if (!lock.bit && !a.difference(b)) break;
                continue;
            }
            CHECK(std::has_single_bit(bit) && (bit&a.difference(b)));
            ++dispatches;
            float next=here+((bit&b.painted)?1.f:-1.f);
            if (modelFirst) a.painted^=bit;
            else here=next;
            planner={};
            for (unsigned n=0;n<7;++n) {
                t+=100;
                CHECK(!planner.poll(lock,t,t,9,b,a,goal,here) && lock.bit==bit);
            }
            if (!modelFirst) a.painted^=bit;
            here=next;
        }
        CHECK(!lock.bit && here==goal && !a.difference(b) && dispatches==unsigned(std::popcount(src^dst)));
        ++cases;
    }
    // Each PC threshold is safe even if the piece that closes the
    // counter gap would expose the spatter while other swaps remain.
    for (int end:{9,-9,5,-7,13,-25}) {
        unsigned stage=std::abs(end)==9?1:std::abs(end)<9?2:5;
        unsigned mask=DragonArmor::mask(float(stage),1);
        DragonArmor a{mask,end>0?1u:66u},b{mask,end>0?66u:1u};
        float here=float(end+(end>0?-1:1));
        DragonPending lock{};
        DragonRepair planner{};
        unsigned n=0;
        for (unsigned t=100;t<=2000;t+=100) {
            auto bit=planner.poll(lock,t,t,stage*4+1,b,a,float(end),here);
            if (!bit) continue;
            a.painted^=bit;
            here+=(a.painted&bit)?1.f:-1.f;
            ++n;
            CHECK(DragonRepair::trigger(stage,here)==(n==3));
        }
        CHECK(n==3 && !lock.bit && !a.difference(b) && here==end);
    }
    printf("%u delayed callback swaps, six threshold orders passed\n",cases);
    puts("18 shuffled armor pieces, native request gating, reversal, gap, stale and phase checks passed");
}
