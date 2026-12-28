#include "dsr_sdk/net/p2p_session.hpp"

#include "dsr_sdk/log.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace dsr::net {

namespace {

constexpr std::array<std::uint8_t, 6> kMagic = {'D', 'S', 'R', '1', '6', 'P'};
constexpr std::uint8_t kProtocolVersion = 1;

enum class MsgType : std::uint8_t {
    DiscoverReq = 1,
    DiscoverResp = 2,
    JoinReq = 3,
    JoinAck = 4,
    JoinReject = 5,
    Heartbeat = 6,
    Leave = 7,
    GameP2P = 8,
};

std::uint64_t NowMs() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void WriteU16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}

void WriteU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFF));
    }
}

void WriteU64(std::vector<std::uint8_t>& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFF));
    }
}

void WriteFixedStr(std::vector<std::uint8_t>& out, const std::string& s, std::size_t fixedLen) {
    const std::size_t copyLen = std::min(s.size(), fixedLen > 0 ? fixedLen - 1 : 0);
    const std::size_t start = out.size();
    out.resize(start + fixedLen, 0);
    if (copyLen > 0) {
        std::memcpy(out.data() + start, s.data(), copyLen);
    }
}

bool ReadU16(const std::uint8_t* data, std::size_t len, std::size_t& off, std::uint16_t& v) {
    if (off + 2 > len) return false;
    v = static_cast<std::uint16_t>(data[off]) | (static_cast<std::uint16_t>(data[off + 1]) << 8);
    off += 2;
    return true;
}

bool ReadU32(const std::uint8_t* data, std::size_t len, std::size_t& off, std::uint32_t& v) {
    if (off + 4 > len) return false;
    v = 0;
    for (int i = 0; i < 4; ++i) {
        v |= static_cast<std::uint32_t>(data[off + i]) << (i * 8);
    }
    off += 4;
    return true;
}

bool ReadU64(const std::uint8_t* data, std::size_t len, std::size_t& off, std::uint64_t& v) {
    if (off + 8 > len) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= static_cast<std::uint64_t>(data[off + i]) << (i * 8);
    }
    off += 8;
    return true;
}

bool ReadFixedStr(const std::uint8_t* data, std::size_t len, std::size_t& off, std::size_t fixedLen, std::string& out) {
    if (off + fixedLen > len) return false;
    const char* ptr = reinterpret_cast<const char*>(data + off);
    const std::size_t actualLen = strnlen(ptr, fixedLen);
    out.assign(ptr, actualLen);
    off += fixedLen;
    return true;
}

bool CheckHeader(const std::uint8_t* data, std::size_t len, MsgType expected) {
    if (data == nullptr || len < kMagic.size() + 2) return false;
    if (std::memcmp(data, kMagic.data(), kMagic.size()) != 0) return false;
    if (data[kMagic.size()] != kProtocolVersion) return false;
    return data[kMagic.size() + 1] == static_cast<std::uint8_t>(expected);
}

void AppendHeader(std::vector<std::uint8_t>& out, MsgType type) {
    out.insert(out.end(), kMagic.begin(), kMagic.end());
    out.push_back(kProtocolVersion);
    out.push_back(static_cast<std::uint8_t>(type));
}

struct InternalPeer {
    PeerEntry info;
    sockaddr_in addr{};
};

struct State {
    std::mutex mutex;
    bool serviceRunning = false;
    bool wsaInitialized = false;
    SOCKET clientSock = INVALID_SOCKET;
    SOCKET hostSock = INVALID_SOCKET;
    SOCKET discSock = INVALID_SOCKET;
    std::uint16_t discoveryPort = 27051;

    SessionRole role = SessionRole::Idle;
    std::string status = "Offline / Idle";
    HostOptions hostOpts{};
    std::uint8_t localSlotIndex = 0;
    std::uint64_t localVirtualId = 0;
    std::uint64_t hostVirtualId = 0;
    sockaddr_in hostEndpoint{};
    std::uint64_t lastPingSentMs = 0;

    PendingJoinTarget pendingJoin{};
    std::vector<RoomSummary> rooms;
    std::vector<InternalPeer> peers;
    std::deque<QueuedP2pPacket> incomingPackets;

    std::atomic<bool> stopWorker{false};
    std::thread workerThread;
};

State g_net;

void CloseSocketSafe(SOCKET& s) {
    if (s != INVALID_SOCKET) {
        closesocket(s);
        s = INVALID_SOCKET;
    }
}

SOCKET CreateUdpSocket(std::uint16_t bindPort, bool allowBroadcast, bool reuseAddr) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        return INVALID_SOCKET;
    }

    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);

    if (allowBroadcast) {
        BOOL yes = TRUE;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));
    }
    if (reuseAddr) {
        BOOL yes = TRUE;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(bindPort);

    if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

std::string IpToString(const sockaddr_in& addr) {
    char buf[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, const_cast<in_addr*>(&addr.sin_addr), buf, sizeof(buf));
    return std::string(buf);
}

bool ParseIpv4(const std::string& ip, std::uint16_t port, sockaddr_in& out) {
    std::memset(&out, 0, sizeof(out));
    out.sin_family = AF_INET;
    out.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &out.sin_addr) == 1) {
        return true;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(ip.c_str(), nullptr, &hints, &res) == 0 && res != nullptr) {
        const auto* sin = reinterpret_cast<const sockaddr_in*>(res->ai_addr);
        out.sin_addr = sin->sin_addr;
        freeaddrinfo(res);
        return true;
    }
    return false;
}

void SendRaw(SOCKET sock, const sockaddr_in& dst, const std::vector<std::uint8_t>& pkt) {
    if (sock == INVALID_SOCKET || pkt.empty()) return;
    sendto(
        sock,
        reinterpret_cast<const char*>(pkt.data()),
        static_cast<int>(pkt.size()),
        0,
        reinterpret_cast<const sockaddr*>(&dst),
        sizeof(dst));
}

void HandlePacketLocked(SOCKET recvSock, const sockaddr_in& src, const std::uint8_t* buf, std::size_t len) {
    if (len < kMagic.size() + 2 || std::memcmp(buf, kMagic.data(), kMagic.size()) != 0 ||
        buf[kMagic.size()] != kProtocolVersion) {
        return;
    }
    const auto type = static_cast<MsgType>(buf[kMagic.size() + 1]);
    const std::uint64_t now = NowMs();

    switch (type) {
        case MsgType::DiscoverReq: {
            if (g_net.role != SessionRole::Hosting) break;
            if (!g_net.hostOpts.lanBroadcast && recvSock == g_net.discSock) break;
            std::uint64_t nonce = 0;
            if (!DecodeDiscoverReqPacket(buf, len, nonce)) break;

            RoomSummary summary;
            summary.roomName = g_net.hostOpts.roomName;
            summary.hostName = g_net.hostOpts.hostName;
            summary.areaLabel = g_net.hostOpts.areaLabel;
            summary.udpPort = g_net.hostOpts.listenPort;
            summary.currentPlayers = static_cast<std::uint8_t>(std::min<std::size_t>(255, 1 + g_net.peers.size()));
            summary.maxPlayers = g_net.hostOpts.maxPlayers;
            summary.passwordProtected = !g_net.hostOpts.password.empty();

            const auto resp = EncodeDiscoverRespPacket(summary, nonce);
            SendRaw(g_net.hostSock != INVALID_SOCKET ? g_net.hostSock : recvSock, src, resp);
            break;
        }
        case MsgType::DiscoverResp: {
            RoomSummary room;
            std::uint64_t nonce = 0;
            if (!DecodeDiscoverRespPacket(buf, len, room, nonce)) break;
            room.endpointIp = IpToString(src);
            if (room.udpPort == 0) {
                room.udpPort = ntohs(src.sin_port);
            }
            room.pingMs = (nonce > 0 && now >= nonce) ? static_cast<std::uint32_t>(now - nonce) : 0;
            room.lastSeenMs = now;

            auto it = std::find_if(g_net.rooms.begin(), g_net.rooms.end(), [&](const RoomSummary& r) {
                return r.endpointIp == room.endpointIp && r.udpPort == room.udpPort;
            });
            if (it != g_net.rooms.end()) {
                *it = room;
            } else {
                g_net.rooms.push_back(room);
            }
            break;
        }
        case MsgType::JoinReq: {
            if (g_net.role != SessionRole::Hosting) break;
            std::size_t off = kMagic.size() + 2;
            std::string playerName;
            std::uint64_t passHash = 0;
            if (!ReadFixedStr(buf, len, off, 32, playerName) ||
                !ReadU64(buf, len, off, passHash)) {
                break;
            }

            if (!g_net.hostOpts.password.empty() &&
                passHash != HashPasswordFnv1a(g_net.hostOpts.password)) {
                std::vector<std::uint8_t> rej;
                AppendHeader(rej, MsgType::JoinReject);
                WriteFixedStr(rej, "Incorrect server password", 64);
                SendRaw(g_net.hostSock, src, rej);
                break;
            }

            const std::string srcIp = IpToString(src);
            const std::uint16_t srcPort = ntohs(src.sin_port);
            auto existing = std::find_if(g_net.peers.begin(), g_net.peers.end(), [&](const InternalPeer& p) {
                return p.info.endpointIp == srcIp && p.info.udpPort == srcPort;
            });

            std::uint8_t assignedSlot = 0;
            if (existing != g_net.peers.end()) {
                existing->info.lastSeenMs = now;
                assignedSlot = existing->info.slotIndex;
            } else {
                if (1 + g_net.peers.size() >= g_net.hostOpts.maxPlayers) {
                    std::vector<std::uint8_t> rej;
                    AppendHeader(rej, MsgType::JoinReject);
                    WriteFixedStr(rej, "Session is full", 64);
                    SendRaw(g_net.hostSock, src, rej);
                    break;
                }
                for (std::uint8_t s = 1; s < g_net.hostOpts.maxPlayers; ++s) {
                    const bool used = std::any_of(g_net.peers.begin(), g_net.peers.end(),
                        [s](const InternalPeer& p) { return p.info.slotIndex == s; });
                    if (!used) {
                        assignedSlot = s;
                        break;
                    }
                }
                if (assignedSlot == 0) break;

                InternalPeer np;
                np.addr = src;
                np.info.slotIndex = assignedSlot;
                np.info.virtualSteamId = MakeVirtualSteamId(assignedSlot);
                np.info.playerName = playerName.empty() ? ("Guest" + std::to_string(assignedSlot)) : playerName;
                np.info.endpointIp = srcIp;
                np.info.udpPort = srcPort;
                np.info.lastSeenMs = now;
                g_net.peers.push_back(np);
                DSR_LOG_INFO("p2p", "Accepted peer '%s' (%s:%u) into slot %u (vID=0x%llx)",
                    np.info.playerName.c_str(), srcIp.c_str(), srcPort, assignedSlot,
                    static_cast<unsigned long long>(np.info.virtualSteamId));
            }

            std::vector<std::uint8_t> ack;
            AppendHeader(ack, MsgType::JoinAck);
            ack.push_back(assignedSlot);
            WriteU64(ack, MakeVirtualSteamId(assignedSlot));
            WriteU64(ack, g_net.hostVirtualId);
            WriteFixedStr(ack, g_net.hostOpts.roomName, 48);
            SendRaw(g_net.hostSock, src, ack);
            break;
        }
        case MsgType::JoinAck: {
            if (g_net.role != SessionRole::ClientConnecting && g_net.role != SessionRole::ClientConnected) break;
            std::size_t off = kMagic.size() + 2;
            if (off + 1 > len) break;
            const std::uint8_t slot = buf[off++];
            std::uint64_t myId = 0;
            std::uint64_t hostId = 0;
            std::string roomName;
            if (!ReadU64(buf, len, off, myId) ||
                !ReadU64(buf, len, off, hostId) ||
                !ReadFixedStr(buf, len, off, 48, roomName)) {
                break;
            }
            g_net.localSlotIndex = slot;
            g_net.localVirtualId = myId;
            g_net.hostVirtualId = hostId;
            g_net.role = SessionRole::ClientConnected;
            g_net.status = "Connected to '" + roomName + "' (slot " + std::to_string(slot) + ")";
            DSR_LOG_INFO("p2p", "Joined room '%s' slot=%u vID=0x%llx",
                roomName.c_str(), slot, static_cast<unsigned long long>(myId));
            break;
        }
        case MsgType::JoinReject: {
            std::size_t off = kMagic.size() + 2;
            std::string reason;
            if (!ReadFixedStr(buf, len, off, 64, reason)) {
                reason = "Rejected by host";
            }
            g_net.role = SessionRole::Idle;
            g_net.status = "Join failed: " + reason;
            break;
        }
        case MsgType::Heartbeat: {
            const std::string srcIp = IpToString(src);
            const std::uint16_t srcPort = ntohs(src.sin_port);
            for (auto& p : g_net.peers) {
                if (p.info.endpointIp == srcIp && p.info.udpPort == srcPort) {
                    p.info.lastSeenMs = now;
                }
            }
            break;
        }
        case MsgType::Leave: {
            const std::string srcIp = IpToString(src);
            const std::uint16_t srcPort = ntohs(src.sin_port);
            g_net.peers.erase(
                std::remove_if(g_net.peers.begin(), g_net.peers.end(), [&](const InternalPeer& p) {
                    return p.info.endpointIp == srcIp && p.info.udpPort == srcPort;
                }),
                g_net.peers.end());
            if (g_net.role == SessionRole::ClientConnected) {
                g_net.role = SessionRole::Idle;
                g_net.status = "Host closed session";
            }
            break;
        }
        case MsgType::GameP2P: {
            std::size_t off = kMagic.size() + 2;
            std::uint64_t srcId = 0;
            std::uint64_t dstId = 0;
            std::uint32_t channel = 0;
            std::uint32_t payloadLen = 0;
            if (!ReadU64(buf, len, off, srcId) ||
                !ReadU64(buf, len, off, dstId) ||
                !ReadU32(buf, len, off, channel) ||
                !ReadU32(buf, len, off, payloadLen) ||
                off + payloadLen > len) {
                break;
            }
            // If hosting and packet is addressed to another peer, relay it cleanly.
            if (g_net.role == SessionRole::Hosting && dstId != g_net.localVirtualId) {
                for (const auto& peer : g_net.peers) {
                    if (peer.info.virtualSteamId == dstId) {
                        std::vector<std::uint8_t> relay(buf, buf + len);
                        SendRaw(g_net.hostSock, peer.addr, relay);
                        break;
                    }
                }
                break;
            }
            if (g_net.incomingPackets.size() < 512) {
                QueuedP2pPacket q;
                q.senderVirtualId = srcId;
                q.channel = static_cast<int>(channel);
                q.payload.assign(buf + off, buf + off + payloadLen);
                g_net.incomingPackets.push_back(std::move(q));
            }
            break;
        }
    }
}

void DrainSocket(SOCKET sock) {
    if (sock == INVALID_SOCKET) return;
    std::array<std::uint8_t, 4096> rx{};
    for (int iter = 0; iter < 64; ++iter) {
        sockaddr_in src{};
        int srcLen = sizeof(src);
        const int n = recvfrom(
            sock,
            reinterpret_cast<char*>(rx.data()),
            static_cast<int>(rx.size()),
            0,
            reinterpret_cast<sockaddr*>(&src),
            &srcLen);
        if (n <= 0) break;
        HandlePacketLocked(sock, src, rx.data(), static_cast<std::size_t>(n));
    }
}

void WorkerLoop() {
    while (!g_net.stopWorker.load()) {
        {
            std::scoped_lock lock(g_net.mutex);
            DrainSocket(g_net.discSock);
            DrainSocket(g_net.hostSock);
            DrainSocket(g_net.clientSock);

            const std::uint64_t now = NowMs();
            if (g_net.role == SessionRole::Hosting) {
                g_net.peers.erase(
                    std::remove_if(g_net.peers.begin(), g_net.peers.end(), [now](const InternalPeer& p) {
                        return now > p.info.lastSeenMs && (now - p.info.lastSeenMs) > 12000;
                    }),
                    g_net.peers.end());
            } else if (g_net.role == SessionRole::ClientConnected && now - g_net.lastPingSentMs > 2000) {
                std::vector<std::uint8_t> hb;
                AppendHeader(hb, MsgType::Heartbeat);
                SendRaw(g_net.clientSock, g_net.hostEndpoint, hb);
                g_net.lastPingSentMs = now;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

} // namespace

std::uint64_t MakeVirtualSteamId(std::uint8_t slotIndex) {
    return 0x0110000110000000ULL | static_cast<std::uint64_t>(slotIndex);
}

std::uint64_t HashPasswordFnv1a(const std::string& password) {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : password) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

std::vector<std::uint8_t> EncodeDiscoverReqPacket(std::uint64_t nonce) {
    std::vector<std::uint8_t> out;
    AppendHeader(out, MsgType::DiscoverReq);
    WriteU64(out, nonce);
    return out;
}

bool DecodeDiscoverReqPacket(const std::uint8_t* data, std::size_t len, std::uint64_t& outNonce) {
    if (!CheckHeader(data, len, MsgType::DiscoverReq)) return false;
    std::size_t off = kMagic.size() + 2;
    return ReadU64(data, len, off, outNonce);
}

std::vector<std::uint8_t> EncodeDiscoverRespPacket(const RoomSummary& room, std::uint64_t nonce) {
    std::vector<std::uint8_t> out;
    AppendHeader(out, MsgType::DiscoverResp);
    WriteU64(out, nonce);
    WriteFixedStr(out, room.roomName, 48);
    WriteFixedStr(out, room.hostName, 32);
    WriteFixedStr(out, room.areaLabel, 32);
    WriteU16(out, room.udpPort);
    out.push_back(room.currentPlayers);
    out.push_back(room.maxPlayers);
    out.push_back(room.passwordProtected ? 1 : 0);
    return out;
}

bool DecodeDiscoverRespPacket(
    const std::uint8_t* data,
    std::size_t len,
    RoomSummary& outRoom,
    std::uint64_t& outNonce) {
    if (!CheckHeader(data, len, MsgType::DiscoverResp)) return false;
    std::size_t off = kMagic.size() + 2;
    if (!ReadU64(data, len, off, outNonce) ||
        !ReadFixedStr(data, len, off, 48, outRoom.roomName) ||
        !ReadFixedStr(data, len, off, 32, outRoom.hostName) ||
        !ReadFixedStr(data, len, off, 32, outRoom.areaLabel) ||
        !ReadU16(data, len, off, outRoom.udpPort) ||
        off + 3 > len) {
        return false;
    }
    outRoom.currentPlayers = data[off++];
    outRoom.maxPlayers = data[off++];
    outRoom.passwordProtected = data[off++] != 0;
    return true;
}

P2pSessionService& P2pSessionService::Instance() {
    static P2pSessionService instance;
    return instance;
}

P2pSessionService::~P2pSessionService() {
    Stop();
}

bool P2pSessionService::Start(std::uint16_t discoveryPort) {
    std::scoped_lock lock(g_net.mutex);
    if (g_net.serviceRunning) {
        return true;
    }

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        DSR_LOG_ERROR("p2p", "WSAStartup failed: %d", WSAGetLastError());
        return false;
    }
    g_net.wsaInitialized = true;
    g_net.discoveryPort = discoveryPort;

    g_net.clientSock = CreateUdpSocket(0, true, true);
    g_net.discSock = CreateUdpSocket(discoveryPort, true, true);
    if (g_net.discSock == INVALID_SOCKET) {
        // Fallback if another instance owns discoveryPort on loopback
        g_net.discSock = CreateUdpSocket(0, true, true);
    }

    g_net.stopWorker.store(false);
    g_net.workerThread = std::thread(WorkerLoop);
    g_net.serviceRunning = true;
    DSR_LOG_INFO("p2p", "Started P2pSessionService (discoveryPort=%u)", discoveryPort);
    return true;
}

void P2pSessionService::Stop() {
    g_net.stopWorker.store(true);
    if (g_net.workerThread.joinable()) {
        g_net.workerThread.join();
    }

    std::scoped_lock lock(g_net.mutex);
    g_net.role = SessionRole::Idle;
    g_net.peers.clear();
    g_net.incomingPackets.clear();
    CloseSocketSafe(g_net.hostSock);
    CloseSocketSafe(g_net.clientSock);
    CloseSocketSafe(g_net.discSock);
    if (g_net.wsaInitialized) {
        WSACleanup();
        g_net.wsaInitialized = false;
    }
    g_net.serviceRunning = false;
}

bool P2pSessionService::StartHosting(const HostOptions& options) {
    Start(options.discoveryPort);
    std::scoped_lock lock(g_net.mutex);

    CloseSocketSafe(g_net.hostSock);
    g_net.peers.clear();
    g_net.incomingPackets.clear();

    g_net.hostSock = CreateUdpSocket(options.listenPort, true, true);
    if (g_net.hostSock == INVALID_SOCKET) {
        g_net.status = "Failed binding UDP port " + std::to_string(options.listenPort);
        DSR_LOG_ERROR("p2p", "%s", g_net.status.c_str());
        return false;
    }

    g_net.hostOpts = options;
    g_net.localSlotIndex = 0;
    g_net.localVirtualId = MakeVirtualSteamId(0);
    g_net.hostVirtualId = g_net.localVirtualId;
    g_net.role = SessionRole::Hosting;
    g_net.status = "Hosting '" + options.roomName + "' on UDP:" + std::to_string(options.listenPort);
    DSR_LOG_INFO("p2p", "%s (maxPlayers=%u)", g_net.status.c_str(), options.maxPlayers);
    return true;
}

bool P2pSessionService::ConnectDirect(
    const std::string& ip,
    std::uint16_t port,
    const std::string& playerName,
    const std::string& password) {
    Start(g_net.discoveryPort);
    std::scoped_lock lock(g_net.mutex);

    CloseSocketSafe(g_net.hostSock);
    g_net.peers.clear();
    g_net.incomingPackets.clear();

    if (g_net.clientSock == INVALID_SOCKET) {
        g_net.clientSock = CreateUdpSocket(0, true, true);
    }

    sockaddr_in dst{};
    if (!ParseIpv4(ip, port, dst)) {
        g_net.status = "Invalid server address: " + ip;
        return false;
    }

    g_net.hostEndpoint = dst;
    g_net.role = SessionRole::ClientConnecting;
    g_net.lastPingSentMs = NowMs();
    g_net.status = "Connecting to " + ip + ":" + std::to_string(port) + "...";

    std::vector<std::uint8_t> req;
    AppendHeader(req, MsgType::JoinReq);
    WriteFixedStr(req, playerName, 32);
    WriteU64(req, HashPasswordFnv1a(password));
    SendRaw(g_net.clientSock, dst, req);
    DSR_LOG_INFO("p2p", "Sent JoinReq to %s:%u as '%s'", ip.c_str(), port, playerName.c_str());
    return true;
}

void P2pSessionService::LeaveSession() {
    std::scoped_lock lock(g_net.mutex);
    if (g_net.role == SessionRole::Hosting) {
        std::vector<std::uint8_t> bye;
        AppendHeader(bye, MsgType::Leave);
        for (const auto& peer : g_net.peers) {
            SendRaw(g_net.hostSock, peer.addr, bye);
        }
    } else if (g_net.role == SessionRole::ClientConnected || g_net.role == SessionRole::ClientConnecting) {
        std::vector<std::uint8_t> bye;
        AppendHeader(bye, MsgType::Leave);
        SendRaw(g_net.clientSock, g_net.hostEndpoint, bye);
    }

    CloseSocketSafe(g_net.hostSock);
    g_net.peers.clear();
    g_net.incomingPackets.clear();
    g_net.role = SessionRole::Idle;
    g_net.status = "Offline / Idle";
}

void P2pSessionService::RefreshDiscovery() {
    Start(g_net.discoveryPort);
    std::scoped_lock lock(g_net.mutex);
    const std::uint64_t nonce = NowMs();
    g_net.rooms.erase(
        std::remove_if(g_net.rooms.begin(), g_net.rooms.end(), [nonce](const RoomSummary& r) {
            return nonce > r.lastSeenMs && (nonce - r.lastSeenMs) > 15000;
        }),
        g_net.rooms.end());

    const auto req = EncodeDiscoverReqPacket(nonce);

    // LAN broadcast on discovery port
    sockaddr_in bcast{};
    bcast.sin_family = AF_INET;
    bcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    bcast.sin_port = htons(g_net.discoveryPort);
    SendRaw(g_net.clientSock, bcast, req);

    // Loopback ports 27050..27054 for local multi-instance smoke tests
    sockaddr_in lo{};
    lo.sin_family = AF_INET;
    lo.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (std::uint16_t p = 27050; p <= 27054; ++p) {
        lo.sin_port = htons(p);
        SendRaw(g_net.clientSock, lo, req);
    }
}

bool P2pSessionService::QueryServer(const std::string& ip, std::uint16_t port) {
    Start(g_net.discoveryPort);
    std::scoped_lock lock(g_net.mutex);
    sockaddr_in dst{};
    if (!ParseIpv4(ip, port, dst)) {
        return false;
    }
    const auto req = EncodeDiscoverReqPacket(NowMs());
    SendRaw(g_net.clientSock, dst, req);
    return true;
}

void P2pSessionService::SetPendingJoin(const PendingJoinTarget& target) {
    std::scoped_lock lock(g_net.mutex);
    g_net.pendingJoin = target;
    g_net.status = "Queued join to '" + target.roomName + "' (load save character)";
}

PendingJoinTarget P2pSessionService::GetPendingJoin() const {
    std::scoped_lock lock(g_net.mutex);
    return g_net.pendingJoin;
}

void P2pSessionService::ClearPendingJoin() {
    std::scoped_lock lock(g_net.mutex);
    g_net.pendingJoin = PendingJoinTarget{};
}

void P2pSessionService::TryExecutePendingJoin() {
    PendingJoinTarget pending;
    {
        std::scoped_lock lock(g_net.mutex);
        if (!g_net.pendingJoin.active) {
            return;
        }
        pending = g_net.pendingJoin;
        g_net.pendingJoin.active = false;
    }
    ConnectDirect(pending.ip, pending.port, pending.playerName, pending.password);
}

bool P2pSessionService::IsCustomP2pActive() const {
    std::scoped_lock lock(g_net.mutex);
    return g_net.role == SessionRole::Hosting || g_net.role == SessionRole::ClientConnected;
}

std::uint64_t P2pSessionService::LocalVirtualSteamId() const {
    std::scoped_lock lock(g_net.mutex);
    return g_net.localVirtualId;
}

bool P2pSessionService::SendP2pPacket(
    std::uint64_t dstVirtualId,
    int channel,
    const void* data,
    std::uint32_t size) {
    if (data == nullptr || size == 0) {
        return false;
    }
    std::scoped_lock lock(g_net.mutex);
    if (g_net.role != SessionRole::Hosting && g_net.role != SessionRole::ClientConnected) {
        return false;
    }

    std::vector<std::uint8_t> pkt;
    pkt.reserve(32 + size);
    AppendHeader(pkt, MsgType::GameP2P);
    WriteU64(pkt, g_net.localVirtualId);
    WriteU64(pkt, dstVirtualId);
    WriteU32(pkt, static_cast<std::uint32_t>(channel));
    WriteU32(pkt, size);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    pkt.insert(pkt.end(), bytes, bytes + size);

    if (g_net.role == SessionRole::Hosting) {
        for (const auto& peer : g_net.peers) {
            if (peer.info.virtualSteamId == dstVirtualId) {
                SendRaw(g_net.hostSock, peer.addr, pkt);
                return true;
            }
        }
        return false;
    }

    SendRaw(g_net.clientSock, g_net.hostEndpoint, pkt);
    return true;
}

bool P2pSessionService::IsP2pPacketAvailable(std::uint32_t* outSize, int channel) const {
    std::scoped_lock lock(g_net.mutex);
    for (const auto& pkt : g_net.incomingPackets) {
        if (pkt.channel == channel) {
            if (outSize != nullptr) {
                *outSize = static_cast<std::uint32_t>(pkt.payload.size());
            }
            return true;
        }
    }
    if (outSize != nullptr) {
        *outSize = 0;
    }
    return false;
}

bool P2pSessionService::ReadP2pPacket(
    void* outBuf,
    std::uint32_t bufCap,
    std::uint32_t* outSize,
    std::uint64_t* outSenderId,
    int channel) {
    std::scoped_lock lock(g_net.mutex);
    for (auto it = g_net.incomingPackets.begin(); it != g_net.incomingPackets.end(); ++it) {
        if (it->channel == channel) {
            const std::uint32_t pktSize = static_cast<std::uint32_t>(it->payload.size());
            if (outSize != nullptr) {
                *outSize = pktSize;
            }
            if (outSenderId != nullptr) {
                *outSenderId = it->senderVirtualId;
            }
            if (outBuf != nullptr && bufCap > 0) {
                std::memcpy(outBuf, it->payload.data(), std::min(bufCap, pktSize));
            }
            g_net.incomingPackets.erase(it);
            return true;
        }
    }
    return false;
}

SessionRole P2pSessionService::Role() const {
    std::scoped_lock lock(g_net.mutex);
    return g_net.role;
}

std::string P2pSessionService::StatusMessage() const {
    std::scoped_lock lock(g_net.mutex);
    return g_net.status;
}

HostOptions P2pSessionService::CurrentHostOptions() const {
    std::scoped_lock lock(g_net.mutex);
    return g_net.hostOpts;
}

std::vector<RoomSummary> P2pSessionService::DiscoveredRooms() const {
    std::scoped_lock lock(g_net.mutex);
    return g_net.rooms;
}

std::vector<PeerEntry> P2pSessionService::ConnectedPeers() const {
    std::scoped_lock lock(g_net.mutex);
    std::vector<PeerEntry> out;
    out.reserve(g_net.peers.size());
    for (const auto& p : g_net.peers) {
        out.push_back(p.info);
    }
    return out;
}

} // namespace dsr::net
