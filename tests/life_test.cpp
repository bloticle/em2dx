#include "../src/net/replication.hpp"
#include <cstdio>
using namespace em2dx::net;
using P=LifePhase;
using A=LifeAction;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"life failed at %d\n",__LINE__);return 1;} } while(0)
int main() {
    CHECK(puddlePhase(0,false,0)==P::Up && puddlePhase(22,true,1)==P::Unknown);
    CHECK(puddlePhase(21,false,0)==P::Leaving && puddlePhase(21,true,8)==P::Unknown);
    const P sub[]={P::Unknown,P::Down,P::Down,P::Returning,P::Returning,P::Helping,P::Helping,P::Wipe};
    for (unsigned i=0;i<8;++i) CHECK(puddlePhase(21,true,i)==sub[i]);
    HostLife host{};
    for (unsigned i=0;i<520;++i) {
        auto down=host.observe(P::Down);
        CHECK(down.serial==1+i%255 && down.busy());
        CHECK(!host.observe(P::Unknown).serial && host.observe(P::Down).serial==down.serial);
        host.observe(i%2?P::Returning:P::Helping);
        host.observe(P::Leaving);
        CHECK(host.observe(P::Up).phase==(i%2?P::Respawned:P::Revived));
        CHECK(host.observe(P::Up).serial==down.serial);
    }
    for (auto hz:{30,45,60,90,120}) for (auto actor:{0u,1u}) for (auto help:{true,false})
    for (auto missed:{true,false}) {
        LifeSync sync{};
        sync.bind(99,22);
        auto& h=sync.host[actor];
        auto& g=sync.guest[actor];
        unsigned entered=0,finished=0;
        for (int i=0;i<3*hz;++i) {
            int t=1000*i/hz;
            auto life=h.observe(t<1000?P::Down:t<1100?(help?P::Helping:P::Returning):P::Up);
            // Lose the entire transition. The same-room retry starts with
            // only the outcome. Simulate delayed local callbacks after it.
            if (t>=900 && t<1400) {sync.interrupt();continue;}
            sync.bind(99,22);
            if (i%5==2) continue;
            auto action=g.poll(t,i,life,(missed && !entered)?P::Up:P::Down,true);
            if (action==A::None) continue;
            if (action==A::Fall) {CHECK(t>=350 && t<900 && missed);++entered;}
            else {CHECK(t>=1500 && action==(help?A::Help:A::Return));++finished;}
            g.dispatched(action);
        }
        CHECK(entered==unsigned(missed) && finished==1 && !sync.guest[1-actor].serial);
        sync.bind(99,23);CHECK(!g.serial);
        g.serial=22;sync.bind(100,23);CHECK(!g.serial);
    }
    CHECK(fallAllowed({0,5},{4,5},{1,5},{1,5}));
    CHECK(!fallAllowed({1,5},{4,5},{1,5},{1,5}));
    CHECK(!fallAllowed({0,5},{4,6},{1,5},{1,5}));
    CHECK(!fallAllowed({0,5},{4,5},{0,5},{1,5}));
    CHECK(!fallAllowed({0,5},{4,5},{1,5},{}));
    CHECK(!fallAllowed({},{},{1,5},{1,5}));
    GuestLife immediate{};
    immediate.serial=7;
    immediate.dispatched(A::Fall);
    CHECK(immediate.poll(100,1,{7,P::Revived},P::Down,true)==A::None);
    CHECK(immediate.poll(200,2,{7,P::Revived},P::Down,true)==A::Help);
    GuestLife g{};
    for (unsigned i=0;i<50;++i) {
        CHECK(g.poll(100*i,i,{1,P::Revived},P::Down,true)==A::None);
        CHECK(g.poll(100*i,i,{1,P::Down},P::Up,false)==A::None);
    }
    CHECK(!g.matched);
    for (unsigned i=0;i<12;++i) CHECK(g.poll(5000+100*i,50,{2,P::Down},P::Up,true)==A::None);
    for (unsigned i=0;i<12;++i) CHECK(g.poll(6300+200*i,51+i,{2,P::Down},P::Up,true)==A::None);
    CHECK(g.poll(8600,63,{2,P::Wipe},P::Down,false)==A::None);
    for (unsigned i=0;i<12;++i) CHECK(g.poll(8700+100*i,64+i,{2,P::Down},P::Up,true)==A::None);
    for (bool isHost:{true,false}) {
        Replication r{};
        r.host=isHost;
        r.remote={1,0,255,1234};
        r.localAim=r.remoteAim={{},{1,0,0}};
        r.prior[0]=r.prior[1]={Buttons::read(r.remote),r.localAim};
        r.edges.push(r.prior[0].buttons,r.remoteAim);
        r.suppress(isHost?1:2);
        CHECK(!r.localAim.present() && !r.prior[0].buttons.held() && !r.prior[1].aim.present());
        CHECK(r.remote.lx && r.remoteAim.present());
        r.suppress(isHost?2:1);
        auto neutral=r.consume(true);
        CHECK(!neutral.lx && !neutral.buttons && !neutral.right && !r.activeAim().present());
        Prediction pred{};
        Positions here{},next{};
        unsigned down=isHost?0:1;
        pred.motion[0].valid=pred.motion[1].valid=true;
        pred.history[4].tick=4;
        pred.forget(1u<<down);
        CHECK(!pred.motion[down].valid && pred.motion[1-down].valid);
        CHECK(pred.history[4].tick==(down?0u:4u));
        r.authoritative.player[down].x=500;
        r.authoritative.player[1-down].x=4;
        CHECK(pred.plan(r,here,next,1u<<down));
        CHECK(!next.player[down].x && next.player[1-down].x>0);
        CHECK(!pred.plan(r,here,next,0));
    }
    puts("Life: 40 player/rate/outcome/loss combinations, wipe, retry, wrap, motion and controls passed");
}
