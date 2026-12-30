#pragma once
#include "net_protocol.hpp"
#include <cstdint>
#include <string>

namespace em2dx::net {

struct HelloPayload {
    uint32_t protocol_version = kProtocolVersion;
    uint32_t preferred_sync_hz = 60;
    int32_t num_playthroughs = 0;
    uint64_t mod_manifest_hash = 0;
};

enum class HandshakeResult : uint8_t {
    Accepted = 0,
    ProtocolMismatch = 1,
    ModManifestMismatch = 2,
};

// 2-player Steam Networking Sockets co-op session policy.
class NetSession {
public:
    void configure_host(uint32_t preferred_sync_hz, uint64_t mod_manifest_hash, int32_t num_playthroughs);
    HandshakeResult accept_peer(const HelloPayload& peer);

    uint32_t agreed_sync_hz() const { return agreed_sync_hz_; }
    int32_t host_playthroughs() const { return host_playthroughs_; }

    void set_cutscene_skip_vote(uint32_t player_idx, bool vote);
    bool should_skip_cutscene() const { return skip_votes_[0] && skip_votes_[1]; }
    void reset_cutscene_votes() { skip_votes_[0] = skip_votes_[1] = false; }

private:
    uint32_t host_hz_ = 60;
    uint32_t agreed_sync_hz_ = 60;
    uint64_t host_mod_hash_ = 0;
    int32_t host_playthroughs_ = 0;
    bool skip_votes_[2]{false, false};
};

} // namespace em2dx::net
