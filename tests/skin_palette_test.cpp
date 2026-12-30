// Win32 only. Independent x87 dot products, with the PC evaluator's two
// float transform boundaries and three separate translation stores.
#include "timing/skin_palette.hpp"
#include <array>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <random>
#include <chrono>

using namespace em2dx::palette;

static float dot(const float* a,const float* b,int stride) {
    float result;
    __asm {
        mov eax,a
        mov edx,b
        mov ecx,stride
        fld dword ptr [eax]
        fmul dword ptr [edx]
        add edx,ecx
        fld dword ptr [eax+4]
        fmul dword ptr [edx]
        faddp st(1),st(0)
        fld dword ptr [eax+8]
        fmul dword ptr [edx+ecx]
        faddp st(1),st(0)
        fstp result
    }
    return result;
}
static Transform reference(const Transform& a,const Transform& b) {
    Transform result{};
    for (int i=0;i<3;++i) {
        for (int j=0;j<3;++j) result.r[3*i+j]=dot(a.r+3*i,b.r+j,12);
        result.t[i]=dot(a.r+3*i,b.t,4)*a.scale+a.t[i];
    }
    result.scale=a.scale*b.scale;
    return result;
}
constexpr unsigned count=113;
alignas(16) static Transform source[count+1];
alignas(16) static Transform binds[count+1];
static const Transform* worlds[count];
alignas(16) static float expected[count*12+3],test[count*12+3];

__declspec(noinline) static void original(const Transform& root) {
    for (unsigned i=0;i<count;++i) {
        auto m=reference(reference(root,*worlds[i]),binds[i+1]);
        for (unsigned j=0;j<3;++j) {
            auto* row=expected+1+12*i+4*j;
            for (unsigned k=0;k<3;++k) row[k]=m.r[3*j+k]*m.scale;
            row[3]=m.t[j];
        }
    }
}

#define CHECK(x) do { if (!(x)) { printf("failure line %d %s\n",__LINE__,#x); return 1; } } while (0)

template<bool Wide> static int run() {
    unsigned short state;
    __asm fnstcw state
    state=(state&~0xf00)|(Wide?0x200:0);
    __asm fldcw state
    CHECK(precision()==(Wide?Precision::Double:Precision::Single));
    std::mt19937 rng(7547);
    auto generate=[&](Transform& m) {
        for (float& x:m.r) x=std::uniform_real_distribution<float>(-2.f,2.f)(rng);
        for (float& x:m.t) x=std::uniform_real_distribution<float>(-512.f,512.f)(rng);
        m.scale=std::uniform_real_distribution<float>(-4.f,4.f)(rng);
    };
    Transform root;
    for (unsigned i=0;i<count;++i) worlds[i]=&source[1+(i*51u)%count];
    test[0]=57.f;test[count*12+1]=-91.f;
    for (unsigned pose=0;pose<256;++pose) {
        generate(root);
        for (auto& s:source) generate(s);
        for (auto& b:binds) generate(b);
        if (pose==0) root={{1,0,0,0,1,0,0,0,1},{0,0,0},1};
        if (pose==1) root.scale=0;
        original(root);
        CHECK(compute<Wide>(&root,worlds,binds+1,test+1,count));
        for (unsigned k=1;k<=count*12;++k) if (memcmp(test+k,expected+k,4)) {
            printf("pose=%u k=%u got=%.9g expected=%.9g\n",pose,k,test[k],expected[k]);
            return 1;
        }
        CHECK(test[0]==57.f && test[count*12+1]==-91.f);
    }
    CHECK(separate(&root,worlds,binds+1,test+1,count));
    CHECK(!separate(&root,worlds,binds+1,root.r,count));
    CHECK(!separate(&root,worlds,binds+1,source[count].t,count));
    CHECK(!separate(&root,worlds,binds+1,binds[11].r,count));
    CHECK(!separate(&root,worlds,binds+1,test,1025));
    CHECK(!separate(&root,worlds,binds+1,test,0));
    CHECK(!separate(&root,worlds,nullptr,test,count));
    long long tick=0;
    auto clock=[&]{ return ++tick; };
    auto native=[&]{ original(root); };
    Audit audit;
    for (unsigned n=0;n<Audit::startup;++n) {
        CHECK(audit.sample());
        CHECK(compare(audit,precision(),&root,worlds,binds+1,expected+1,count,native,clock));
        CHECK(!audit.mismatch);
    }
    CHECK(audit.report() && audit.matrices==Audit::startup*count);
    for (unsigned n=1;n<2048;++n) CHECK(!audit.sample());
    CHECK(audit.sample());
    auto altered=[&]{ native(); expected[1]=9999; };
    CHECK(compare(audit,precision(),&root,worlds,binds+1,expected+1,count,altered,clock));
    CHECK(audit.mismatch && audit.report() && expected[1]==9999);
    const auto oldCsr=_mm_getcsr();
    _mm_setcsr(oldCsr|0x8040);
    CHECK(calculate(precision(),&root,worlds,binds+1,test+1,count));
    CHECK(_mm_getcsr()==(oldCsr|0x8040));
    _mm_setcsr(oldCsr);
    for (int i=0;i<12;++i) {
        test[i]=i%2?INFINITY:NAN;
        CHECK(!finiteMatrix(test));
        test[i]=1;
    }
    CHECK(finiteMatrix(test));
    source[42].scale=INFINITY;
    CHECK(!compute<Wide>(&root,worlds,binds+1,test+1,count));
    Audit bad{};
    CHECK(!compare(bad,precision(),&root,worlds,binds+1,expected+1,count,native,clock));
    CHECK(bad.samples==0);
    source[42].scale=1;
    const auto ns=[&](auto action) {
        std::array<double,7> runs{};
        for (auto& run:runs) {
            auto start=std::chrono::steady_clock::now();
            for (int k=0;k<512;++k) {
                action();
                root.t[0]+=.001f;
            }
            run=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/(count*512);
        }
        std::sort(runs.begin(),runs.end());
        return runs[3];
    };
    double base=ns([&] { original(root); });
    double simd=ns([&] {
        if (!separate(&root,worlds,binds+1,test+1,count) ||
            !compute<Wide>(&root,worlds,binds+1,test+1,count)) std::abort();
    });
    printf("PC=%d %u components matched, model %.2f ns/bone, SIMD %.2f ns/bone\n",
           Wide?53:24,count*12*256,base,simd);
    return 0;
}

int main() {
    unsigned short old;
    __asm fnstcw old
    const int rc=run<false>() || run<true>();
    unsigned short extended=(old&~0x300)|0x300;
    __asm fldcw extended
    CHECK(precision()==Precision::Native);
    __asm fldcw old
    return rc;
}
