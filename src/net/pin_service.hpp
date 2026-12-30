#pragma once
#include "pins.hpp"
#include <array>
#include <string>
#include <vector>
#include <sstream>
#include <cstdint>

namespace em2dx::pins::service {
using Counts=std::array<unsigned,6>;
using Id=uint64_t;
struct Offer {
    Id id{},peer{};
    bool sent{};
    std::string status,give,want;
    bool operator==(const Offer&) const = default;
};
struct Board {
    Id owner{},peer{};
    unsigned sharing{},credits{},trades{},bought{};
    Counts copies{},spares{},theirs{},price{},seconds{};
    std::vector<Offer> offers;
    std::vector<Id> invites;
    bool operator==(const Board&) const = default;
    bool parse(const std::string& payload,Id expected) {
        Board b;
        std::istringstream in(payload);
        std::string header;
        if(!(in>>header>>b.owner>>b.peer>>b.sharing>>b.credits>>b.trades>>b.bought) ||
           header!="Board" || b.owner!=expected || !expected || b.sharing>3) return false;
        for(auto p:{&b.copies,&b.spares,&b.theirs,&b.price,&b.seconds})
            for(auto& n:*p) if(!(in>>n)) return false;
        while(in>>std::ws && !in.eof()) {
            if(in.peek()=='I') {
                Id peer{};
                if(!(in>>header>>peer) || header!="Invite" || !peer || peer==expected || b.invites.size()>=128)
                    return false;
                b.invites.push_back(peer);
                continue;
            }
            Offer item;
            if(b.offers.size()>=36 || !(in>>item.id>>item.peer>>item.sent>>item.status>>item.give>>item.want)
               || !item.id || !item.peer || item.peer==expected || item.status.size()>12) return false;
            for(auto s:{&item.give,&item.want})
                if(s->size()!=6 || s->find_first_not_of("0123456789")!=std::string::npos) return false;
            b.offers.push_back(item);
        }
        *this=std::move(b);
        return true;
    }
};
struct Request {
    Id owner{};
    std::wstring origin;
    std::string command;
};
struct Response {
    Id owner{};
    std::string value;
};
// The game thread posts one job, the worker calls neither GFx nor Steam.
bool post(Request);
bool collect(Response&);
std::wstring endpoint();
}
