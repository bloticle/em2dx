#pragma once
#include <cstdint>
#include <vector>
#include <cstring>

namespace em2dx::coop {
// Called only after extendHud checks the complete converted movie CRC.
// Keep original bindings, visibility tests, MakeConversationSelection,
// close callbacks and timeline. Use space occupied by ActionTrace calls.
inline bool extendChoices(uint8_t* movie) {
    std::vector<uint8_t> code;
    auto copy=[&](unsigned a,unsigned b){code.insert(code.end(),movie+a,movie+b);};
    auto emit=[&](std::initializer_list<uint8_t> v){code.insert(code.end(),v);};
    auto word=[&](size_t pos,size_t value){
        code[pos]=uint8_t(value);code[pos+1]=uint8_t(value>>8);
    };
    auto put=[&](uint8_t answer) {
        // this.dx = answer. -1 closed, 0 waiting, 1 A, 2 B.
        uint8_t hi=answer==255?255:0;
        emit({0x96,11,0,4,1,0,'d','x',0,7,answer,hi,hi,hi,0x4f});
    };
    auto pad=[&](unsigned size){
        if (code.size()>size) return false;
        if (code.size()==size) return true;
        auto rest=unsigned(size-code.size());
        if (rest<5) return false;
        // Push and discard unused values, keeping all tag boundaries.
        auto n=(rest-3)/2;
        emit({0x96,uint8_t(rest-3-n),0});
        if (rest%2==0) emit({5,0}); else emit({3});
        code.insert(code.end(),n-1,3);
        code.insert(code.end(),n,0x17);
        return code.size()==size;
    };
    auto gate=[&](uint8_t answer) {
        emit({0x96,7,0,4,1,0,'d','x','l',0,0x4e,0x12,0x9d,2,0,20,0});
        put(answer);
        emit({0x96,1,0,3,0x3e}); // return undefined, leaving the question open
    };
    // _handleA, after DefineFunction2
    copy(111819,111847); // this._type != CONVO_CHOICE
    emit({0x9d,2,0,0,0});
    const auto message=code.size();
    gate(1);
    copy(111872,111926);
    emit({0x99,2,0,0,0});
    const auto end=code.size();
    word(message-2,end-message);
    copy(111931,111983); // regular skippable message
    word(end-2,code.size()-end);
    const auto aSize=code.size();
    copy(111983,112002); // SetMember and _handleB declaration
    const auto bStart=code.size();
    gate(2);
    copy(112022,112076);
    if (!pad(112076-111719)) return false;
    word(bStart-2,code.size()-bStart);
    auto handlers=code;
    code.clear();
    put(0);
    if (!pad(20)) return false;
    auto init=code;
    code.clear();
    // Compress the five zero-argument counts from doubles to integers.
    // Keep the original cleanup and the superclass call in order.
    put(255);
    for (unsigned offset:{112191u,112215u,112239u,112263u,112303u}) {
        if (offset==112303) copy(112287,112303);
        emit({0x96,9,0,7,0,0,0,0});
        copy(offset+12,offset==112303?112321:offset+24);
    }
    if (!pad(112321-112191)) return false;
    // Non-choice messages must never inherit a lock from a timed-out prompt.
    std::vector<uint8_t> cleanup;
    cleanup.swap(code);
    emit({0x96,9,0,4,1,0,'d','x','l',0,5,0,0x4f});
    if (!pad(20)) return false;
    std::memcpy(movie+110873,code.data(),code.size());
    code.swap(cleanup);
    std::memcpy(movie+111030,init.data(),init.size());
    movie[111717]=uint8_t(aSize);movie[111718]=uint8_t(aSize>>8);
    std::memcpy(movie+111719,handlers.data(),handlers.size());
    std::memcpy(movie+112191,code.data(),code.size());
    return true;
}
}
