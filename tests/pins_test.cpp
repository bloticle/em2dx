#include "../src/fixes/pin_mail.hpp"
#include "../src/ui/pin_menu.hpp"
#include "../src/fixes/pin_shop.hpp"
#include "../src/net/replication.hpp"
#include "../src/ui/multiplayer.hpp"
#include <fstream>
#include <cstdio>
using namespace em2dx::pins;
using em2dx::net::Replication;
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"Pins failed %s at %d\n",#x,__LINE__);return 1;} } while(0)
static bool ok(const Wallet&){return true;}
static bool fail(const Wallet&){return false;}
static Desk start(uint64_t id,unsigned i) {
    Desk d{};
    d.w.owner=id;d.w.linked=1;d.connect(3-id);
    d.w.day=12345;d.w.issued=d.w.copies[i]=2;
    return d;
}
static void restart(Desk& d) {
    Wallet w=d.w;
    d={};d.w=w;d.connect(3-w.owner);
}
int main(int argc,char** argv) {
    if(argc==2) {
        uint32_t words[95]{};
        CHECK(std::ifstream(argv[1],std::ios::binary).read(reinterpret_cast<char*>(words),sizeof(words)));
        CHECK(raiseBlind(words) && !raiseBlind(words));
        CHECK(9+int((words[8]>>8)&131071)-65535==27 && words[37]==0x39001800);
        puts("Retail Pin Trader blind and black bag continuation passed");
    }
    // Neither player has a session, lobby or loaded partner. Restart
    // both sides after every message, including before opening the offer.
    {
        Mailbox m{},n{};
        m.load(start(1,0).w,{});
        n.load(start(2,1).w,{});
        auto store=[](const Wallet& w,Mail msg){return w.valid() && msg.valid(w);};
        auto reboot=[](Mailbox& box){box.load(box.desk.w,box.mail);};
        auto offer=m.send(2,0,1,store);
        reboot(m);CHECK(m.repeat().matches(offer));
        CHECK(!n.receive(1,m.repeat(),store).serial);
        reboot(n);CHECK(n.desk.in.matches(offer) && n.mail.notice==1);
        CHECK(!n.answer(3,offer,true,store).serial);
        n.answer(1,offer,false,store);reboot(n);
        auto ack=m.receive(2,n.repeat(),store);reboot(m);
        n.receive(1,ack,store);reboot(n);
        CHECK(!m.busy() && !n.busy() && m.mail.notice==3);
        offer=m.send(2,0,1,store);
        n.receive(1,offer,store);reboot(n);
        CHECK(n.answer(1,offer,true,store).op==Op::Ready);
        reboot(n);
        auto commit=m.receive(2,n.repeat(),store);reboot(m);
        CHECK(m.repeat().matches(commit));
        n.receive(1,commit,store);reboot(n);
        auto finish=m.receive(2,n.repeat(),store);reboot(m);
        n.receive(1,finish,store);reboot(n);
        CHECK(!m.busy() && !n.busy() && m.desk.w.trades==1 && n.desk.w.trades==1);
        CHECK(m.desk.w.count(1) && n.desk.w.count(0));
        CHECK(m.mail.notice==2 && n.mail.notice==2);
    }
    {
        auto store=[](const Wallet& w,Mail msg){return w.valid() && msg.valid(w);};
        Mailbox p{},q{};
        p.load(start(1,0).w,{});q.load(start(2,1).w,{});
        auto offer=p.send(2,0,1,store);
        q.receive(1,offer,store);
        auto ready=q.answer(1,offer,true,store);
        CHECK(p.answer(2,offer,false,store).op==Op::Cancel);
        CHECK(p.send(3,0,2,store).op==Op::Offer);
        q.receive(1,p.receive(2,ready,store),store);
        CHECK(!q.busy() && !q.desk.w.trades && p.partner()==3);
        Display view;
        view.names={{2,"Test"},{3,"Other"}};
        view.desk=start(1,0);
        CHECK(!strcmp(view.interact(10),"Offer a pin") && !strcmp(view.interact(11),"Test"));
        CHECK(!view.interact(7));
        view.interact(9);CHECK(!strcmp(view.interact(11),"Other"));
        view.interact(0);view.interact(1);CHECK(!view.queue.cmd);
        view.interact(1);CHECK(view.queue.cmd==Send && view.queue.peer==3 && view.queue.want==1);
        view.queue={};view.desk=p.desk;view.dirty=true;
        CHECK(!strcmp(view.interact(7),"Offer queued"));
        view.interact(2);CHECK(!view.queue.cmd && strstr(view.detail,steamNote));
        view.interact(2);CHECK(view.queue.cmd==Notify && view.queue.peer==3);
        view.queue={};view.notified=true;
        view.interact(2);view.interact(2);CHECK(!view.queue.cmd);
        view.interact(0);CHECK(!view.queue.cmd);
        view.interact(0);CHECK(view.queue.cmd==Withdraw);
    }
    auto a=start(1,0),b=start(2,1);
    static_assert(sizeof(Wallet)==88);
    CHECK(a.w.valid() && a.w.count(7)==1 && a.w.count(8)==1 && !a.w.count(6));
    {
        Desk p{},q{};
        for(auto d:{&p,&q}) {
            d->w.owner=d==&p?6:7;d->w.day=12345;d->w.linked=1;
            d->connect(13-d->w.owner);
            CHECK(!d->stock(Wallet::firstDay-1,ok) && !d->stock(Wallet::lastDay+1,ok));
            CHECK(!d->stock(Wallet::firstDay,fail) && d->stock(Wallet::lastDay,ok));
            CHECK(!d->stock(Wallet::lastDay,ok) && !d->w.count(7));
        }
        for(unsigned i=0;i<6;++i) {
            q.receive(p.propose(0,1,ok),ok);
            q.receive(p.receive(q.receive(p.receive(q.accept(q.in,ok),ok),ok),ok),ok);
            CHECK(!p.w.count(0) && p.w.count(1) && q.w.count(0) && !q.w.count(1));
            CHECK(p.w.valid() && q.w.valid() && p.w.spares(0)==5-i);
        }
        CHECK(!p.propose(0,1,ok).serial && !p.stock(Wallet::firstDay,ok));
        auto old=start(1,0);old.w.legacyCredits=3;
        CHECK(old.stock(Wallet::firstDay,ok) && old.w.copies[0]==2 && old.w.count(7)==1);
    }
    CHECK(!a.propose(0,1,fail).serial && !a.propose(1,5,ok).serial && !a.propose(0,0,ok).serial);
    auto offer=a.propose(0,1,ok);
    b.receive(offer,ok);
    CHECK(b.in.serial && !b.accept(offer,fail).serial);
    a.receive(b.dismiss(b.in,true),ok);
    CHECK(!a.out.serial && !b.in.serial);
    CHECK(b.receive(offer,ok).op==Op::Decline && !b.in.serial);
    auto second=a.propose(0,1,ok);
    b.receive(second,ok);
    CHECK(!b.accept(offer,ok).serial);
    b.receive(a.dismiss(second,false),ok);
    CHECK(!b.in.serial);
    auto crossing=a.propose(0,1,ok);
    auto reverse=b.propose(1,0,ok);
    auto x=a.receive(reverse,ok),y=b.receive(crossing,ok);
    a.receive(y,ok);b.receive(x,ok);
    CHECK(!a.out.serial && !b.out.serial);
    for(unsigned i=0;i<6;++i) for(unsigned j=0;j<6;++j) if(i!=j) {
        for(unsigned cut=0;cut<=5;++cut) {
            a=start(1,i);b=start(2,j);
            auto s=a.propose(i,j,ok);b.receive(s,ok);
            if(cut>=1) s=b.accept(b.in,ok);
            if(cut>=2) s=a.receive(s,ok);
            if(cut>=3) s=b.receive(s,ok);
            if(cut>=4) s=a.receive(s,ok);
            if(cut>=5) b.receive(s,ok);
            restart(a);restart(b);
            b.connect(4);CHECK(!b.repeat().serial);b.connect(1);
            for(int k=0;k<4;++k) {
                auto l=a.repeat(),r=b.repeat();
                if(l.serial) a.receive(b.receive(l,ok),ok);
                if(r.serial) b.receive(a.receive(r,ok),ok);
            }
            unsigned done=cut>=2;
            CHECK(!a.w.partner && !b.w.partner && a.w.valid() && b.w.valid());
            CHECK(a.w.trades==done && b.w.trades==done && a.w.count(6)==done);
            CHECK(a.w.copies[i]+b.w.copies[i]==2 && b.w.copies[j]+a.w.copies[j]==2);
            CHECK(a.w.copies[j]==done && b.w.copies[i]==done);
        }
    }
    a=start(1,0);b=start(2,5);
    b.receive(a.propose(0,5,ok),ok);
    auto ready=b.accept(b.in,ok);
    CHECK(!a.receive(ready,fail).serial && !a.w.trades);
    auto commit=a.receive(ready,ok);
    CHECK(a.receive(ready,ok).op==Op::Commit && a.w.trades==1);
    CHECK(!b.receive(commit,fail).serial && !b.w.trades);
    auto receipt=b.receive(commit,ok);
    CHECK(b.receive(commit,ok).op==Op::Receipt && b.w.trades==1);
    CHECK(!a.receive(receipt,fail).serial && a.w.partner==2);
    auto finish=a.receive(receipt,ok);b.receive(finish,fail);
    CHECK(b.w.partner==1);b.receive(a.receive(receipt,ok),ok);
    CHECK(!a.w.partner && !b.w.partner && !b.receive(commit,ok).serial);
    Replication r{},t{};
    r.level=t.level=1;r.session=t.session=2;r.introduced=t.introduced=true;
    auto packet=t.pinPacket(offer);
    CHECK(!r.receive(&packet,sizeof(packet)-1));
    packet.session=3;CHECK(r.receive(&packet,sizeof(packet)) && !r.pinCount);
    packet.session=2;packet.signal.give=6;CHECK(!r.receive(&packet,sizeof(packet)));
    packet.signal=offer;CHECK(r.receive(&packet,sizeof(packet)) && r.receive(&packet,sizeof(packet)));
    CHECK(r.pinCount==1 && !r.received && !t.sent);
    auto root=std::filesystem::temp_directory_path()/(L"em2dx-pins-test-"+std::to_wstring(GetCurrentProcessId()));
    CHECK(std::filesystem::create_directory(root));
    File first,other;
    Wallet w{};
    CHECK(first.open(root,1,12345,w) && !w.pack && !w.issued && !other.open(root,1,12345,w));
    CHECK(first.save(a.w) && !first.save(b.w));first.close();
    CHECK(other.open(root,1,12345,w) && w.trades==1 && w.copies[5]==1);other.close();
    std::ofstream(root/"pins-1.dat",std::ios::binary)<<"invalid";
    CHECK(!first.open(root,1,12345,w));
    std::filesystem::remove_all(root);
    puts("Pins passed: 180 disconnect cases, duplicates, save failures, ownership, protocol and disk checks");
}
