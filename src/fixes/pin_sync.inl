// Included inside trader. All Steam and engine calls stay on the main thread.
inline void syncBoard(const std::wstring& origin,uint64_t now,bool shop,bool loaded) {
    namespace svc=pt::service;
    auto& ui=pt::menu;
    auto& t=ui.trade;
    static uint64_t owner{},pollAt{},lastTarget{},friendsAt{};
    static bool fetching{},ticketPending{},wasShop{},wasActive{};
    static unsigned failures{};
    auto& ticket=svc::Ticket::instance();
    std::unique_lock lock(ui.mutex);
    ui.hosted=true;ui.visible=shop;
    if(!shop) ui.active=false;
    if((shop && !wasShop) || (ui.active && !wasActive)) pollAt=0;
    wasActive=ui.active;
    wasShop=shop;
    if(!owner && !loaded) return;
    if(now>=checkAt || !t.queued.empty()) {
        auto id=pt::account();checkAt=now+3000;
        if(id!=owner) {
            owner=id;desk={};t={};ticket.cancel();ui.names.clear();ui.dirty=true;
            friendsAt=pollAt=0;failures=0;
            collection::mask=0;
        }
    }
    svc::Response reply;
    if(svc::collect(reply)) {
        fetching=false;
        if(ticketPending) {ticket.cancel();ticketPending=false;}
        if(reply.owner==owner && owner) {
            ui.dirty=true;
            if(reply.value.starts_with("Board ") && t.board.parse(reply.value,owner)) {
                bool reconnect=!t.online;
                t.online=true;t.signedOut=false;
                if(reconnect) t.message.clear();
                auto& b=t.board;
                desk.w.owner=owner;desk.w.linked=1;desk.w.trades=b.trades;
                for(unsigned i=0;i<6;i++) desk.w.copies[i]=b.copies[i];
                desk.in={};desk.peer=0;
                for(auto& offer:b.offers) if(!offer.sent && offer.status=="open") {
                    desk.in.serial=offer.id;desk.peer=offer.peer;break;
                }
                if(reconnect && !t.target && desk.in.serial) t.go(svc::Trader::Mail);
                syncAt=0;
                // Limit idle requests on the shared service. Mutations, opening
                // the counter and changing the selected friend still refresh immediately.
                failures=0;
                pollAt=b.peer!=t.target ? 0 :
                    now+(ui.active ? 20000 : 300000+owner%30000);
            } else {
                t.result(reply.value.starts_with("Board ")?"Error Offline":reply.value);
                if((reply.value.starts_with("Error ") && reply.value!="Error SignIn") ||
                   reply.value.starts_with("Board ")) {
                    failures=std::min(failures+1,6u);
                    pollAt=now+(10000u<<(failures-1))+owner%2000;
                } else pollAt=0;
            }
        }
    }
    if(!owner) {t.message="Connect to Steam to trade";return;}
    if(loaded && !collection::records[0].table) collection::publish(desk.w);
    if(shop && now>=friendsAt) {
        auto friends=net::friendsList(false);
        ui.names.clear();
        for(auto& entry:friends) {
            pt::Friend f{entry.id};
            strcpy_s(f.name,entry.caption);
            ui.names.push_back(f);
        }
        // Names can be truncated by the retail font. Keep the Steam ID as
        // the selection key and disambiguate identical captions.
        for(unsigned i=0;i<friends.size();i++) {
            if((i && !_stricmp(friends[i-1].caption,friends[i].caption)) ||
               (i+1<friends.size() && !_stricmp(friends[i+1].caption,friends[i].caption)))
                sprintf_s(ui.names[i].name,"%.6s %04u",friends[i].caption,unsigned(friends[i].id%10000));
        }
        friendsAt=now+15000;ui.dirty=true;
    }
    if(t.target!=lastTarget) {lastTarget=t.target;pollAt=0;}
    if(!fetching && (!t.queued.empty() || now>=pollAt)) {
        std::string cmd=t.queued;
        if(!cmd.empty() && (!shop || !ui.active)) {
            t.queued.clear();t.busy=false;ui.dirty=true;return;
        }
        if(!cmd.empty() && cmd!="withdraw "+std::to_string(t.viewed.id) && !cmd.starts_with("decline ") &&
           !cmd.starts_with("unshare ") && !cmd.starts_with("buy ") &&
           !net::PinChannel::friends(t.target)) {
            t.queued.clear();t.busy=false;t.message="Select a Steam friend";ui.dirty=true;return;
        }
        if(cmd.empty() && t.signedOut) {
            auto hex=ticket.take(now);
            if(hex.empty()) {pollAt=now+250;return;}
            cmd="ticket "+hex;
        }
        if(cmd.empty()) cmd="board "+std::to_string(t.target);
        if(svc::post({owner,origin,cmd})) {
            ticketPending=cmd.starts_with("ticket ");
            fetching=true;t.queued.clear();
        }
    }
    auto bought=t.board.bought;
    lock.unlock();
    if(shop && !ui.active) {
        const auto& g=players::game();
        auto globals=g.get<Object>(0x1418260);
        struct It {unsigned a,b;Object node;unsigned c;} it{};
        using Lookup=It*(__thiscall*)(Object,It*,const char*);
        if(globals) reinterpret_cast<Lookup>(g.at(0xa0c0e0))(globals,&it,"MSN_OnlineCheck");
        short state=desk.in.serial?2:1;
        if(it.node) memcpy(it.node+4,&state,2);
    }
    if(loaded && desk.w.linked && now>=syncAt && players::manager() &&
       !players::read(players::manager()).switching && notifyHud(false,0,true) && !puddle::wiping()) {
        collection::publish(desk.w);
        syncAt=now+(applyOne(desk.w,bought)?500:2600);
    }
}
