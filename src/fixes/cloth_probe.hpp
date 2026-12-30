#pragma once
#include "cloth_pose.hpp"
#include <cstdio>

// On request, record a short local sequence of paired uploads and the
// actual packed color draw. No GPU reads, simulation edits or retained VBs.
namespace em2dx::skin {
class ClothProbe {
    using Point=ClothPose::Point;
    FILE* file{};
    unsigned elapsed{}, flags{};
    Point raw[ClothPose::count]{}, depth[ClothPose::count]{};
public:
    bool active() const {return file!=nullptr;}
    void close() {
        if (file) fclose(file);
        file=nullptr;
    }
    void advance(bool arm) {
        if (file && ++elapsed>=240) close();
        if (!file && arm) {
            elapsed=0;
            fopen_s(&file,"em2dx-flex.bin","wb");
        }
        flags=0;
    }
    void record(const void* input,const Point* adjusted,bool z) {
        if (flags&4) return;
        if (z) memcpy(depth,adjusted,sizeof(depth));
        if (!flags) memcpy(raw,input,sizeof(raw));
        else if (memcmp(raw,input,sizeof(raw))) flags|=8;
        flags|=z?1:2;
    }
    template<class Command>
    void emit(const Command& cmd,const void* data) {
        static_assert(sizeof(Command)==1152 && sizeof(Point)==12);
        if (!(flags&3) || (flags&4)) return;
        auto* vb=static_cast<const unsigned char*>(data);
        if (flags&1) for (unsigned i=0;i<ClothPose::count;++i)
            if (memcmp(&depth[i],vb+56*i,12)) {flags|=16;break;}
        unsigned header[]={0x31584C46,elapsed,flags,ClothPose::count};
        if (fwrite(header,sizeof(header),1,file)!=1 || fwrite(&cmd,sizeof(cmd),1,file)!=1 ||
            fwrite(raw,sizeof(raw),1,file)!=1 || fwrite(vb,56,ClothPose::count,file)!=ClothPose::count)
            close();
        flags|=4;
    }
};
}
