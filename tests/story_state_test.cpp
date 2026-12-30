#include "../src/net/replication.hpp"
#include "../src/net/recovery.hpp"
#include <cstdio>
using namespace em2dx::net;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"story: %s at %d\n",#x,__LINE__);return 1;} } while(0)
int main() {
    StoryState scene{};
    CHECK(scene.valid(false) && scene.scenes.read(0)==-2);
    for (unsigned i=0;i<sceneCount;i++)
        CHECK(scene.scenes.record(i,int(i%3)-1));
    CHECK(scene.valid(true) && !scene.valid(false));
    for (unsigned i=0;i<sceneCount;i++)
        CHECK(scene.scenes.read(i)==int(i%3)-1);
    CHECK(!scene.scenes.record(sceneCount,1) && !scene.scenes.record(0,2));
    CHECK(scene.scenes.record(0,1) && scene.scenes.record(0,0) && scene.scenes.read(0)==0);
    scene.scenes.bits[11]|=0x80000000u;
    CHECK(!scene.valid(true));
    IntroReplay replay{123};
    CHECK(!replay.active(20,123,0,false,true));
    CHECK(!replay.active(70,123,42,true,false));
    CHECK(replay.active(100,123,42,true,true));
    CHECK(!replay.active(200,123,73,true,true) && !replay.room);
    replay={123};
    CHECK(!replay.active(10,123,0,false,true));
    CHECK(!replay.active(10011,123,42,true,true) && !replay.room);
    replay={123};
    CHECK(!replay.active(50,234,42,true,true) && !replay.room);
    unsigned checked=0;
    for (auto state:travel::entries) {
        Replication visitor{};
        visitor.hosted=true;
        visitor.level=travel::key(state.substr(0,state.find('.')));
        const auto entry=travel::key(state);
        const auto previous=visitor.level^123u;
        CHECK(!visitor.redirectRespawn(true,false,true,previous,entry));
        CHECK(visitor.redirectRespawn(true,true,true,previous,entry));
        visitor.party.pending=true;
        CHECK(visitor.redirectRespawn(true,false,true,previous,entry));
        CHECK(!visitor.redirectRespawn(true,false,true,visitor.level,entry));
        CHECK(!visitor.redirectRespawn(true,false,true,previous,0));
        CHECK(!visitor.redirectRespawn(true,false,false,previous,entry));
        CHECK(!visitor.redirectRespawn(false,false,true,previous,entry));
        visitor.host=true;
        CHECK(!visitor.redirectRespawn(true,true,true,previous,entry));
        ++checked;
    }
    CHECK(checked>0);
    std::printf("Checked guest-only and simultaneous respawn routing at %u entrances\n",checked);
    constexpr Positions spawn{{{1,2,3},{4,5,6}}};
    Replication host{},guest{};
    host.begin(true,123,9,60,spawn);
    guest.begin(false,123,9,60,spawn);
    host.session=456;
    host.checkpoint=guest.checkpoint=87;
    host.story.record(0,2);
    host.story.record(1,3);
    host.story.record(31,-1);
    host.story.record(storyCount,100);
    CHECK(host.story.present.word[0]==0x80000003u);
    for(unsigned i=32;i<storyCount;++i) {
        host.story.record(i,storyKeys[i].high+1);
        CHECK(!host.story.present.has(i));
        host.story.record(i,i%2?storyKeys[i].low:storyKeys[i].high);
        CHECK(host.story.present.has(i));
    }
    CHECK(host.story.valid(true));
    auto invalidTail=host.story;
    invalidTail.present.word[storyCount/32]|=0x80000000u;
    CHECK(!invalidTail.valid(true));
    invalidTail=host.story;
    invalidTail.value[storyCount-1]=-128;
    CHECK(!invalidTail.valid(true));
    CHECK(!host.story.valid(false));
    auto h=host.hello(),g=guest.hello();
    auto bad=g;
    bad.story=h.story;
    CHECK(!host.receive(&bad,sizeof(bad)));
    bad=h;
    bad.story.value[0]=4;
    CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=h;
    bad.story.value[3]=1;
    CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=h;
    bad.h.version--;
    CHECK(!guest.receive(&bad,sizeof(bad)));
    CHECK(!guest.story.present);
    CHECK(host.receive(&g,sizeof(g)) && guest.receive(&h,sizeof(h)));
    CHECK(guest.story==host.story);
    // A host clock is usable before player assignment. Clock packets
    // cannot move the input watermark or name an asset for the guest.
    {
        auto visitor=guest;
        visitor.hosted=true;
        const auto before=visitor.received;
        const auto a=host.scenePacket({712,1,2200});
        const auto b=host.scenePacket({712,1,2267});
        CHECK(!host.receive(&a,sizeof(a)));
        CHECK(!visitor.receive(&a,sizeof(a)-1));
        CHECK(visitor.receive(&b,sizeof(b)) && visitor.receive(&a,sizeof(a)));
        CHECK(visitor.scene.ms==2267 && visitor.received==before && !visitor.ready);
        auto wrong=host.scenePacket({712,2,0});
        ++wrong.session;
        CHECK(visitor.receive(&wrong,sizeof(wrong)) && visitor.scene.ms==2267);
        --wrong.session;
        ++wrong.h.level;
        CHECK(visitor.receive(&wrong,sizeof(wrong)) && visitor.scene.ms==2267);
        --wrong.h.level;
        wrong.time.shot=20;
        CHECK(!visitor.receive(&wrong,sizeof(wrong)));
        wrong.time={712,0,3600001};
        CHECK(!visitor.receive(&wrong,sizeof(wrong)));
        constexpr float dt=.016f;
        auto clock=visitor.scene;
        CHECK(clock.step({712,0,9500},dt,42)==.2f);
        CHECK(clock.step({712,1,1},dt,42)==.2f);
        CHECK(clock.step({712,1,2400},dt,42)==0);
        CHECK(clock.step({712,2,0},dt,42)==0);
        CHECK(clock.step({712,1,2260},dt,42)==dt);
        CHECK(clock.step({712,1,0},dt,251)==dt);
        CHECK(clock.step({713,1,0},dt,0)==dt);
        CHECK(clock.step({712,1,0},0,0)==0);
        visitor.resume(123,spawn);
        CHECK(!visitor.scene.film && !visitor.sceneReceived);
    }
    auto hr=host.header(Kind::Ready),gr=guest.header(Kind::Ready);
    CHECK(host.receive(&gr,sizeof(gr)) && guest.receive(&hr,sizeof(hr)));
    {
        auto follower=guest;
        follower.hosted=true;
        auto source=host;
        source.hosted=true;
        auto stale=StoryStandby{source.idle(true),source.story};
        source.story.record(1,4);
        auto progress=StoryStandby{source.idle(true),source.story};
        CHECK(!source.receive(&progress,sizeof(progress)));
        auto invalid=progress;
        invalid.story.value[1]=-1;
        CHECK(!follower.receive(&invalid,sizeof(invalid)));
        CHECK(follower.story.value[1]==3);
        CHECK(follower.receive(&progress,sizeof(progress)) && follower.story.value[1]==4);
        CHECK(follower.receive(&stale,sizeof(stale)) && follower.story.value[1]==4);
    }
    Snapshot update{};
    auto send=[&](const void* ptr,int n){
        if (n!=sizeof(update)) return false;
        std::memcpy(&update,ptr,n);
        return true;
    };
    CHECK(host.sendFrame({},spawn,send));
    auto stale=update;
    host.story.record(1,4);
    CHECK(host.sendFrame({},spawn,send));
    auto corrupt=update;
    corrupt.story.phaseStarted=2;
    CHECK(!guest.receive(&corrupt,sizeof(corrupt)));
    CHECK(guest.story.value[1]==3);
    CHECK(guest.receive(&update,sizeof(update)));
    CHECK(guest.receive(&stale,sizeof(stale)) && guest.story.value[1]==4);
    guest.clearMotion();
    CHECK(guest.story==host.story);
    host.story.record(0,3);
    auto travelPacket=host.arrive(321,spawn);
    CHECK(guest.receive(&travelPacket,sizeof(travelPacket)) && guest.story==host.story);
    auto reply=guest.arrive(321,spawn);
    CHECK(reply.story.valid(false));
    CHECK(host.receive(&reply,sizeof(reply)));
    host.resume(321,spawn);
    guest.resume(321,spawn);
    CHECK(!host.story.present && !guest.story.present);
    host.story.record(0,3);
    h=host.hello();g=guest.hello();
    CHECK(host.receive(&g,sizeof(g)) && guest.receive(&h,sizeof(h)));
    CHECK(guest.story==host.story);
    return 0;
}
