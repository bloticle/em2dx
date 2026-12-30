#include "../src/net/replication.hpp"
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace em2dx::net;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"landing failed at %d\n",__LINE__);return false;} } while(0)

struct Run {
    Prediction pred;
    Replication peer;
    Positions here{{{1,12,0},{3,13,0}}},next{};
    unsigned actor;
    explicit Run(unsigned hz,unsigned i):actor(i) {
        peer.begin(false,23,13,hz,here);
        peer.received=peer.tick=UINT32_MAX-12;
        peer.jump=0x4a530000;
    }
    float sample(float source,float sim,unsigned gap=1,float dx=0) {
        here.player[actor].y=sim;
        ++peer.tick;
        peer.received+=gap;
        peer.ack=peer.tick;
        pred.remember(peer.tick,here.player[1]);
        peer.authoritative=here;
        peer.authoritative.player[actor].y=source;
        peer.authoritative.player[actor].x+=dx;
        if (!pred.plan(peer,here,next)) return -100.f;
        return next.player[actor].y;
    }
};

static bool rates(unsigned hz,unsigned actor) {
    const float drop=9.f/hz;
    Run clean(hz,actor);
    // A one-tick offset at the same velocity must not interrupt a jump.
    for (unsigned k=0;k<30;++k) {
        float y=15-k*drop;
        float sim=k?y+drop:y;
        CHECK(clean.sample(y,sim)==sim);
    }
    for (unsigned test=0;test<7;++test) {
        Run run(hz,actor);
        float y=15;
        const float lag=(std::max)(.19f,drop+.03f);
        const float initial=lag-.8f*drop;
        CHECK(run.sample(y+drop,y+drop)==y+drop);
        for (unsigned k=0;k<4;++k,y-=drop) CHECK(run.sample(y,y+initial)==y+initial);
        if (test==1) ++run.peer.jump;
        if (test==3) ++run.peer.tick;
        if (test==4) run.pred={};
        if (test==6) {
            // Two actors are validated before either history is changed.
            auto old=run.pred.motion[actor].tick;
            run.here.player[1-actor].x=1000;
            run.peer.authoritative.player[actor].y=y;
            CHECK(!run.pred.plan(run.peer,run.here,run.next));
            CHECK(run.pred.motion[actor].tick==old);
            continue;
        }
        if (test==5) {
            run.pred.motion[actor].ack=run.peer.tick+1;
        }
        // A partial loss of vertical speed over two consecutive frames.
        const float before=y+lag;
        const auto actual=run.sample(y,before,test==2?2:1);
        if (test==2 || test==3 || test==4 || (test==1 && !actor) || (test==5 && actor)) {
            CHECK(actual>y);
            continue;
        }
        CHECK(actual==y);
        for (int k=0;k<3;++k) {
            float sim=y;
            y-=drop;
            CHECK(run.sample(y,sim)==y);
        }
        CHECK(run.sample(y,y)==y);
        CHECK(run.sample(y,y+.55f)>y);
    }
    return true;
}


// Send real input/ack pairs. The guest has landed while the host is
// acknowledging a slightly faster descent from several ticks earlier.
static bool delayed(unsigned hz,unsigned delay,bool jumpAgain) {
    Positions pos{{{1,12,0},{3,13,0}}};
    Replication host,guest;
    host.begin(true,12,44,hz,pos);guest.begin(false,12,44,hz,pos);
    host.session=7;
    auto a=host.hello(),b=guest.hello();
    CHECK(host.receive(&b,sizeof b) && guest.receive(&a,sizeof a));
    auto c=host.header(Kind::Ready),d=guest.header(Kind::Ready);
    CHECK(host.receive(&d,sizeof d) && guest.receive(&c,sizeof c));
    Prediction pred;
    Snapshot frames[32]{};
    const float step=10.f/hz;
    const unsigned land=delay+8;
    for (unsigned tick=1;tick<=land+delay+3;++tick) {
        float height=13+step*float(land-(std::min)(land,tick));
        if (jumpAgain && tick>land) height+=step*(tick-land)*.5f;
        pos.player[1].y=height;
        CHECK(guest.sendFrame({},pos,[&](auto bytes,int n){return host.receive(bytes,n);}));
        pred.remember(guest.tick,pos.player[1]);
        Positions original=pos;
        // 0.48 units of error in the air. Both actors land on y=13.
        original.player[1].y=(std::max)(13.f,height-.48f);
        if (tick>=land) original=pos;
        CHECK(host.sendFrame({},original,[&](auto bytes,int n) {
            if (n!=sizeof(Snapshot)) return false;
            std::memcpy(&frames[tick%32],bytes,n);return true;
        }));
        if (tick+1<=delay) continue;
        unsigned now=tick+1; // the controller reconciles before saving the next input
        height=13+step*float(land-(std::min)(land,now));
        if (jumpAgain && now>land) height+=step*(now-land)*.5f;
        pos.player[1].y=height;
        auto& latest=frames[(now-delay)%32];
        if (now==land) continue; // loss just before contact
        CHECK(guest.receive(&latest,sizeof latest));
        if (now==land+1) { // late old packet in same poll
            auto& old=frames[(now-delay-1)%32];
            CHECK(guest.receive(&old,sizeof old) && guest.ack==now-delay);
        }
        Positions next{};
        CHECK(pred.plan(guest,pos,next));
        // Probe each proposed target against the known local trajectory.
        // An older midair error must not pull the player below the floor
        // or interrupt the second jump.
        if (now>land) {
            if (next.player[1].y!=height)
                printf("delay %u at %u Hz, tick %u, ack %u, host %.4f, here %.4f, proposed %.4f\n",
                       delay,hz,now,guest.ack,latest.actors.player[1].y,height,next.player[1].y);
            CHECK(next.player[1].y==height);
        }
    }
    // A real disagreement after the guest stops must still converge.
    if (!jumpAgain) {
        guest.authoritative.player[1].y-=.48f;
        Positions next{};
        CHECK(pred.plan(guest,pos,next) && next.player[1].y<13.f);
    }
    return true;
}

struct Row { unsigned seq,pad; float host,sim,corrected; unsigned jump; };
enum class Replay { Legacy, Clean, Stalled };
static bool capture(const std::string& name,Replay mode) {
    std::ifstream file(name);
    CHECK(file.good());
    std::string line;
    std::vector<Row> rows;
    while (std::getline(file,line)) {
        auto start=line.find("FLIGHT: guest seq=");
        if (start==std::string::npos) continue;
        Row v{};
        CHECK(std::sscanf(line.c_str()+start,"FLIGHT: guest seq=%u pad=%x source=%f sim=%f corrected=%f jump=%x",
            &v.seq,&v.pad,&v.host,&v.sim,&v.corrected,&v.jump)==6);
        if (v.seq==3) rows.clear(); // cumulative game log, use only the last replay
        rows.push_back(v);
    }
    CHECK(rows.size()==181 && rows.back().seq==183 && rows.back().jump-rows.front().jump==2);
    float legacyPeak=0;
    unsigned legacyWrites=0;
    for (unsigned i=0;i<rows.size();++i) {
        auto& v=rows[i];
        CHECK(v.seq==i+3 && std::isfinite(v.sim) && std::isfinite(v.host) && std::isfinite(v.corrected));
        legacyPeak=(std::max)(legacyPeak,std::abs(v.host-v.sim));
        legacyWrites+=v.corrected!=v.sim;
    }
    if (mode==Replay::Legacy) {
        // The old run already lost jump momentum on ascent. Its later
        // positions are not valid inputs for replaying a different takeoff.
        printf("%s measured full-run peak %.5f, writes %u (reference only)\n",
               name.c_str(),legacyPeak,legacyWrites);
        CHECK(legacyWrites==35 && legacyPeak>.50f && legacyPeak<.51f);
        return true;
    }
    const bool stalled=mode==Replay::Stalled;
    // End the model at the last fast descent before the ground settles.
    unsigned end=rows.back().seq;
    if (stalled) {
        for (unsigned i=1;i<rows.size();++i)
            if (rows[i-1].host-rows[i].host>3.f/45) end=rows[i].seq;
        CHECK(end<rows.back().seq && std::abs(rows[end-3].host-rows.back().host)<.05f);
        printf("Full stalled recording %.5f before correction, %u writes. Compare through landing seq=%u\n",
               legacyPeak,legacyWrites,end);
    }
    Run run(45,0);
    run.peer.received=2;
    unsigned oldCount=0,count=0,first=0;
    float peak=0,remaining=0,oldPeak=0,oldRemaining=0;
    // Compare only through landing. Recorded positions are evidence up to
    // the first changed decision. After that, model the observed one-frame
    // loss of velocity on SetPosition, then resume the recorded displacement.
    float last=0;
    bool changed=false,stopped=false;
    for (auto v:rows) {
        CHECK(v.seq==run.peer.received+1);
        run.peer.jump=v.jump;
        const auto sim=changed?(stopped?last:last+v.sim-rows[v.seq-4].corrected):v.sim;
        auto y=run.sample(v.host,sim);
        CHECK(y>0);
        if (v.corrected!=v.sim) ++oldCount;
        stopped=y!=sim;
        if (stopped) {
            if (!first) first=v.seq;
            ++count;
        }
        if (std::abs(y-v.corrected)>.00005f) changed=true;
        oldPeak=(std::max)(oldPeak,std::abs(v.host-v.sim));
        oldRemaining=(std::max)(oldRemaining,std::abs(v.host-v.corrected));
        peak=(std::max)(peak,std::abs(v.host-sim));
        remaining=(std::max)(remaining,std::abs(v.host-y));
        last=y;
        if (v.seq>=end) break;
    }
    printf("%s recorded / modeled | peak before %.5f / %.5f | after %.5f / %.5f | writes %u / %u | first %u\n",
           name.c_str(),oldPeak,peak,oldRemaining,remaining,oldCount,count,first);
    if (stalled) {
        CHECK(first && first<end && peak<oldPeak*.65f && remaining<oldRemaining*.7f);
        CHECK(std::abs(last-rows[end-3].host)<.01f);
    } else CHECK(!count && !oldCount && !changed);
    return true;
}
int main(int argc,char** argv) {
    for (unsigned hz:{30u,45u,60u,90u,120u})
        for (unsigned i:{0u,1u}) if (!rates(hz,i)) return 1;
    puts("Both actors at 30/45/60/90/120 Hz, phase delay, sample gaps, fresh jumps, reset and invalid targets passed");
    for (unsigned hz:{30u,45u,60u,90u,120u})
        for (unsigned delay:{3u,5u,8u})
            if (!delayed(hz,delay,false) || !delayed(hz,delay,true)) return 1;
    puts("30 delayed position tests passed through contact, packet loss, reordering and a second launch");
    if (argc>1) {
        std::string prefix=std::string(argv[1])+"/";
        if (!capture(prefix+"jumpLegacy.txt",Replay::Legacy) || !capture(prefix+"steadyClean.txt",Replay::Clean) ||
            !capture(prefix+"steadyMotion.txt",Replay::Clean) ||
            !capture(prefix+"jumpMotion.txt",Replay::Stalled)) return 2;
    }
}
