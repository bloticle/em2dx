#pragma once
#include "pin_file.hpp"

namespace em2dx::pins {
// A single outstanding exchange per board. The offer and wallet move
// together under File's atomic replace, including acceptance and recovery.
struct Mailbox {
    Desk desk{};
    Mail mail{};
    bool busy() const {return desk.w.partner || mail.peer;}
    uint64_t partner() const {return desk.w.partner?desk.w.partner:mail.peer;}
    void load(Wallet w,Mail m) {
        *this={};desk.w=w;mail=m;desk.connect(partner());
        if(m.signal.op==Op::Offer) (m.incoming?desk.in:desk.out)=m.signal;
    }
    Signal repeat() const {return mail.incoming?Signal{}:mail.peer?mail.signal:desk.repeat();}
    template<class Save> Signal send(uint64_t id,unsigned give,unsigned want,Save save) {
        if(!id || id==desk.w.owner || (busy() && mail.signal.op!=Op::Cancel) || !desk.w.linked) return {};
        Desk next=desk;next.connect(id);
        auto packet=next.propose(give,want,[](const Wallet&){return true;});
        Mail m{id,packet};
        if(!packet.valid() || !save(next.w,m)) return {};
        mail=m;desk=next;return packet;
    }
    template<class Save> Signal answer(uint64_t id,Signal seen,bool accept,Save save) {
        if(!id || id!=mail.peer || mail.signal.op!=Op::Offer || !mail.signal.matches(seen)) return {};
        Desk next=desk;
        auto s=accept?next.accept(seen,[](const Wallet&){return true;}):next.dismiss(seen,mail.incoming!=0);
        Mail m=accept?Mail{}:Mail{id,s};
        if(!s.valid() || !save(next.w,m)) return {};
        desk=next;mail=m;return s;
    }
    template<class Save> Signal receive(uint64_t id,Signal s,Save save) {
        if(!id || id==desk.w.owner || !desk.w.linked || !s.valid()) return {};
        if(s.op==Op::Receipt && desk.w.partner!=id) return s.as(Op::Finish);
        // A withdrawn offer must not lock the board forever if a friend
        // never goes online. Late reservations always receive a cancellation.
        if(s.op==Op::Ready && (id!=partner() || mail.signal.op==Op::Cancel)) return s.as(Op::Cancel);
        if(busy() && partner()!=id && !(mail.signal.op==Op::Cancel && s.op==Op::Offer))
            return s.op==Op::Offer?s.as(Op::Decline):Signal{};
        Desk next=desk;next.connect(id);
        auto m=mail;
        auto persist=[&](const Wallet& w) {
            if(!save(w,m)) return false;
            desk=next;desk.w=w;mail=m;return true;
        };
        if(m.signal.op==Op::Cancel && s.op==Op::Offer) m={};
        if(m.signal.op==Op::Decline || m.signal.op==Op::Cancel) {
            if(s.op==Op::Finish && s.matches(m.signal)) {m={};persist(next.w);return {};}
            if(s.op==Op::Decline || s.op==Op::Cancel) return s.as(Op::Finish);
            return s.matches(m.signal)?m.signal:Signal{};
        }
        if(s.op==Op::Offer && !m.peer && !next.w.partner) {
            if(next.in.serial) return {};
            next.lastOffer=0;
            next.receive(s,[](const Wallet&){return true;});
            m={id,s,1,1};persist(next.w);return {};
        }
        if(s.op==Op::Offer && mail.incoming && s.matches(mail.signal)) return {};
        if(s.op==Op::Decline || s.op==Op::Cancel) {
            const bool decline=s.op==Op::Decline;
            if((decline?next.out:next.in).matches(s) ||
               (!decline && next.w.pending.op==Op::Ready && next.w.pending.matches(s))) {
                next.receive(s,[](const Wallet&){return true;});
                m={};m.notice=decline?3:0;
                if(!persist(next.w)) return {};
            }
            return s.as(Op::Finish);
        }
        auto reply=next.receive(s,[](const Wallet&){return true;});
        if(next.w.partner!=desk.w.partner || next.w.pending.op!=desk.w.pending.op) {
            m={};m.notice=next.w.trades!=desk.w.trades?2:mail.notice;
            if(!persist(next.w)) return {};
        }
        return reply;
    }
};
}
