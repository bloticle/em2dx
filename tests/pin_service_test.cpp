#include "../src/ui/trade_board.hpp"
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <chrono>
using namespace em2dx::pins::service;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"Pin service check failed: %s at line %d\n",#x,__LINE__);return 1;}}while(0)

static std::string run(Id who,std::string cmd,std::wstring origin) {
    if(!post({who,origin,cmd})) return "busy";
    Response result;
    for(int i=0;i<1000;i++) {
        if(collect(result)) return result.owner==who?result.value:"account changed";
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return "timeout";
}
int main(int argc,char** argv) {
    struct Friend {Id id;const char* name;};
    std::vector<Friend> names={{2,"Louie"}};
    Trader ui;
    ui.online=true;ui.board.owner=1;ui.board.peer=2;ui.board.sharing=3;
    ui.board.spares={2,1,0,0,0,0};ui.board.theirs={0,0,1,0,0,0};
    ui.input(0,names);
    ui.input(0,names);
    CHECK(ui.page==Trader::Mine);
    for(auto k:{0,0,1,9,2,9}) ui.input(k,names);
    ui.render(names);
    CHECK(ui.page==Trader::Review && ui.queued.empty());
    CHECK(ui.text[38]=="x2" && ui.text[39]=="x1" && ui.text[58]=="x1");
    ui.input(0,names);
    CHECK(ui.queued=="offer 2 210000 001000");
    ui.input(0,names);
    CHECK(ui.busy && ui.queued=="offer 2 210000 001000");
    ui.result("Sent");
    ui.board.offers={{11,2,false,"open","100000","000001"}};
    ui.input(0,names);ui.input(0,names);
    CHECK(ui.page==Trader::Confirm);
    ui.input(1,names);CHECK(ui.page==Trader::Incoming);
    ui.input(0,names);ui.input(0,names);
    CHECK(ui.queued=="accept 11");
    CHECK(!ui.board.parse("Board 1 2 3",1));
    Trader event;event.online=true;event.board.price[1]=1;
    event.input(9,names);event.input(1,names);event.render(names);
    CHECK(event.page==Trader::Purchase && event.text[18]=="1 credit" && event.text[39]=="x1");
    event.input(0,names);CHECK(event.queued=="buy 1");
    if(argc==1) return 0;
    CHECK(argc==2 && std::getenv("EM2DX_PIN_TEST") && std::atoi(argv[1])>0);
    std::wstring origin=L"http://127.0.0.1:"+std::to_wstring(std::atoi(argv[1]));
    constexpr Id a=76561197960265730,b=a+1;
    auto call=[&](Id who,std::string cmd){return run(who,cmd,origin);};
    CHECK(call(a,"board 0")=="Error SignIn");
    CHECK(call(a,"ticket aabb")=="SignedIn");
    CHECK(call(b,"ticket aabb")=="Error WrongAccount");
    CHECK(call(b,"ticket ccdd")=="SignedIn");
    CHECK(call(a,"share "+std::to_string(b))=="Waiting");
    Board invitations;
    CHECK(invitations.parse(call(b,"board 0"),b));
    CHECK(invitations.invites.size()==1 && invitations.invites[0]==a);
    CHECK(call(b,"share "+std::to_string(a))=="Linked");
    CHECK(call(a,"buy 0")=="Error Offline");
    CHECK(call(a,"board 0")=="Purchased"); // journal replays the same request ID
    CHECK(call(a,"buy 0")=="Purchased");
    for(int i=0;i<2;i++) CHECK(call(b,"buy 1")=="Purchased");
    Board board;
    CHECK(board.parse(call(a,"board "+std::to_string(b)),a));
    CHECK(board.theirs[1]==1 && board.spares[0]==1 && board.credits==4);
    CHECK(call(a,"offer "+std::to_string(b)+" 100000 010000")=="Sent");
    CHECK(board.parse(call(b,"board 0"),b));
    CHECK(board.offers.size()==1 && !board.offers[0].sent && board.offers[0].give=="010000");
    CHECK(call(b,"accept 1")=="Traded");
    CHECK(board.parse(call(a,"board 0"),a));
    CHECK(board.copies[0]==1 && board.copies[1]==1 && board.trades==1);
    std::puts("Two isolated clients: sign-in, wrong account, privacy, purchase, offer and acceptance passed");
}
