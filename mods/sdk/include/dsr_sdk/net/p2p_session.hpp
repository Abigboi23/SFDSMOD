#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dsr::net {

enum class SessionRole {
    Idle = 0,
    Hosting,
    ClientConnecting,
    ClientConnected,
};

struct RoomSummary {
    std::string roomName;
    std::string hostName;
    std::string areaLabel;
    std::string endpointIp;
    std::uint16_t udpPort = 27050;
    std::uint8_t currentPlayers = 1;
    std::uint8_t maxPlayers = 16;
    bool passwordProtected = false;
    std::uint32_t pingMs = 0;
    std::uint64_t lastSeenMs = 0;
};

struct PeerEntry {
    std::uint8_t slotIndex = 0;
    std::uint64_t virtualSteamId = 0;
    std::string playerName;
    std::string endpointIp;
    std::uint16_t udpPort = 0;
    std::uint32_t pingMs = 0;
    std::uint64_t lastSeenMs = 0;
};

struct HostOptions {
    std::string roomName = "Lordran 16P Co-op/Arena";
    std::string hostName = "Host";
    std::string areaLabel = "Firelink / Custom";
    std::string password;
    std::uint16_t listenPort = 27050;
    std::uint16_t discoveryPort = 27051;
    std::uint8_t maxPlayers = 16;
    bool lanBroadcast = true;
};

struct PendingJoinTarget {
    bool active = false;
    std::string ip;
    std::uint16_t port = 27050;
    std::string playerName = "ChosenUndead";
    std::string password;
    std::string roomName;
};

struct QueuedP2pPacket {
    std::uint64_t senderVirtualId = 0;
    int channel = 0;
    std::vector<std::uint8_t> payload;
};

/// Generates a deterministic virtual SteamID64 for offline custom P2P slots.
std::uint64_t MakeVirtualSteamId(std::uint8_t slotIndex);
std::uint64_t HashPasswordFnv1a(const std::string& password);

/// Encodes and decodes discovery/join packets (exposed for unit tests).
std::vector<std::uint8_t> EncodeDiscoverReqPacket(std::uint64_t nonce);
bool DecodeDiscoverReqPacket(const std::uint8_t* data, std::size_t len, std::uint64_t& outNonce);

std::vector<std::uint8_t> EncodeDiscoverRespPacket(const RoomSummary& room, std::uint64_t nonce);
bool DecodeDiscoverRespPacket(
    const std::uint8_t* data,
    std::size_t len,
    RoomSummary& outRoom,
    std::uint64_t& outNonce);

/// Lightweight WinSock2 UDP discovery + P2P packet router for 16-player sessions.
/// Operates completely offline from FromSoftware's official servers.
class P2pSessionService {
public:
    static P2pSessionService& Instance();

    bool Start(std::uint16_t discoveryPort = 27051);
    void Stop();

    bool StartHosting(const HostOptions& options);
    bool ConnectDirect(
        const std::string& ip,
        std::uint16_t port,
        const std::string& playerName,
        const std::string& password);
    void LeaveSession();

    void RefreshDiscovery();
    bool QueryServer(const std::string& ip, std::uint16_t port);

    void SetPendingJoin(const PendingJoinTarget& target);
    PendingJoinTarget GetPendingJoin() const;
    void ClearPendingJoin();
    void TryExecutePendingJoin();

    // Custom P2P packet queue (used by SteamNetworking005 bridge)
    bool IsCustomP2pActive() const;
    std::uint64_t LocalVirtualSteamId() const;
    bool SendP2pPacket(
        std::uint64_t dstVirtualId,
        int channel,
        const void* data,
        std::uint32_t size);
    bool IsP2pPacketAvailable(std::uint32_t* outSize, int channel) const;
    bool ReadP2pPacket(
        void* outBuf,
        std::uint32_t bufCap,
        std::uint32_t* outSize,
        std::uint64_t* outSenderId,
        int channel);

    // Thread-safe snapshots for UI
    SessionRole Role() const;
    std::string StatusMessage() const;
    HostOptions CurrentHostOptions() const;
    std::vector<RoomSummary> DiscoveredRooms() const;
    std::vector<PeerEntry> ConnectedPeers() const;

private:
    P2pSessionService() = default;
    ~P2pSessionService();
};

} // namespace dsr::net
