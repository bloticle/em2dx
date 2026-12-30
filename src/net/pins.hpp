#pragma once
#include <cstdint>
#include <algorithm>

namespace em2dx::pins {
struct Pin { const char* key; const char* label; };
inline constexpr Pin catalog[]={
    {"Fantasia","Fantasia"},{"Happy_Haunt","Happy Haunt"},{"Be_Mine","Be Mine"},
    {"Very_Important_Date","A Very Important Date"},{"Twenty_Thirteen","2013"},
    {"Steamboat_Willie","Steamboat Willie"}
};
inline constexpr const char* trackers[]={
    "Challenge_DriveHardBargain_Tracker","Challenge_SeriousPinCollector_Tracker","Challenge_HeadCloud_Tracker"
};
enum class Op:uint32_t { Empty, Offer, Decline, Cancel, Ready, Commit, Receipt, Finish };
struct Signal {
    uint64_t serial{};
    Op op{};
    uint16_t give{},want{}; // always from the proposer's point of view
    bool valid() const {
        return serial && op>=Op::Offer && op<=Op::Finish && give<6 && want<6 && give!=want;
    }
    bool matches(Signal s) const {return serial==s.serial && give==s.give && want==s.want;}
    Signal as(Op type) const {return {serial,type,give,want};}
};
static_assert(sizeof(Signal)==16);

// Durable states are the next message to send. Ready reserves a spare.
// Commit and Receipt include the exchange in the very same disk write.
struct Wallet {
    uint64_t owner{},serial{},partner{};
    Signal pending{};
    uint32_t copies[6]{},issued{},trades{},day{},legacyCredits{},linked{},pack{};
    // Preserve the v1 disk layout. pack=0 is unclaimed. 1..7 encodes
    // zero to six sealed outgoing copies. None count as a collected pin.
    static constexpr unsigned firstDay=155589, lastDay=155602; // Dec 28-Jan 10 UTC
    static bool event(unsigned now) {return now>=firstDay && now<=lastDay;}
    unsigned edition() const {return uint32_t(owner)%6;}
    unsigned sealed(unsigned i) const {return pack && i==edition()?pack-1:0;}
    unsigned spares(unsigned i) const {
        return i<6?sealed(i)+(copies[i]?copies[i]-1:0):0;
    }
    bool valid() const {
        if(!owner || pack>7 || legacyCredits>6 || (pack && !linked) || linked>1 || !day || issued>1000006) return false;
        uint64_t total=sealed(edition());
        for(auto n:copies) total+=n;
        if(total!=issued || (trades && !issued)) return false;
        if(!partner) return pending.op==Op::Empty && !pending.serial && !pending.give && !pending.want;
        if(partner==owner || !pending.valid()) return false;
        if(pending.op==Op::Ready) return spares(pending.want)>0;
        return trades && (pending.op==Op::Receipt || (pending.op==Op::Commit && pending.serial==serial));
    }
    uint32_t count(unsigned i) const {
        if(i<6) return copies[i]?1u:0u;
        if(i==6) return trades?1u:0u;
        if(i==7) {
            unsigned distinct=0;
            for(auto n:copies) distinct+=n!=0;
            return std::min(3u,distinct);
        }
        return i==8?linked:0;
    }
    void lock(uint64_t peer,Signal s) {partner=peer;pending=s;}
    void swap(unsigned give,unsigned want) {if(sealed(give)) --pack;else --copies[give];++copies[want];++trades;}
};
struct Desk {
    Wallet w{};
    uint64_t peer{};
    Signal out{},in{};
    uint64_t lastOffer{};
    const char* status{};
    void connect(uint64_t id) {
        if(id!=peer) {peer=id;in=out={};lastOffer=0;status=nullptr;}
    }
    Signal repeat() const {
        if(!peer) return {};
        if(w.partner) return w.partner==peer?w.pending:Signal{};
        return out;
    }
    template<class Save> bool persist(const Wallet& next,Save save) {
        if(!next.valid() || !save(next)) {status="Cannot save pin data";return false;}
        w=next;return true;
    }
    template<class Save> bool stock(unsigned now,Save save) {
        if(!w.linked || w.pack || !Wallet::event(now) || w.partner) return false;
        auto n=w;n.pack=7;n.issued+=6;
        if(!persist(n,save)) return false;
        status="Six copies to trade";return true;
    }
    template<class Save> Signal propose(unsigned give,unsigned want,Save save) {
        if(!peer || in.serial || out.serial || w.partner || give>=6 || want>=6 || give==want ||
           !w.spares(give) || w.serial==UINT64_MAX) return {};
        auto n=w;++n.serial;
        if(!persist(n,save)) return {};
        status="Offer sent";
        return out={w.serial,Op::Offer,uint16_t(give),uint16_t(want)};
    }
    template<class Save> Signal accept(Signal seen,Save save) {
        if(!peer || w.partner || !in.serial || !in.matches(seen) || !w.spares(in.want)) return {};
        auto n=w;n.lock(peer,in.as(Op::Ready));
        if(!persist(n,save)) return {};
        status="Waiting for partner";in={};return w.pending;
    }
    Signal dismiss(Signal seen,bool incoming) {
        auto& current=incoming?in:out;
        if(!current.serial || !current.matches(seen)) return {};
        auto s=current.as(incoming?Op::Decline:Op::Cancel);
        current={};status="Trade cancelled";return s;
    }
    template<class Save> Signal receive(Signal s,Save save) {
        if(!peer || !s.valid()) return {};
        auto n=w;
        const auto match=[&](Op phase){return w.partner==peer && w.pending.op==phase && w.pending.matches(s);};
        switch(s.op) {
        case Op::Offer:
            if(match(Op::Ready)) return w.pending;
            if(in.matches(s)) return {};
            if(s.serial<=lastOffer || w.partner || out.serial || in.serial) return s.as(Op::Decline);
            lastOffer=s.serial;
            in=s;status="Trade offer received";break;
        case Op::Decline:
            if(out.matches(s)) {out={};status="Offer declined";}
            break;
        case Op::Cancel:
            if(in.matches(s)) {in={};status="Offer withdrawn";}
            if(match(Op::Ready)) {n.lock(0,{});if(persist(n,save)) status="Trade cancelled";}
            break;
        case Op::Ready:
            if(match(Op::Commit)) return w.pending;
            if(!out.matches(s) || w.partner || !w.spares(s.give)) return s.as(Op::Cancel);
            n.swap(s.give,s.want);n.lock(peer,s.as(Op::Commit));
            if(persist(n,save)) {out={};status="Confirming trade";return w.pending;}
            break;
        case Op::Commit:
            if(match(Op::Receipt)) return w.pending;
            if(!match(Op::Ready)) return {};
            n.swap(s.want,s.give);n.lock(peer,s.as(Op::Receipt));
            if(persist(n,save)) {status="Trade complete";return w.pending;}
            break;
        case Op::Receipt:
            if(match(Op::Commit)) {
                n.lock(0,{});
                if(!persist(n,save)) return {};
                status="Trade complete";
            }
            return s.as(Op::Finish);
        case Op::Finish:
            if(match(Op::Receipt)) {n.lock(0,{});if(persist(n,save)) status="Trade complete";}
            break;
        default:break;
        }
        return {};
    }
};
}
