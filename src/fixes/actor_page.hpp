#pragma once
#include "actor_curves.hpp"
#include "../render64/asset_arena.hpp"

namespace em2dx::scene::curves {
// One writer per reserved actor mesh, updated only after the previous
// submission retires. The active counts may vary within the allocation.
class ActorPage {
    uint32_t id{},generation{},offset{},capacity{},sequence{},baseVertices{},baseIndices{};
public:
    bool publish(render_ipc::AssetArenaHandle& arena,uint32_t meshId,uint32_t epoch,
                 uint32_t sourceVertices,uint32_t sourceIndices,const Mesh& mesh) {
        using namespace render_ipc;
        auto* a=arena.get();
        if (!a || !meshId || meshId>kMaxMeshAssets || !sourceVertices || sourceVertices>65536 ||
            !sourceIndices || sourceIndices>393216 || sourceIndices%3 ||
            mesh.vertices.size()<sourceVertices || mesh.vertices.size()>sourceVertices+sourceIndices ||
            mesh.indices.size()<sourceIndices || mesh.indices.size()>4*sourceIndices || mesh.indices.size()%3)
            return false;
        auto& e=a->meshes[meshId-1];
        if (id && epoch==generation) {
            if (sourceVertices!=baseVertices || sourceIndices!=baseIndices ||
                meshId!=id || e.mesh_id!=id || e.vb_data_offset!=offset || e.update_seq!=sequence ||
                e.ready!=2 || uint64_t(offset)+capacity>a->data_write_cursor) return false;
        } else {
            if (e.ready) return false;
            // At most one new vertex per directed edge, four triangles per face.
            uint32_t bytes=uint32_t((sourceVertices+sourceIndices)*sizeof(Vertex)+16+16*sourceIndices);
            if (!arena.alloc_slice(bytes,offset)) return false;
            baseVertices=sourceVertices;baseIndices=sourceIndices;
            id=meshId;generation=epoch;capacity=bytes;sequence=0;
        }
        uint32_t vb=uint32_t(mesh.vertices.size()*sizeof(Vertex));
        uint32_t ib=uint32_t(mesh.indices.size()*sizeof(uint32_t));
        uint32_t split=(vb+15u)&~15u;
        if (split+ib>capacity || uint64_t(offset)+capacity>kAssetDataBytes) return false;
        InterlockedExchange(reinterpret_cast<volatile LONG*>(&e.ready),1);
        memcpy(a->data+offset,mesh.vertices.data(),vb);
        memcpy(a->data+offset+split,mesh.indices.data(),ib);
        e.mesh_id=id;e.vb_stride=sizeof(Vertex);e.vb_bytes=vb;e.ib_bytes=ib;
        e.ib_is_32bit=1;e.pos_offset=0;e.nrm_offset=12;e.uv_offset=24;e.pos_type=2;
        e.vb_data_offset=offset;e.ib_data_offset=offset+split;
        e.flags=5; // dynamic vertex and index streams
        e.update_seq=++sequence;
        InterlockedExchange(reinterpret_cast<volatile LONG*>(&e.ready),2);
        return true;
    }
};
}
