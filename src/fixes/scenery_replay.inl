// Reuse only verified static submissions in a single World view.
namespace scene {
namespace {
using Command=render_ipc::SceneDrawCmd;
struct Record {
    Command input,output;
    uintptr_t caller,properties,lights;
    uint64_t frame;
    unsigned meshes,textures,verified;
    uintptr_t bindings[10]{};
    StreamWrites::Ticket streams{};

    bool matches(const Command& cmd,const ReplayProbe& probe) const {
        return verified && frame<g_stats.frame_index && g_stats.frame_index-frame<=120 &&
            cmd.object_id==input.object_id &&
            caller==probe.caller && properties==probe.properties && lights==probe.lights &&
            streams.current(skin::ResourceTag::writes) &&
            !memcmp(bindings,probe.bindings,sizeof(bindings)) &&
            meshes==mesh_generation && textures==texture_generation && output.target==staticColor.target &&
            cmd.map_mask==input.map_mask && cmd.texture_flags==input.texture_flags &&
            !memcmp(cmd.world,input.world,sizeof(cmd.world)) &&
            !memcmp(&cmd.surface,&input.surface,sizeof(cmd.surface)) && trackedScenery(output.mesh_hash);
    }
    void project(const Command& cmd,Command& destination) const {
        destination=output;
        destination.camera=cmd.camera;
        memcpy(destination.object_clip,cmd.object_clip,sizeof(cmd.object_clip));
    }
};
Record& recordFor(const Command& cmd) {
    // Neighbouring surfaces often collide in the old direct map. Keep the
    // search in one cache line and touch just one pair of command bodies.
    struct alignas(64) Set {
        uint32_t key[4]{};
        uint64_t used[4]{};
    };
    static Set directory[512]{};
    static Record slots[512][4]{};
    const auto index=((cmd.object_id>>2)*2654435761u)>>23;
    auto& set=directory[index];
    unsigned pick=0;
    for(unsigned i=0;i<4;++i) {
        if(set.key[i]==cmd.object_id) {pick=i;break;}
        if(set.used[i]<set.used[pick]) pick=i;
    }
    auto& entry=slots[index][pick];
    if(set.key[pick]!=cmd.object_id) {
        entry.verified=0;
        set.key[pick]=cmd.object_id;
    }
    set.used[pick]=g_stats.frame_index;
    return entry;
}
unsigned verifiedCount{},different{},skipped{};
SceneryGuard guard;
}
bool ReplayProbe::begin(const Command& cmd) {
    if (!writing || published || !worldGrounding || !staticColor.target || coop::splitPass ||
        !cmd.object_id || !cmd.camera.flags || g_recorded_draws>=render_ipc::kMaxDrawCommands ||
        coverage.active || pass_trace || checkStatic || staticColor.control ||
        guard.blocked(cmd.object_id,mesh_generation) ||
        (mask.frame==g_stats.frame_index && mask.draw==g_frame_draws && mask.mesh==cmd.object_id)) {
        before=UINT_MAX;
        return false;
    }
    before=g_recorded_draws;
    owned=staticColor.owned;
    draws=g_frame_draws;
#ifdef EM2DX_ALLY_TEST
    static const bool direct=GetFileAttributesW(L"qa-audit-scenery.flag")==INVALID_FILE_ATTRIBUTES;
#else
    constexpr bool direct=true;
#endif
    auto& saved=recordFor(cmd);
    // Stagger full reference submissions even after an unrelated mismatch.
    if (!direct || saved.verified<2 || !saved.matches(cmd,*this) ||
        (g_stats.frame_index+cmd.object_id/16)%64==0) return false;
    auto& dst=writing->draws[g_recorded_draws++];
    saved.project(cmd,dst);
    residency.touch(unsigned(dst.mesh_hash),g_stats.frame_index);
    saved.frame=g_stats.frame_index;
    ++staticColor.owned;
    ++g_frame_draws;
    g_frame_tris+=dst.index_count/3;
    ++timings.projected;
    ++skipped;
    return true;
}
void ReplayProbe::finish(const Command& cmd) {
    if (before==UINT_MAX) return;
    auto& saved=recordFor(cmd);
    // Emission scroll and sphere-map view rows come from live preshaders.
    // They can transfer color ownership but must refresh constants each draw.
    const bool valid=writing && !published && g_frame_draws==draws+1 &&
        g_recorded_draws==before+1 && staticColor.owned==owned+1 &&
        !requiresLiveConstants(staticColor.lastOwnedProgram) &&
        trackedScenery(writing->draws[before].mesh_hash);
    unsigned run=1;
    if (saved.matches(cmd,*this)) {
        Command candidate;
        saved.project(cmd,candidate);
        if (!valid || memcmp(&candidate,&writing->draws[before],sizeof(candidate))) {
            if (++different<=5) log_line("NI_REPLAY: mismatch mesh=%x valid=%d run=%u",cmd.object_id,int(valid),saved.verified);
            guard.reject(cmd.object_id,mesh_generation);
            saved.verified=0;
            return;
        } else {
            run=saved.verified+1;
            if (++verifiedCount%10000==0)
                log_line("NI_REPLAY: verified=%u different=%u skipped=%u",verifiedCount,different,skipped);
        }
    }
    if (valid) {
        saved={cmd,writing->draws[before],caller,properties,lights,g_stats.frame_index,mesh_generation,texture_generation,run};
        memcpy(saved.bindings,bindings,sizeof(bindings));
        // A successful owned draw has already passed trackedScenery().
        saved.streams=meshStreams[saved.output.mesh_hash-1];
    }
    else if (cmd.object_id==saved.input.object_id) saved.verified=0;
}
}
