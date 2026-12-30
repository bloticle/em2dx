#pragma once
#include <cstdint>

namespace em2dx::net {

// Steam Networking Sockets lane IDs for 2-player co-op.
enum class Lane : uint8_t {
    ReliableState = 0,   // Quest/BSQ events, Paint/Thinner deltas, NG+ & costume sync
    UnreliableMove = 1,  // Transform, velocity, anim state
    VoiceOpus = 2,       // Opus 16-48 kHz frames
    TextChat = 3,        // Reliable Unicode chat + quick pings
};

enum class PacketType : uint16_t {
    Hello = 1,           // Protocol version, mod manifest hash, NumPlaythroughs
    PlayerState = 2,
    PaintDelta = 3,
    CostumeSync = 4,     // String costume_id (missing remote falls back to default)
    CutsceneSync = 5,
    CutsceneSkipVote = 6,
    VoiceFrame = 7,
    ChatMessage = 8,
    PingWheel = 9,       // Paint / Thin / Shock / Come / Ready
};

struct alignas(4) PacketHeader {
    uint16_t type = 0;
    uint16_t payload_len = 0;
    uint32_t seq = 0;
    uint32_t tick = 0;
};

constexpr uint32_t kProtocolVersion = 35;
constexpr uint32_t kMaxPlayers = 2;

} // namespace em2dx::net
