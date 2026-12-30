#pragma once
#include "../net/pin_service.hpp"
#include <algorithm>

namespace em2dx::pins::service {
// Six tiles, in original pin ID order. The movie retains mouse hit areas,
// ItemMatrix focus, controller legends and rollover sounds.
struct Trader {
    enum Page { Friends, Event, Mail, Connect, Mine, Theirs, Review, Purchase, Incoming, Confirm };
    Board board;
    Id target{};
    Page page=Friends,previous=Friends;
    Offer viewed{};
    std::string give="000000",take="000000",question,confirm,queued,message;
    std::array<std::string,80> text;
    unsigned cursor{},offset{},buyPin{};
    bool online{},busy{},signedOut{},fresh=true;
    static std::string number(Id value){return std::to_string(value);}
    static std::string price(unsigned n){return number(n)+(n==1?" credit":" credits");}
    bool editing() const {return page==Mine || page==Theirs || page==Review;}
    void go(Page next) {
        page=next;offset=cursor=0;fresh=true;message.clear();
    }
    void ask(std::string action,std::string cmd) {
        previous=page;question=action;confirm=cmd;go(Confirm);
    }
    void reset() {
        viewed={};target=0;give=take="000000";confirm.clear();
        go(Friends);
    }
    void opened() {
        reset();
        if(std::any_of(board.offers.begin(),board.offers.end(),[](const Offer& o){
            return !o.sent && o.status=="open";
        })) go(Mail);
    }
    void submit(const std::string& s) {queued=s;busy=true;message.clear();}
    // Each row references the same six library thumbnails as the grid.
    // Centre the selected designs, spreading them evenly in the tray.
    void tray(const std::string& items,unsigned base) {
        int count=0;
        for(auto n:items) count+=n!='0';
        auto space=count>3?42:64;
        int x=801-(count-1)*space/2;
        for(unsigned i=0;i<6;i++) if(items[i]!='0') {
            text[base+i]=number(x);
            text[base+6+i]="x"+std::string(1,items[i]);
            text[base+12+i]=number(count>3?29:41);
            x+=space;
        }
    }
    void result(const std::string& s) {
        busy=false;
        if(s=="SignedIn") {signedOut=false;message.clear();return;}
        if(s=="Error SignIn") {signedOut=true;online=false;return;}
        if(s=="Error NoKey" || s=="Error Denied" || s=="Error WrongAccount") {
            online=false;signedOut=true;message="Steam verification unavailable";return;
        }
        if(s.starts_with("Error ")) {
            if(page==Confirm) go(previous);
            if(s=="Error Offline" || s=="Error Storage") online=false;
            message=s=="Error Funds"?"Not enough credits":s=="Error Short"?"A spare is no longer available":
                s=="Error Closed"?"This sale has ended":s=="Error Stale"?"This offer is closed":
                s=="Error Private"?"Both friends must share first":s=="Error Storage"?"Check your local inventory file":
                s=="Error Offline"?"Reconnecting...":"Please try again";
            return;
        }
        reset();
        if(s=="Purchased") go(Event);
        else if(s=="Sent" || s=="Countered" || s=="Traded" || s=="Declined" || s=="Withdrawn") go(Mail);
        message=s=="Waiting"?"Ask your friend to share with you":s=="Sent"?"Offer sent":s=="Linked"?"Trade enabled":s;
    }
    template<class Names> void input(unsigned key,const Names& names) {
        if(busy) return;
        bool item=key<6,arrow=key==8 || key==9;
        if(!online) return;
        if(arrow) {
            fresh=true;cursor=0;
            if(editing()) go(Page(Mine+(page-Mine+(key==9?1:2))%3));
            else if(page<=Mail) {
                unsigned count=page==Friends?unsigned(names.size()):page==Mail?unsigned(board.offers.size()):0;
                if(key==9 && offset+6<count) {offset+=6;return;}
                if(key==8 && offset) {offset-=6;return;}
                go(Page((page+(key==9?1:2))%3));
                if(key==8) {
                    count=page==Friends?unsigned(names.size()):page==Mail?unsigned(board.offers.size()):0;
                    if(count) offset=(count-1)/6*6;
                }
            } else if(page==Confirm) go(previous);
            else if(page==Purchase) go(Event);
            else if(page==Incoming) {reset();go(Mail);}
            else reset();
            return;
        }
        if(!item) return;
        message.clear();
        if(page==Friends && offset+key<names.size()) {
            target=names[offset+key].id;give=take="000000";viewed={};go(Connect);
        } else if(page==Connect && key==2) reset();
        else if(page==Connect && target==board.peer) {
            if(key==0 && board.sharing==3) go(Mine);
            else if(key==0 && board.sharing==1) message="Your friend can respond at the Pin Trader";
            else if(key==0 && !(board.sharing&1)) ask("Share spare pins?","share "+number(target));
            else if(key==1 && board.sharing&1) ask("Stop sharing?","unshare "+number(target));
        } else if(page==Event) {
            if(board.price[key]) {buyPin=key;go(Purchase);}
            else message="Unavailable for purchase";
        } else if(page==Purchase) {
            if(key==0 && board.price[buyPin]) submit("buy "+number(buyPin));
            else if(key==1) go(Event);
        } else if(page==Mail && key+offset<board.offers.size()) {
            viewed=board.offers[offset+key];target=viewed.peer;
            give=viewed.give;take=viewed.want;go(Incoming);
        } else if(page==Incoming) {
            if(key==2) {reset();go(Mail);return;}
            if(viewed.status!="open") return;
            auto id=number(viewed.id);
            if(key==0 && viewed.sent) ask("Withdraw offer?","withdraw "+id);
            if(!viewed.sent && key==0) ask("Accept trade?","accept "+id);
            if(!viewed.sent && key==1) ask("Decline offer?","decline "+id);
            if(!viewed.sent && key==3 && target==board.peer && board.sharing==3) go(Mine);
        } else if(page==Mine || page==Theirs) {
            if(target!=board.peer || board.sharing!=3) {message="Waiting for inventory";return;}
            auto& selected=page==Mine?give:take;
            auto& other=page==Mine?take:give;
            auto count=std::min(9u,(page==Mine?board.spares:board.theirs)[key]);
            if(!count) {message="No spare copies";return;}
            if(other[key]!='0') {message="Remove this pin from the other side first";return;}
            auto n=unsigned(selected[key]-'0');
            selected[key]=char('0'+(n>=count?0:n+1));
        } else if(page==Review) {
            if(key==0) {
                if(give=="000000" || take=="000000") {message="Choose pins on both sides";return;}
                if(!target || board.peer!=target || board.sharing!=3) {message="Waiting for inventory";return;}
                submit((viewed.id?"counter "+number(viewed.id):"offer "+number(target))+" "+give+" "+take);
            } else if(key==1) go(Mine);
            else if(key==2) reset();
        } else if(page==Confirm) {
            if(key==0) submit(confirm);
            else if(key==1) go(previous);
        }
    }
    template<class Names> void render(const Names& names) {
        text={};
        if(fresh) {text[28]="home";fresh=false;}
        for(unsigned base:{32u,50u}) for(unsigned i=0;i<6;i++) {
            text[base+i]="-500";text[base+12+i]="0";
        }
        auto name=[&](Id id)->std::string {
            for(auto& f:names) if(f.id==id) return f.name;
            return "Player "+number(id%10000);
        };
        auto& title=text[10];auto& filter=text[11];auto& hint=text[12];
        auto& heading=text[16];auto& top=text[17];auto& lower=text[18];auto& bottom=text[19];
        auto label=[&](unsigned i)->std::string& {return text[20+i];};
        title="Pin Trader";
        if(signedOut) {
            filter="Steam";hint="Checking your Steam session...";
        } else if(!online) {
            filter="Pin Board";hint="Connecting...";
        } else if(page==Friends || page==Mail) {
            bool friends=page==Friends;
            filter=friends?"Steam Friends":"Trade Offers";
            unsigned count=unsigned(friends?names.size():board.offers.size());
            if(count && offset>=count) offset=(count-1)/6*6;
            if(count>6) filter+="  "+number(1+offset/6)+"/"+number((count+5)/6);
            for(unsigned i=0;i<6 && offset+i<count;i++) label(i)=friends?names[i+offset].name:name(board.offers[i+offset].peer);
            auto invited=[&](Id who) {
                return std::find(board.invites.begin(),board.invites.end(),who)!=board.invites.end();
            };
            if(friends) for(unsigned i=0;i<6 && offset+i<count;++i)
                if(invited(names[i+offset].id)) label(i)="* "+label(i);
            heading=friends?"Trade with":"Offer";
            if(cursor+offset<count) {
                top=label(cursor);
                if(friends) {
                    lower="My pins";bottom=number(board.credits)+" event credits";hint="Select a friend to trade";
                    if(invited(names[offset+cursor].id)) {
                        lower="Invitation";bottom="Share to trade";hint="This friend wants to trade with you";
                    }
                }
                else {
                    auto& o=board.offers[offset+cursor];
                    lower=o.sent?"Sent":"Received";bottom=o.status;
                    hint="Select to review this offer";
                }
            } else top=count?"Select a name":friends?"No Steam friends":"No offers yet";
        } else if(page==Event) {
            filter="Event Pins";heading="Credits";top=number(board.credits);
            lower=catalog[cursor].label;
            bottom="Owned   "+number(board.copies[cursor])+"\r";
            bottom+=board.price[cursor]?price(board.price[cursor]):board.seconds[cursor]?"Coming soon":"Trade only";
            if(board.seconds[cursor]) bottom+="\r"+std::string(board.price[cursor]?"Ends in ":"Starts in ")+number((board.seconds[cursor]+3599)/3600)+"h";
            hint="Choose a pin to inspect";
            for(unsigned i=0;i<6;i++) label(i)=board.price[i]?number(board.price[i])+" cr.":"-";
        } else if(page==Purchase) {
            filter="Buy this pin?";heading=catalog[buyPin].label;
            lower=board.price[buyPin]?price(board.price[buyPin]):"Sale ended";
            bottom="Owned   "+number(board.copies[buyPin]);
            std::string selected(6,'0');selected[buyPin]='1';tray(selected,32);
            if(board.price[buyPin]) label(0)="Buy";
            label(1)="Cancel";hint="Added directly to your Pin Collection";
        } else if(page==Connect) {
            filter=name(target);heading="Spare pins";label(2)="Back";
            if(target!=board.peer) {top="Loading...";hint="Checking shared inventory";}
            else {
                if(board.sharing==3) {label(0)="Trade";top="Ready to trade";}
                else if(board.sharing==1) {label(0)="Waiting";top="Waiting for friend";}
                else {label(0)="Share";top=board.sharing==2?"Invited to trade":"Share spares to trade";}
                if(board.sharing&1) label(1)="Unshare";
                hint="Both friends must agree to share their spares";
            }
        } else if(page==Confirm && previous==Connect) {
            title=name(target);filter=question;label(0)="Yes";label(1)="No";
            heading="Spare pins";top=confirm.starts_with("unshare")?"Stop sharing":"Share duplicates";
            hint=confirm.starts_with("unshare")?"Open offers with this friend will close":"Your last copy always stays with you";
        } else {
            title=name(target);
            heading="You give";lower="You get";
            if(give=="000000") top="Choose your pins";
            if(take=="000000") bottom="Choose their pins";
            tray(give,32);tray(take,50);
            if(page==Confirm) {
                filter=question;label(0)="Yes";label(1)="No";
                hint="Check both sides before confirming";
            } else if(page==Review) {
                filter="Review trade";label(0)=viewed.id?"Counter":"Send";label(1)="Edit";label(2)="Cancel";
                hint="Check both sides before sending";
            } else if(page==Incoming) {
                filter=viewed.status=="open"?"Trade offer":viewed.status;
                if(viewed.status=="open") {
                    label(0)=viewed.sent?"Withdraw":"Accept";
                    if(!viewed.sent) {label(1)="Decline";label(3)="Counter";}
                }
                label(2)="Back";
            } else {
                filter=page==Mine?"My pins":"Their pins";
                auto& selected=page==Mine?give:take;
                for(unsigned i=0;i<6;++i) {
                    auto n=(page==Mine?board.spares:board.theirs)[i];
                    label(i)=std::string(1,selected[i])+" / "+number(n);
                }

            }
        }
        text[26]=online && (page==Event || page==Mine || page==Theirs)?"pins":"list";
        text[27]=text[26]=="pins"?catalog[cursor].label:label(cursor);
        if(text[26]=="list" && !label(cursor).empty()) label(cursor)="> "+label(cursor);
        if(text[26]=="pins" && page!=Event) {
            const auto& qty=page==Mine?board.spares:board.theirs;
            hint=number(qty[cursor])+(qty[cursor]==1?" spare":" spares")+"   /   Select quantity   /   Next: "+(page==Mine?"Their pins":"Review");
        }
        if(!message.empty()) hint=message;
        if(busy) hint="Saving...";
    }
};
}
