#include "../src/core/chf_archive.hpp"
#include <array>

int main() {
    using namespace em2dx::chf;
    std::array<uint8_t,128> data{};
    const uint32_t header[]={0xd67a5f51,2,2,32};
    Entry index[]={{-5,64,32},{2,96,32}};
    const uint32_t magic[]={0x57e0e057,0x10c0c010};
    std::memcpy(data.data(),header,sizeof(header));
    std::memcpy(data.data()+64,magic,sizeof(magic));
    std::memcpy(data.data()+96,magic,sizeof(magic));
    Archive a;
    auto load=[&]() {
        std::memcpy(data.data()+32,index,sizeof(index));
        return a.open(data.data(),data.size(),index,2);
    };
    if (!load() || a.find(-5).offset!=64 || a.find(2).offset!=96 ||
        a.find(0).size || a.find(3).size || a.find(-6).size) return 1;
    for (size_t i=0;i<data.size();++i)
        if (a.open(data.data(),i,index,2) || a.find(2).size) return 2;
    index[1].hash=-5;
    if (a.open(data.data(),data.size(),index,2) || load()) return 3;
    index[1].hash=-6;
    if (load()) return 4;
    index[1]={2,96,UINT32_MAX};
    if (load()) return 5;
    index[1]={2,0xffffffe0,64};
    if (load()) return 6;
    index[1]={2,96,32};
    data[96]=0;
    if (load()) return 7;
    return 0;
}
