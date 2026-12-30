#include "../src/net/backup_poll.hpp"
#include <cstdio>
#include <fstream>
using namespace em2dx::net::backup;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#x);return 1;} } while(0)
#include "checkpoint_sample.hpp"
int wmain(int argc,wchar_t** argv) {
    auto tmp=fs::temp_directory_path()/(L"em2-coop-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    CHECK(fs::create_directory(tmp));
    auto remote=tmp/L"remote";
    CHECK(fs::create_directory(remote));
    for (auto name:names) {
        if (argc==3 && std::wstring_view(argv[1])!=L"--sample") fs::copy_file(fs::path(argv[1])/name,remote/name);
        else std::ofstream(remote/name)<<"sample";
    }
    auto save=sample("Spawn");
    using em2dx::net::checkpoint::identity;
    CHECK(identity(save) && identity(save)==identity(sample("SPAWN",11)));
    CHECK(identity(sample("")) && identity(save)!=identity(sample("door")));
    for (size_t i=0;i<save.size();i++) CHECK(!identity(std::string_view(save).substr(0,i)));
    for (size_t i:{24u,28u,32u,34u}) {
        auto broken=save;broken[i]=char(255);CHECK(!identity(broken));
    }
    if (argc!=3 || std::wstring_view(argv[1])==L"--sample") std::ofstream(remote/L"SAVEGAME",std::ios::binary)<<save;
    const auto profile=tmp/L"profile",game=tmp/L"game";
    auto writeSave=[&](const std::string& bytes) {
        std::ofstream(remote/L"SAVEGAME",std::ios::binary)<<bytes;
    };
    if (argc!=3) {
        Copies c;
        BackgroundPoll worker;
        Copies::Status status{};
        c.begin(remote,profile,556,game);
        CHECK(worker.start(c) && worker.pending() && !worker.start(c));
        CHECK(worker.collect(c,status,true) && status==Copies::Pending && !c.identity);
        CHECK(worker.start(c));
        auto deadline=GetTickCount64()+5000;
        while (!worker.collect(c,status) && GetTickCount64()<deadline) Sleep(1);
        CHECK(!worker.pending() && status==Copies::Saved && c.identity==identity(save));
        CHECK(!worker.collect(c,status));
        writeSave(sample("changed"));
        CHECK(worker.start(c) && worker.collect(c,status,true));
        CHECK(status==Copies::Pending && !c.identity && !c.stableSource);
        writeSave(save);
        CHECK(c.poll()==Copies::Unchanged && c.identity==identity(save));
        CHECK(fs::remove(profile/L"556"/L"before-session.em2bak") && fs::remove(profile/L"556"));
        c.begin(remote,profile,555,game);
        CHECK(c.poll()==Copies::Pending && !c.identity && !c.stableSource);
        CHECK(Opening::decide(c,Copies::Pending,1500)==Opening::Wait);
        auto later=sample("other");
        writeSave(later);
        CHECK(c.poll()==Copies::Pending && !c.stableSource && !c.identity);
        CHECK(Opening::decide(c,Copies::Pending,8000)==Opening::Unstable);
        CHECK(c.poll()==Copies::Saved && c.identity==identity(later));
        CHECK(Opening::decide(c,Copies::Saved,600)==Opening::Ready);
        auto first=profile/L"555"/L"before-session.em2bak";
        Bytes initial,actual;
        CHECK(read(first,initial));
        std::ofstream(first,std::ios::binary)<<"damaged";
        CHECK(c.poll()==Copies::Pending && !c.identity);
        CHECK(c.poll()==Copies::Saved && read(first,actual) && initial==actual);
        CHECK(fs::remove(first));
        CHECK(c.poll()==Copies::Pending && !c.identity);
        CHECK(c.poll()==Copies::Saved && read(first,actual) && initial==actual);
        CHECK(c.poll()==Copies::Unchanged && c.identity==identity(later));
        writeSave(later.substr(0,20));
        CHECK(c.poll()==Copies::Error && !c.identity && !c.stableSource);
        CHECK(Opening::decide(c,Copies::Error,9000)==Opening::Unstable);
        CHECK(fs::remove(remote/L"SAVEGAME"));
        CHECK(c.poll()==Copies::Missing && !c.identity);
        CHECK(Opening::decide(c,Copies::Missing,9000)==Opening::Unstable);
        Copies blank;
        blank.begin(remote,profile,555,game);
        CHECK(blank.poll()==Copies::Missing);
        CHECK(Opening::decide(blank,Copies::Missing,900)==Opening::Wait);
        CHECK(Opening::decide(blank,Copies::Missing,1200)==Opening::Ready);
        writeSave("");
        CHECK(blank.poll()==Copies::Missing && Opening::decide(blank,Copies::Missing,1500)==Opening::Wait);
        writeSave(save);
        std::ofstream(remote/L"QUESTS",std::ios::trunc);
        CHECK(c.poll()==Copies::Missing && !c.identity && !c.stableSource);
        CHECK(c.poll()==Copies::Missing && !c.identity && c.stableSource==identity(save));
        CHECK(Opening::decide(c,Copies::Missing,1200)==Opening::Ready);
        std::ofstream(remote/L"QUESTS")<<"sample";
        // Deny rename over the initial archive. A second capture must
        // preserve it and publish the stable sample on the other volume.
        auto lock=CreateFileW(first.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
                              OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        CHECK(lock!=INVALID_HANDLE_VALUE);
        c.begin(remote,profile,555,game);
        CHECK(c.poll()==Copies::Pending && c.poll()==Copies::Saved && c.fallback());
        CHECK(CloseHandle(lock) && read(first,actual) && actual==initial);
        auto alt=game/L"555",fallback=alt/L"before-session.em2bak";
        Bytes second;
        CHECK(read(fallback,second) && initial!=second);
        CHECK(c.poll()==Copies::Unchanged && c.identity==identity(save));
        CHECK(std::distance(fs::directory_iterator(first.parent_path()),fs::directory_iterator{})==1);
        CHECK(fs::remove(first) && fs::remove(first.parent_path()) && fs::remove(profile));
        for (int i=0;i<9;++i) {
            writeSave(sample("room"+std::to_string(i)));
            CHECK(c.poll()==Copies::Pending && c.poll()==Copies::Saved && c.fallback());
        }
        CHECK(read(fallback,actual) && actual==second);
        for (unsigned i=0;i<5;i++) CHECK(fs::remove(alt/(L"checkpoint-"+std::to_wstring(i)+L".em2bak")));
        CHECK(fs::remove(fallback) && fs::remove(alt) && fs::remove(game));
        // Fail directory creation at startup and later during rotation.
        std::ofstream(profile)<<"unavailable";
        std::ofstream(game)<<"unavailable";
        c.begin(remote,profile,555,game);
        CHECK(c.poll()==Copies::Pending && c.poll()==Copies::Error && !c.identity && c.stableSource);
        CHECK(fs::remove(profile));
        CHECK(c.poll()==Copies::Saved && !c.fallback() && c.identity);
        CHECK(read(first,initial));
        CHECK(fs::remove(game));
        auto slot=first.parent_path()/L"checkpoint-0.em2bak";
        for (unsigned i=0;i<5;i++)
            CHECK(fs::create_directory(first.parent_path()/(L"checkpoint-"+std::to_wstring(i)+L".em2bak")));
        writeSave(save);
        CHECK(c.poll()==Copies::Pending && c.poll()==Copies::Saved && c.fallback());
        CHECK(read(first,actual) && actual==initial);
        for (unsigned i=0;i<5;i++)
            CHECK(fs::remove(first.parent_path()/(L"checkpoint-"+std::to_wstring(i)+L".em2bak")));
        CHECK(fs::remove(first) && fs::remove(first.parent_path()) && fs::remove(profile));
        CHECK(fs::remove(alt/slot.filename()) && fs::remove(alt) && fs::remove(game));
        puts("Changing, missing and truncated saves, lost and damaged copies, locked replace, storage recovery and fallback rotation passed");
    }
    Copies c;
    c.begin(remote,tmp,123);
    CHECK(c.poll()==Copies::Pending && c.poll()==Copies::Saved && c.poll()==Copies::Unchanged);
    auto dir=tmp/L"123",start=dir/L"before-session.em2bak";
    Bytes original,verify;
    CHECK(c.identity && read(start,original));
    printf("checkpoint=%llx\n",c.identity);
    std::ofstream(remote/L"SAVEGAME",std::ios::binary)<<save.substr(0,save.size()-1);
    CHECK(c.poll()==Copies::Error && c.poll()==Copies::Error);
    CHECK(read(start,verify) && verify==original);
    if (argc==3) fs::copy_file(start,argv[2]);
    for (int i=0;i<12;i++) {
        std::ofstream(remote/L"SAVEGAME",std::ios::binary)<<sample(std::to_string(i));
        CHECK(c.poll()==Copies::Pending);
        std::ofstream(remote/L"QUESTS")<<i;
        CHECK(c.poll()==Copies::Pending && c.poll()==Copies::Saved);
    }
    CHECK(std::distance(fs::directory_iterator(dir),fs::directory_iterator{})==6);
    CHECK(read(start,verify) && original==verify);
    std::ofstream(remote/L"QUESTS",std::ios::trunc);
    CHECK(c.poll()==Copies::Missing);
    CHECK(read(start,verify) && original==verify);
    for (auto name:names) fs::remove(remote/name);
    for (unsigned i=0;i<5;i++) CHECK(fs::remove(dir/(L"checkpoint-"+std::to_wstring(i)+L".em2bak")));
    CHECK(fs::remove(start) && fs::remove(remote) && fs::remove(dir) && fs::remove(tmp));
}
