#include "net_session.hpp"
#include <algorithm>

namespace em2dx::net {

void NetSession::configure_host(uint32_t preferred_sync_hz, uint64_t mod_manifest_hash, int32_t num_playthroughs) {
    host_hz_ = std::clamp(preferred_sync_hz, 30u, 120u);
    agreed_sync_hz_ = host_hz_;
    host_mod_hash_ = mod_manifest_hash;
    host_playthroughs_ = num_playthroughs;
    reset_cutscene_votes();
}

HandshakeResult NetSession::accept_peer(const HelloPayload& peer) {
    if (peer.protocol_version != kProtocolVersion) {
        return HandshakeResult::ProtocolMismatch;
    }
    if (peer.mod_manifest_hash != host_mod_hash_) {
        return HandshakeResult::ModManifestMismatch;
    }
    // Shared tick avoids 240 Hz vs 60 Hz divergence in online co-op.
    uint32_t peer_hz = std::clamp(peer.preferred_sync_hz, 30u, 120u);
    agreed_sync_hz_ = std::min(host_hz_, peer_hz);
    return HandshakeResult::Accepted;
}

void NetSession::set_cutscene_skip_vote(uint32_t player_idx, bool vote) {
    if (player_idx < kMaxPlayers) {
        skip_votes_[player_idx] = vote;
    }
}

} // namespace em2dx::net
