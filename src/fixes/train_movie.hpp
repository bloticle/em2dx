#pragma once
#include "../ui/options_movie.hpp"

namespace em2dx::coop {
inline constexpr unsigned kShopSize=99857;
// UIGenericShop is shared with regular vendors. Only setupTrainStationLayout
// creates the dxt field and only the paired train screen sets the locks.
inline bool extendTrain(uint8_t* data,unsigned size) {
    if (!data || size!=kShopSize || ui::movieCrc(data,size)!=0x42eb366d) return false;
    ui::Bytes out;
    auto emit=[&](std::initializer_list<uint8_t> v){out.insert(out.end(),v);};
    auto copy=[&](unsigned a,unsigned b){out.insert(out.end(),data+a,data+b);};
    auto word=[&](size_t i,size_t n){out[i]=uint8_t(n);out[i+1]=uint8_t(n>>8);};
    auto root=[&](){emit({0x96,2,0,8,22,0x1c});}; // _level0
    auto ticket=[&](bool index,uint8_t number=0){
        root();
        if(index) emit({0x96,7,0,0,'d','x','t',0,4,1,0x50}); // id + 1
        else emit({0x96,10,0,0,'d','x','t',0,7,number,0,0,0});
        emit({0x4f});
    };
    auto intercept=[&](uint8_t flag,bool purchase=false){
        root();
        emit({0x96,5,0,0,'d','x',flag,0,0x4e,0x12,0x9d,2,0,0,0});
        auto begin=out.size();
        if (flag=='l') ticket(purchase,4); // fourth action is Back
        emit({0x96,1,0,3,0x3e});
        word(begin-2,out.size()-begin);
    };
    // Reclaim the debug-only _tracePageData body. Preserve the original
    // selection confirmation, cancel listener, callback ID and sounds.
    copy(74996,75499);
    auto start=out.size();
    intercept('g');
    copy(75499,75929);
    word(start-2,out.size()-start);
    copy(75929,75952);
    start=out.size();
    intercept('l',true);
    copy(75952,76014);
    word(start-2,out.size()-start);
    copy(76014,76225);
    start=out.size();
    copy(76225,76357);
    auto back=out.size();
    intercept('l');
    auto extra=out.size()-back;
    copy(76357,76467);
    for (unsigned branch:{76295u,76321u,76347u,76352u})
        word(start+branch-76225+3,extra+data[branch+3]+256u*data[branch+4]);
    word(start-2,out.size()-start);
    copy(76467,77065);
    start=out.size();
    ticket(false);
    word(start-2,out.size()-start+349);
    if (out.size()+8>77065-74680) return false;
    const auto left=77065-74680-out.size();
    // A discarded string occupies the unused trace space without moving
    // any other tag or changing the enclosing class guard.
    data[74678]=uint8_t(left);data[74679]=uint8_t(left>>8);
    data[74680]=0x96;data[74681]=uint8_t(left-4);data[74682]=uint8_t((left-4)>>8);
    data[74683]=0;
    std::memset(data+74684,' ',left-6);
    data[74680+left-2]=0;data[74680+left-1]=0x17;
    std::memcpy(data+74680+left,out.data(),out.size());
    return true;
}
}
