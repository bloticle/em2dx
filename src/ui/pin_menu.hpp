#pragma once
#include "../net/pins.hpp"
#include "trade_board.hpp"
#include <atomic>
#include <mutex>
#include <cstdio>
#include <vector>
namespace em2dx::pins {
enum Command : unsigned { Send=1, Accept, Decline, Withdraw, Notify };
inline constexpr char steamNote[]="EM2DX - I offered a pin trade. Visit Becca while we are both online.";
struct Action {
    unsigned cmd{},give{},want{};
    uint64_t owner{},peer{};
    Signal seen{};
};
struct Friend {uint64_t id{};char name[40]{};};
struct Display {
    std::mutex mutex;
    service::Trader trade;
    bool hosted{};
    Desk desk{};
    Action queue{};
    std::atomic<bool> visible{},active{};
    const char* error{};
    std::vector<Friend> names;
    uint64_t target{},owner{};
    unsigned give=6,want=6,confirm{};
    Signal shown{};
    bool dirty=true;
    bool notified{};
    const char* chatResult{};
    char title[64]{},recipient[60]{},detail[128]{};
    void reset() {give=want=6;confirm=0;shown={};}
    // PinShop assigns slot IDs in the order the native enumerator pushes.
    const char* interact(unsigned key) {
        if(hosted) {
            if(key==30) return "1";
            if(key==13 || key>=68) return nullptr;
            if(key>=11) return trade.text[key].c_str();
            if(key==7 && !dirty) return nullptr;
            if(key==10) trade.opened();
            else if(key!=7) trade.input(key,names);
            trade.render(names);
            dirty=false;
            return trade.text[10].c_str();
        }
        if(key>=13) return nullptr;
        if(key==7 && !dirty) return nullptr;
        if(key==11) return recipient;
        if(key==12) return detail;
        dirty=false;
        const auto& w=desk.w;
        if(key==10 || owner!=w.owner) {reset();owner=w.owner;target=0;key=10;}
        auto offer=desk.in.serial?desk.in:desk.out;
        if(offer.serial || w.partner) target=desk.peer;
        unsigned i=0;
        while(i<names.size() && names[i].id!=target) ++i;
        if(!names.empty() && !offer.serial && !w.partner) {
            if(i==names.size()) i=0;
            if(key==8 || key==9) {
                reset();
                i=(i+(key==8?unsigned(names.size()-1):1))%unsigned(names.size());
            }
            target=names[i].id;
        }
        strcpy_s(title,"Pin Trader");
        strcpy_s(recipient,i<names.size()?names[i].name:target?"Steam friend":"No Steam friends");
        bool click=key<6;
        if(error || !w.linked) strcpy_s(detail,error?error:"Sign in to Steam");
        else if(queue.cmd) strcpy_s(detail,"Saving offer...");
        else if(w.partner) strcpy_s(detail,"Confirming trade...");
        else if(offer.serial) {
            bool incoming=desk.in.serial!=0;
            if(!shown.matches(offer)) {confirm=0;shown=offer;click=false;}
            unsigned from=incoming?offer.want:offer.give,to=incoming?offer.give:offer.want;
            unsigned choice=incoming?(key==to?Accept:key==from?Decline:0u):key==from?Withdraw:0u;
            if(!incoming && key==to && !notified) choice=Notify;
            if(click && choice && choice==confirm && (choice!=Accept || w.spares(from))) {
                queue={choice,from,to,owner,target,shown};reset();
                strcpy_s(detail,"Saving offer...");
            } else {
                if(click) confirm=choice;
                strcpy_s(title,incoming?"Trade offer":"Offer queued");
                if(confirm==Accept && !w.spares(from)) strcpy_s(detail,"No spare pin to trade.");
                else if(confirm==Notify) {
                    strcpy_s(title,"Send Steam chat?");
                    sprintf_s(detail,"\"%s\"\rSelect again to send.",steamNote);
                }
                else if(confirm==Accept) sprintf_s(detail,"Give %s for %s? Select again.",catalog[from].label,catalog[to].label);
                else if(confirm) sprintf_s(detail,"Select again to %s.",confirm==Decline?"decline":"withdraw");
                else if(incoming) sprintf_s(detail,"Accept: %s   /   Decline: %s",catalog[to].label,catalog[from].label);
                else if(chatResult) sprintf_s(detail,"%s / Select %s to withdraw",chatResult,catalog[from].label);
                else if(notified) sprintf_s(detail,"Steam notified / Select %s to withdraw",catalog[from].label);
                else sprintf_s(detail,"%s: Notify via Steam   /   %s: Withdraw",catalog[to].label,catalog[from].label);
            }
        } else if(!target) strcpy_s(detail,"Add a friend on Steam to trade.");
        else {
            if(shown.serial) {reset();click=false;}
            bool unavailable=false;
            if(click) {
                if(give>=6) {
                    if(w.spares(key)) give=key;
                    else unavailable=true;
                } else if(key==give) reset();
                else if(want!=key) want=key;
                else {
                    queue={Send,give,want,owner,target,{}};reset();
                    strcpy_s(detail,"Saving offer...");
                    return title;
                }
            }
            if(give>=6) {
                unsigned first=0;
                while(first<6 && !w.spares(first)) ++first;
                strcpy_s(title,"Offer a pin");
                if(first>=6) strcpy_s(detail,"No spare pins to trade.");
                else sprintf_s(detail,"%s%s  x%u   /   Select to offer",unavailable?"No spare. Try ":"",catalog[first].label,w.spares(first));
            } else if(want>=6) {
                strcpy_s(title,"Choose a pin");
                sprintf_s(detail,"Offering %s   /   Select a pin to request",catalog[give].label);
            } else {
                strcpy_s(title,"Send offer?");
                sprintf_s(detail,"%s for %s   /   Select again to send",catalog[give].label,catalog[want].label);
            }
        }
        return title;
    }
};
inline Display menu;
}
