#include "../src/fixes/coop_mech.hpp"
#include <cstdio>
using namespace em2dx::coop::mech;
using namespace em2dx::net;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"Prescott failed line %d\n",__LINE__);return 1;} } while(0)

struct Scene {
    mutable uint8_t parts[8]{};
    unsigned wrong{},missing{};
    mutable unsigned contacts{},changes{};
    uint32_t named(std::string_view name) const {
        if (name=="AI_Mech 01") return 9;
        for (unsigned i=0;i<3;i++) if (name==gears[i]) return 6+i;
        return 0;
    }
    uint32_t child(uint32_t parent,std::string_view name) const {
        if (parent==9) for (unsigned i=0;i<5;i++) if (name==children[i]) return i+1;
        return 0;
    }
    Object resolve(uint32_t id) const {
        return id && id<=8 && missing!=id?parts+id-1:nullptr;
    }
    bool matches(Object a,unsigned i) const {return a==parts+i && wrong!=i+1;}
    int painted(Object a) const {return *a;}
    void force(Object a,bool paint) const { *a=paint; ++changes; }
    void contact(Object a) const { if (a==parts) ++contacts; }
};

Encounter outside(unsigned bits) {
    Encounter state{};
    state.fight=Fight::Prescott;
    state.present=(7u<<mechPath)|(31u<<mechDead);
    state.mech={255,uint16_t(bits)};
    state.values[mechPath]=1;
    for (unsigned i=0;i<5;i++) if (!(bits&(1u<<i))) ++state.values[thinned];
    return state;
}

int main() {
    Scene game;
    Roster roster;
    for (unsigned bits=0;bits<=255;++bits) {
        for (unsigned i=0;i<8;++i) game.parts[i]=(bits>>i)&1;
        roster.collect(game,true);
        CHECK(roster.state.known==255 && roster.state.painted==bits);
        auto local=outside(bits),host=outside(bits^255);
        CHECK(local.valid() && host.valid() && local.difference(host));
        MechHits hits{100,200};MechRepair repair{};
        for (unsigned tick=1;tick<=14;++tick) {
            auto action=repair.poll(hits,tick*100,tick,host,local);
            CHECK(!action.hit);
            if (tick<=4 || tick>12) {CHECK(!action.bit);continue;}
            CHECK(action.bit && roster.apply(game,action) && !roster.apply(game,action));
            roster.collect(game,true);
            local=outside(roster.state.painted);
        }
        CHECK(!host.difference(local));
    }
    CHECK(game.changes==2048 && !game.contacts);
    game.missing=2;roster.collect(game,true);CHECK(roster.state.known==MechParts::cogs);
    game.missing=0;game.wrong=7;roster.collect(game,true);CHECK(roster.state.known==MechParts::faces);
    game.wrong=0;roster.collect(game,false);CHECK(roster.state.known==MechParts::faces);
    game.parts[1]=1;
    CHECK(!roster.apply(game,{0,1,false}));
    game.parts[1]=0;
    CHECK(!roster.apply(game,{0,3,false}));
    CHECK(!roster.apply(game,{1,1,false}));

    // All powered two-cog swaps. In either bit order the outgoing cog
    // must be sketched before painting its replacement, including when
    // the socket dies with the sketch still in the game's event queue.
    for (auto first:{32u,64u,128u}) for (auto other:{32u,64u,128u}) if (first!=other) {
        auto target=outside(224^first),current=outside(224^other);
        for (auto i:{zap2,zap5,zap6}) target.values[i]=current.values[i]=1;
        MechHits seen{1,2};
        MechRepair plan{};
        unsigned requests=0;
        for (unsigned i=1;i<=26;i++) {
            if (i==6) plan={};
            if (i==16) current.mech.painted^=first;
            auto req=plan.poll(seen,i*100,i,target,current);
            if (i==5) CHECK(req.bit==first && !req.paint);
            if (!req.bit) continue;
            ++requests;
            if (i!=5) {
                CHECK(i>=16 && req.bit==other && req.paint);
                current.mech.painted|=other;
            }
            CHECK(current.mech.painted!=224 && !req.hit && !req.finish);
        }
        CHECK(requests==2 && !seen.surface && !target.difference(current));
    }
    {
        auto target=outside(0),current=outside(3);
        MechHits seen{1,2};
        MechRepair plan{};
        for (unsigned i=1;i<=30;i++) {
            if (i==6) {plan={};target.values[damage]=1;}
            if (i==13) current.mech.painted=2;
            if (i==19) current.values[thinned]=4;
            auto req=plan.poll(seen,i*100,i,target,current);
            if (i==5) CHECK(req.bit==1 && !req.beforeHit);
            else if (i==27) CHECK(req.bit==2 && req.beforeHit==1);
            else CHECK(!req.bit && !req.hit);
        }
    }
    puts("Six powered cog swaps and pending plate across reconnect and head hit passed");
    auto host=outside(31),local=outside(0);
    host.values[damage]=1;
    auto blocked=[&](Encounter a,Encounter b) {
        MechHits hits{100,200};MechRepair repair{};
        for (unsigned t=1;t<=25;t++) {
            auto request=repair.poll(hits,t*100,t,a,b);
            if (request.bit || request.hit) return false;
        }
        return true;
    };
    auto bad=host;bad.values[damage]=-50;
    CHECK(!bad.valid() && blocked(bad,local));
    bad=host;bad.values[damage]=3;CHECK(blocked(bad,local));
    bad=host;bad.values[mechPath]=0;CHECK(blocked(bad,local));
    bad=host;bad.values[cogIntro]=2;CHECK(!bad.valid() && blocked(bad,local));
    bad=host;bad.values[cogIntro]=1;CHECK(bad.valid() && bad.activeMech() && !bad.victory().result);
    bad=host;bad.values[mechDead]=1;CHECK(!bad.valid() && blocked(bad,local));
    bad=host;bad.values[thinned]=1;CHECK(blocked(bad,local));
    bad=host;bad.mech.known=7;CHECK(!bad.valid() && blocked(bad,local));
    bad=host;bad.present=0x7f60;CHECK(!bad.valid() && blocked(bad,local));
    bad=host;bad.fight=Fight::Ride;CHECK(!bad.valid() && blocked(bad,local));
    CHECK(blocked(local,host));
    bad=outside(2);bad.values[thinned]=5;CHECK(blocked(host,bad));
    bad=outside(2);bad.mech.known=224;bad.mech.painted=0;CHECK(blocked(host,bad));

    // Simulate the script sketch and repaint callbacks. Either PC can be
    // anywhere in a cycle when the first snapshot reaches the guest.
    unsigned cases=0;
    for (unsigned behind=0;behind<2;++behind) for (unsigned ahead=behind+1;ahead<=2;++ahead)
    for (unsigned start=0;start<32;++start) for (unsigned goal=0;goal<32;++goal) {
        Scene scene;
        for (unsigned i=0;i<5;++i) scene.parts[i]=(start>>i)&1;
        MechHits seen{111,222};
        MechRepair repair;
        auto target=outside(goal);
        target.values[damage]=float(ahead);
        unsigned damageNow=behind;
        for (unsigned tick=1;tick<=120;++tick) {
            Roster check;
            check.collect(scene,true);
            auto current=outside(check.state.painted);
            current.values[damage]=float(damageNow);
            if (!target.difference(current)) break;
            auto request=repair.poll(seen,tick*100,tick,target,current);
            if (!request.hit && !request.bit) continue;
            if (damageNow<ahead) {
                if (request.hit) {
                    CHECK(request.hit==damageNow+1 && !check.state.painted);
                    CHECK(check.apply(scene,request));
                    ++damageNow;
                    for (unsigned i=0;i<5;++i) scene.parts[i]=1;
                } else {
                    CHECK(request.beforeHit==damageNow+1 && !request.paint);
                    CHECK(check.apply(scene,request));
                }
            } else {
                CHECK(!request.beforeHit && !request.hit && check.apply(scene,request));
            }
        }
        Roster check;
        check.collect(scene,true);
        CHECK(check.state.painted==goal && damageNow==ahead && scene.contacts==ahead-behind);
        CHECK(!seen.pendingPlate && !seen.pendingHit);
        ++cases;
    }
    CHECK(cases==3072);
    printf("Prescott: %u interrupted face and damage combinations converged through simulated callbacks.\n",cases);

    {
        // A second plate changes after observation. Discard the stale
        // request, then hold the new request across loss until both the
        // native plate and script counter agree.
        Scene scene;
        scene.parts[1]=scene.parts[4]=1;
        Roster check;
        check.collect(scene,true);
        MechHits seen{111,222};
        MechRepair repair;
        auto current=outside(18);
        for (unsigned tick=1;tick<=50;++tick) {
            auto request=repair.poll(seen,tick*100,tick,host,current);
            if (tick==9) {
                CHECK(request.bit==2 && request.beforeHit==1);
                scene.parts[4]=0;
                CHECK(!check.apply(scene,request) && !scene.changes);
                repair.cancel(seen,request);
                CHECK(!seen.pendingPlate);
                current=outside(2);
                check.collect(scene,true);
            } else if (tick==18) {
                CHECK(request.bit==2 && request.beforeHit==1 && check.apply(scene,request));
                repair={};
                seen.enter(111,222);
            } else if (tick==40) {
                CHECK(request.hit==1 && !request.bit);
                check.collect(scene,true);
                CHECK(check.apply(scene,request));
            } else CHECK(!request.hit && !request.bit);
            if (tick==28) current.mech.painted=0;
            if (tick==31) current.values[thinned]=5;
        }
        CHECK(scene.contacts==1 && scene.changes==1 && !seen.pendingPlate);
    }

    {
        // A face disappears after sampling but before the local dispatch.
        // Preserve the earlier hit and require fresh evidence for the retry.
        Scene changing;
        Roster check;
        MechHits prior{100,200,1u<<1};
        MechRepair repair;
        auto a=host,b=local;
        a.values[damage]=2;b.values[damage]=1;
        for (unsigned tick=1;tick<=30;++tick) {
            check.collect(changing,true);
            auto action=repair.poll(prior,tick*100,tick,a,b);
            CHECK(action.hit==((tick==9 || tick==18)?2u:0u));
            if (tick==9) {
                changing.missing=4;
                CHECK(!check.apply(changing,action) && !changing.contacts);
                repair.cancel(prior,action);
                CHECK(prior.issued==(1u<<1));
                changing.missing=0;
            } else if (action.hit) CHECK(check.apply(changing,action));
        }
        CHECK(changing.contacts==1 && prior.issued==6);
    }

    MechHits history;
    history.enter(100,200);
    for (unsigned hit=1;hit<=2;++hit) {
        MechRepair repair;
        host.values[damage]=float(hit);local.values[damage]=float(hit-1);
        for (unsigned t=1;t<=9;t++) CHECK(!repair.poll(history,t*100,t==9?8:t,host,local).hit);
        for (unsigned t=12;t<=32;t++) {
            auto request=repair.poll(history,t*100,t,host,local);
            CHECK(!request.bit && request.hit==(t==20?hit:0));
            if (request.hit) CHECK(roster.apply(game,request));
        }
        CHECK(game.contacts==hit);
        history.enter(100,200);
        repair={};
        for (unsigned t=1;t<=20;t++) CHECK(!repair.poll(history,t*100,t,host,local).hit);
        if (hit==1) {
            // The script updated damage just before the disconnect, but
            // the repaint is not visible yet. Do not reuse this opening.
            host.values[damage]=2; local.values[damage]=1;
            repair={};
            for (unsigned t=1;t<=30;t++) {
                auto request=repair.poll(history,t*100,t,host,local);
                CHECK(!request.bit && !request.hit && history.awaitingRepaint==1);
            }
            auto repainted=outside(31);
            repainted.values[damage]=1;
            auto request=repair.poll(history,3100,31,host,repainted);
            CHECK(!request.bit && !request.hit && !history.awaitingRepaint);
        }
    }
    history.enter(100,201);CHECK(!history.issued && !history.awaitingRepaint);
    auto a=outside(224),b=outside(192);
    a.values[zap2]=1;CHECK(blocked(a,b));
    for (auto i:{zap2,zap5,zap6}) a.values[i]=b.values[i]=1;
    CHECK(blocked(a,b));
    // A played cog intro must allow subsequent surfaces to change. The
    // third powered cog still requires a separate campaign victory.
    a.values[cogIntro]=b.values[cogIntro]=1;
    CHECK(blocked(a,b));
    auto live=b;
    live.mech.painted=128;
    CHECK(!blocked(b,live));
    auto paint=a;
    paint.mech={};
    CHECK(!paint.victory().result);
    paint.values[mechDead]=1;
    CHECK(paint.victory().result==MechExit::Paint);
    auto thin=paint;
    thin.values[damage]=-50;
    CHECK(thin.victory().result==MechExit::Thinner);
    auto pending=thin;pending.values[mechDead]=0;
    CHECK(!pending.victory().result && !pending.activeMech());
    pending=paint;pending.values[zap2]=0;
    CHECK(!pending.victory().result);
    unsigned endings=0;
    for (auto route:{0u,1u}) for (auto kind:{MechExit::Paint,MechExit::Thinner}) {
        const MechExit outcome{kind,route};
        const bool isPaint=kind==MechExit::Paint;
        for (unsigned mask=0;mask<(isPaint?7u:32u);++mask) {
            Scene state;
            unsigned start=isPaint?mask<<5:mask;
            for (unsigned i=0;i<8;i++) state.parts[i]=(start>>i)&1;
            MechHits history{123,travel::prescottRoom};
            MechRepair steps;
            unsigned final=0;
            for (unsigned t=1;t<=120;++t) {
                Roster parts;
                parts.collect(state,true);
                auto sample=outside(parts.state.painted);
                sample.values[mechPath]=float(route);
                sample.values[damage]=2;
                sample.values[cogIntro]=1;
                for (auto i:{zap2,zap5,zap6}) sample.values[i]=1;
                auto command=steps.poll(history,t*100,t,{},sample,outcome);
                if (!command.bit && !command.hit) continue;
                CHECK(!final && t>=13);
                if (command.finish) {
                    CHECK(command.finish==kind);
                    if (isPaint) CHECK(std::popcount(unsigned(parts.state.painted))==2);
                    else CHECK(command.hit==3 && !parts.state.painted);
                    ++final;
                }
                CHECK(parts.apply(state,command));
                // A reconnect before a callback must preserve reservations.
                steps={};
                history.enter(123,travel::prescottRoom);
            }
            CHECK(final==1 && state.contacts==unsigned(!isPaint) && history.finalIssued==kind);
            ++endings;
        }
    }
    CHECK(endings==78);
    {
        MechHits seen{123,travel::prescottRoom};
        MechRepair logic;
        auto verifyBlocked=[&](Encounter sample,MechExit result) {
            for (unsigned t=1;t<=25;t++) {
                auto cmd=logic.poll(seen,t*100,t,{},sample,result);
                if (cmd.hit || cmd.bit) return false;
            }
            return true;
        };
        auto locked=b;locked.values[zap5]=0;
        CHECK(verifyBlocked(locked,paint.victory()));
        locked=b;locked.values[cogIntro]=0;
        CHECK(verifyBlocked(locked,paint.victory()));
        CHECK(verifyBlocked(b,{MechExit::Paint,0}));
        CHECK(verifyBlocked(paint,thin.victory()));
        CHECK(verifyBlocked(thin,paint.victory()));
        seen.enter(123,1);
        CHECK(verifyBlocked(b,paint.victory()));
        seen.enter(123,travel::prescottRoom);
        Scene state;
        state.parts[6]=state.parts[7]=1;
        Roster parts;
        parts.collect(state,true);
        unsigned attempts=0;
        for (unsigned t=1;t<=60;t++) {
            auto cmd=logic.poll(seen,t*100,t,{},b,paint.victory());
            if (!cmd.bit) continue;
            CHECK(t>=26 && cmd.finish==MechExit::Paint);
            if (++attempts==1) {
                state.parts[6]=0;
                CHECK(!parts.apply(state,cmd));
                logic.cancel(seen,cmd);
                state.parts[6]=1;
            } else CHECK(parts.apply(state,cmd));
        }
        CHECK(attempts==2 && state.changes==1);
    }
    printf("Prescott: %u final callback cases across both outcomes and entry paths, stale gears rejected.\n",endings);
    puts("Prescott: 256 combinations, 2048 changes, two distinct contacts, no repeat after resume, unconfirmed endings excluded");
}
