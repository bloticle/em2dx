#include "../src/fixes/native_pipeline_cache.hpp"
#include <cstdio>

using namespace em2dx::scene::native_pso;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main() {
    wchar_t temp[MAX_PATH]{},dir[MAX_PATH]{},cachePath[MAX_PATH]{};
    CHECK(GetTempPathW(MAX_PATH,temp));
    CHECK(GetTempFileNameW(temp,L"pso",0,dir));
    CHECK(DeleteFileW(dir) && CreateDirectoryW(dir,nullptr));
    unsigned slot=99;
    bool writer{};
    HANDLE primary=openCache(dir,slot,writer);
    CHECK(primary!=INVALID_HANDLE_VALUE && slot==0 && writer);
    HANDLE map=CreateFileMappingW(primary,nullptr,PAGE_READWRITE,0,4096,nullptr);
    CHECK(map);
    auto view=MapViewOfFile(map,FILE_MAP_WRITE,0,0,4096);
    CHECK(view);
    Store first;
    first.open(view,4096);
    CHECK(first.put(77,"first",6));
    HANDLE reader=openCache(dir,slot,writer);
    CHECK(reader!=INVALID_HANDLE_VALUE && slot==0 && !writer);
    HANDLE readMap=CreateFileMappingW(reader,nullptr,PAGE_READONLY,0,4096,nullptr);
    CHECK(readMap);
    auto snapshot=MapViewOfFile(readMap,FILE_MAP_READ,0,0,4096);
    CHECK(snapshot);
    Store second;
    second.open(snapshot,4096,false);
    CHECK(second.get(77).CachedBlobSizeInBytes==6 && !second.put(78,"next",5));
    CHECK(first.put(78,"next",5) && !second.get(78).CachedBlobSizeInBytes);
    CHECK(UnmapViewOfFile(snapshot) && CloseHandle(readMap) && CloseHandle(reader));
    CHECK(UnmapViewOfFile(view) && CloseHandle(map) && CloseHandle(primary));
    CHECK(swprintf_s(cachePath,L"%s\\warm-v2.bin",dir)>0);
    primary=CreateFileW(cachePath,GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
    CHECK(primary!=INVALID_HANDLE_VALUE);
    auto alternate=openCache(dir,slot,writer);
    CHECK(alternate!=INVALID_HANDLE_VALUE && slot==1 && writer);
    CHECK(CloseHandle(primary) && CloseHandle(alternate));
    CHECK(DeleteFileW(cachePath));
    CHECK(swprintf_s(cachePath,L"%s\\warm-v2-alt.bin",dir)>0 && DeleteFileW(cachePath));
    CHECK(RemoveDirectoryW(dir));

    Desc d{};
    D3D12_INPUT_ELEMENT_DESC attributes[]={{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12}};
    d.InputLayout={attributes,2};
    unsigned code[]={0x11223344,0x55667788};
    d.PS={code,sizeof(code)};
    d.VS={code+1,sizeof(unsigned)};
    d.pRootSignature=reinterpret_cast<ID3D12RootSignature*>(uintptr_t(42));
    auto k=key(d);
    CHECK(k);
    std::vector<unsigned char> encoded;
    CHECK(Recipe::encode(d,123,encoded));
    for (size_t i=sizeof(Desc);i<offsetof(Recipe,root);++i) CHECK(encoded[i]==0);
    d.pRootSignature=nullptr;
    std::vector<unsigned char> repeat;
    CHECK(Recipe::encode(d,123,repeat) && repeat==encoded);
    Desc decoded;
    D3D12_INPUT_ELEMENT_DESC input[32];
    CHECK(Recipe::decode(encoded.data(),encoded.size(),decoded,input));
    CHECK(!decoded.pRootSignature && key(decoded)==k);
    CHECK(!strcmp(input[1].SemanticName,"NORMAL") && input[1].SemanticName!=attributes[1].SemanticName);
    CHECK(decoded.PS.pShaderBytecode!=code);
    ++code[0];
    CHECK(key(d)!=k && key(decoded)==k);
    --code[0];
    d.RasterizerState.CullMode=D3D12_CULL_MODE_BACK;
    CHECK(key(d)!=k);
    d.StreamOutput.NumEntries=1;
    CHECK(!key(d));
    for (size_t i=0;i<encoded.size();++i)
        CHECK(!Recipe::decode(encoded.data(),i,decoded,input));
    alignas(16) unsigned char file[4096]{};
    Store store;
    store.open(file,sizeof(file));
    CHECK(store.put(k,encoded.data(),encoded.size()));
    CHECK(store.put(k+4096,encoded.data(),encoded.size()));
    CHECK(!store.put(k,nullptr,9999));
    Store again;
    again.open(file,sizeof(file));
    auto hit=again.get(k);
    CHECK(hit.CachedBlobSizeInBytes==encoded.size());
    CHECK(again.get(k+4096).CachedBlobSizeInBytes==encoded.size());
    CHECK(!again.get(k+1).pCachedBlob);
    auto address=static_cast<const unsigned char*>(hit.pCachedBlob);
    auto end=address-file+encoded.size();
    again.open(file,end-1);
    CHECK(!again.get(k).pCachedBlob);
    file[end-1]^=1;
    again.open(file,sizeof(file));
    CHECK(!again.get(k).pCachedBlob);
    CHECK(again.put(k,encoded.data(),encoded.size()));
    again.open(file,sizeof(file));
    CHECK(again.get(k).pCachedBlob && !again.get(k+4096).pCachedBlob);
    return 0;
}
