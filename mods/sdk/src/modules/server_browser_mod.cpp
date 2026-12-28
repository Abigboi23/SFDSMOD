#include "dsr_sdk/engine/addresses.hpp"
#include "dsr_sdk/log.hpp"
#include "dsr_sdk/memory.hpp"
#include "dsr_sdk/mod.hpp"
#include "dsr_sdk/net/p2p_session.hpp"
#include "dsr_sdk/overlay.hpp"
#include "dsr_sdk/sdk.hpp"

#include <imgui.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct EngineSnapshot {
    bool onTitleScreen = false;
    bool inWorld = false;
    std::int32_t gdmGuestCap = 0;
    std::uint32_t sessMaxPlayers = 0;
    std::int32_t wcmRemoteCap = 0;
    std::int32_t wcmRemoteUsed = 0;
};

EngineSnapshot ReadEngineSnapshot() {
    EngineSnapshot snap{};
    const auto titlePtr = dsr::mem::TryRead<std::uintptr_t>(
        dsr::mem::Rebase(dsr::addr::globals::TitleStepPtr));
    const auto wcmPtr = dsr::mem::TryRead<std::uintptr_t>(
        dsr::mem::Rebase(dsr::addr::globals::WorldChrManImpPtr));
    const auto gdmPtr = dsr::mem::TryRead<std::uintptr_t>(
        dsr::mem::Rebase(dsr::addr::globals::GameDataManPtr));
    const auto sessPtr = dsr::mem::TryRead<std::uintptr_t>(
        dsr::mem::Rebase(dsr::addr::globals::FrpgSessionManagerImpPtr));

    snap.inWorld = wcmPtr.has_value() && *wcmPtr != 0;
    snap.onTitleScreen = titlePtr.has_value() && *titlePtr != 0 && !snap.inWorld;

    if (gdmPtr && *gdmPtr != 0) {
        if (auto guestArr = dsr::mem::TryRead<std::uintptr_t>(*gdmPtr + 0x18);
            guestArr && *guestArr > 0x10000) {
            if (auto cookieCount = dsr::mem::TryRead<std::uint64_t>(*guestArr - 0x8)) {
                snap.gdmGuestCap = static_cast<std::int32_t>(*cookieCount);
            }
        }
    }
    if (sessPtr && *sessPtr != 0) {
        if (auto maxP = dsr::mem::TryRead<std::uint32_t>(*sessPtr + 0xf4)) {
            snap.sessMaxPlayers = *maxP;
        }
    }
    if (snap.inWorld) {
        if (auto cap = dsr::mem::TryRead<std::int32_t>(*wcmPtr + 0x38)) {
            snap.wcmRemoteCap = *cap;
        }
        if (auto used = dsr::mem::TryRead<std::int32_t>(*wcmPtr + 0x48)) {
            snap.wcmRemoteUsed = *used;
        }
    }
    return snap;
}

class ServerBrowserMod final : public dsr::IMod {
public:
    std::string_view Name() const override { return "sdk.server_browser"; }
    std::string_view Version() const override { return "0.1.0"; }

    bool OnLoad(dsr::SdkContext& ctx) override {
        if (!ctx.config.GetBool("server_browser", "enabled", true)) {
            DSR_LOG_INFO("browser", "Disabled by dsr_sdk.ini ([server_browser] enabled = false)");
            return false;
        }

        autoShowOnTitle_ = ctx.config.GetBool("server_browser", "auto_show_on_title", true);
        defaultPort_ = static_cast<std::uint16_t>(
            std::clamp(ctx.config.GetInt("server_browser", "default_port", 27050), 1024, 65535));
        discoveryPort_ = static_cast<std::uint16_t>(
            std::clamp(ctx.config.GetInt("server_browser", "discovery_port", 27051), 1024, 65535));

        std::snprintf(hostRoomName_, sizeof(hostRoomName_), "Lordran 16P Server");
        std::snprintf(hostName_, sizeof(hostName_), "Host");
        std::snprintf(hostArea_, sizeof(hostArea_), "Undead Burg / Firelink");
        std::snprintf(playerName_, sizeof(playerName_), "ChosenUndead");
        std::snprintf(directIp_, sizeof(directIp_), "127.0.0.1");
        hostPort_ = defaultPort_;
        directPort_ = defaultPort_;

        dsr::overlay::OverlayHost::Instance().SetToggleKey(VK_F2);
        dsr::overlay::OverlayHost::Instance().SetVisible(autoShowOnTitle_);
        return true;
    }

    void OnDirectInput8Create(dsr::SdkContext& ctx) override {
        if (overlayStarted_) {
            return;
        }
        overlayStarted_ = true;

        auto& p2p = dsr::net::P2pSessionService::Instance();
        p2p.Start(discoveryPort_);
        p2p.RefreshDiscovery();

        auto& ov = dsr::overlay::OverlayHost::Instance();
        if (ov.Initialize(ctx.hooks)) {
            ov.RegisterRenderCallback("server_browser", [this]() { RenderUi(); });
        } else {
            DSR_LOG_WARN("browser", "OverlayHost failed to initialize; Server Browser UI unavailable");
        }
    }

    void OnUnload(dsr::SdkContext&) override {
        dsr::net::P2pSessionService::Instance().Stop();
        dsr::overlay::OverlayHost::Instance().Shutdown();
    }

private:
    void RenderUi() {
        const EngineSnapshot snap = ReadEngineSnapshot();
        auto& p2p = dsr::net::P2pSessionService::Instance();
        auto& ov = dsr::overlay::OverlayHost::Instance();

        // Transition handling between Title Menu and In-World
        if (snap.onTitleScreen && !wasOnTitle_ && autoShowOnTitle_) {
            ov.SetVisible(true);
            p2p.RefreshDiscovery();
        }
        if (snap.inWorld && !wasInWorld_) {
            if (autoShowOnTitle_) {
                ov.SetVisible(false);
            }
            p2p.TryExecutePendingJoin();
        }
        wasOnTitle_ = snap.onTitleScreen;
        wasInWorld_ = snap.inWorld;

        if (!ov.IsVisible()) {
            // Subtle corner hint on Title Screen so user knows F2 brings it back
            if (snap.onTitleScreen) {
                ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_Always);
                ImGui::Begin("##dsr_browser_hint", nullptr,
                    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                    ImGuiWindowFlags_NoNav);
                ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.36f, 1.0f),
                    "DSR 16P Server Browser [Press F2]");
                ImGui::End();
            }
            return;
        }

        const auto nowSteady = std::chrono::steady_clock::now();
        if (nowSteady - lastRefresh_ > std::chrono::seconds(4)) {
            p2p.RefreshDiscovery();
            lastRefresh_ = nowSteady;
        }

        ImGui::SetNextWindowSize(ImVec2(760.0f, 520.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(40.0f, 40.0f), ImGuiCond_FirstUseEver);

        bool open = true;
        if (!ImGui::Begin("DARK SOULS REMASTERED - 16P Server Browser (F2 to Toggle)", &open)) {
            ImGui::End();
            if (!open) ov.SetVisible(false);
            return;
        }
        if (!open) {
            ov.SetVisible(false);
            ImGui::End();
            return;
        }

        // Top engine & session status header
        const char* stateLabel = snap.inWorld ? "In-World" : (snap.onTitleScreen ? "Title Menu" : "Booting");
        ImGui::Text("State: %s  |  GameDataMan Guests: %d  |  Session Cap: %u  |  WorldChrMan Pool: %d (%d used)",
            stateLabel, snap.gdmGuestCap, snap.sessMaxPlayers, snap.wcmRemoteCap, snap.wcmRemoteUsed);
        ImGui::TextColored(ImVec4(0.92f, 0.76f, 0.36f, 1.0f),
            "P2P Status: %s", p2p.StatusMessage().c_str());

        const auto pending = p2p.GetPendingJoin();
        if (pending.active && !snap.inWorld) {
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.45f, 0.92f, 0.55f, 1.0f),
                "Queued Join: '%s' (%s:%u) - Load a save character to connect!",
                pending.roomName.c_str(), pending.ip.c_str(), pending.port);
            ImGui::SameLine();
            if (ImGui::SmallButton("Cancel Queued")) {
                p2p.ClearPendingJoin();
            }
        }
        ImGui::Separator();

        if (ImGui::BeginTabBar("ServerBrowserTabs")) {
            if (ImGui::BeginTabItem("Browse Servers")) {
                RenderBrowseTab(snap);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Host 16P Server")) {
                RenderHostTab();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::End();
    }

    void RenderBrowseTab(const EngineSnapshot& snap) {
        auto& p2p = dsr::net::P2pSessionService::Instance();

        ImGui::PushItemWidth(160.0f);
        ImGui::InputText("Player Name", playerName_, sizeof(playerName_));
        ImGui::SameLine();
        ImGui::InputText("Password", joinPassword_, sizeof(joinPassword_), ImGuiInputTextFlags_Password);
        ImGui::PopItemWidth();

        ImGui::PushItemWidth(180.0f);
        ImGui::InputText("Direct IP", directIp_, sizeof(directIp_));
        ImGui::SameLine();
        ImGui::InputInt("Port##Direct", &directPort_);
        directPort_ = std::clamp(directPort_, 1024, 65535);
        ImGui::PopItemWidth();

        ImGui::SameLine();
        if (ImGui::Button("Query IP")) {
            p2p.QueryServer(directIp_, static_cast<std::uint16_t>(directPort_));
        }
        ImGui::SameLine();
        if (ImGui::Button("Connect Direct")) {
            JoinServer(
                directIp_,
                static_cast<std::uint16_t>(directPort_),
                std::string(directIp_) + ":" + std::to_string(directPort_),
                snap.inWorld);
        }

        if (ImGui::Button("Refresh LAN / Loopback")) {
            p2p.RefreshDiscovery();
        }
        ImGui::SameLine();
        if (p2p.Role() != dsr::net::SessionRole::Idle && ImGui::Button("Disconnect")) {
            p2p.LeaveSession();
        }

        ImGui::Spacing();
        const auto rooms = p2p.DiscoveredRooms();
        if (ImGui::BeginTable("RoomsTable", 7,
                ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                ImVec2(0.0f, -10.0f))) {
            ImGui::TableSetupColumn("Room Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Area", ImGuiTableColumnFlags_WidthFixed, 120.0f);
            ImGui::TableSetupColumn("Endpoint", ImGuiTableColumnFlags_WidthFixed, 130.0f);
            ImGui::TableSetupColumn("Players", ImGuiTableColumnFlags_WidthFixed, 65.0f);
            ImGui::TableSetupColumn("Ping", ImGuiTableColumnFlags_WidthFixed, 55.0f);
            ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableHeadersRow();

            for (std::size_t i = 0; i < rooms.size(); ++i) {
                const auto& r = rooms[i];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%s%s", r.passwordProtected ? "[Lock] " : "", r.roomName.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(r.hostName.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(r.areaLabel.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::Text("%s:%u", r.endpointIp.c_str(), r.udpPort);
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%u / %u", r.currentPlayers, r.maxPlayers);
                ImGui::TableSetColumnIndex(5);
                ImGui::Text("%u ms", r.pingMs);
                ImGui::TableSetColumnIndex(6);
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::SmallButton("Join")) {
                    JoinServer(r.endpointIp, r.udpPort, r.roomName, snap.inWorld);
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    void RenderHostTab() {
        auto& p2p = dsr::net::P2pSessionService::Instance();
        const bool isHosting = (p2p.Role() == dsr::net::SessionRole::Hosting);

        ImGui::InputText("Room Name", hostRoomName_, sizeof(hostRoomName_));
        ImGui::InputText("Host Name", hostName_, sizeof(hostName_));
        ImGui::InputText("World / Area", hostArea_, sizeof(hostArea_));
        ImGui::InputText("Password (optional)", hostPassword_, sizeof(hostPassword_), ImGuiInputTextFlags_Password);
        ImGui::InputInt("UDP Listen Port", &hostPort_);
        hostPort_ = std::clamp(hostPort_, 1024, 65535);
        ImGui::SliderInt("Max Players", &hostMaxPlayers_, 6, 16);
        ImGui::Checkbox("Respond to LAN Discovery", &hostLanBroadcast_);

        ImGui::Spacing();
        if (!isHosting) {
            if (ImGui::Button("Start Hosting 16P Session", ImVec2(240.0f, 30.0f))) {
                dsr::net::HostOptions opts{};
                opts.roomName = hostRoomName_;
                opts.hostName = hostName_;
                opts.areaLabel = hostArea_;
                opts.password = hostPassword_;
                opts.listenPort = static_cast<std::uint16_t>(hostPort_);
                opts.discoveryPort = discoveryPort_;
                opts.maxPlayers = static_cast<std::uint8_t>(hostMaxPlayers_);
                opts.lanBroadcast = hostLanBroadcast_;
                p2p.StartHosting(opts);
            }
        } else {
            if (ImGui::Button("Stop Hosting", ImVec2(180.0f, 30.0f))) {
                p2p.LeaveSession();
            }
        }

        ImGui::Separator();
        const auto peers = p2p.ConnectedPeers();
        ImGui::Text("Connected Peers (%zu / %d guests):", peers.size(), hostMaxPlayers_ - 1);
        if (ImGui::BeginTable("PeersTable", 4,
                ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                ImVec2(0.0f, -10.0f))) {
            ImGui::TableSetupColumn("Slot", ImGuiTableColumnFlags_WidthFixed, 45.0f);
            ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Endpoint", ImGuiTableColumnFlags_WidthFixed, 150.0f);
            ImGui::TableSetupColumn("Virtual SteamID", ImGuiTableColumnFlags_WidthFixed, 150.0f);
            ImGui::TableHeadersRow();

            for (const auto& peer : peers) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%u", peer.slotIndex);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(peer.playerName.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%s:%u", peer.endpointIp.c_str(), peer.udpPort);
                ImGui::TableSetColumnIndex(3);
                ImGui::Text("0x%llx", static_cast<unsigned long long>(peer.virtualSteamId));
            }
            ImGui::EndTable();
        }
    }

    void JoinServer(const std::string& ip, std::uint16_t port, const std::string& roomName, bool inWorld) {
        auto& p2p = dsr::net::P2pSessionService::Instance();
        if (inWorld) {
            p2p.ConnectDirect(ip, port, playerName_, joinPassword_);
        } else {
            dsr::net::PendingJoinTarget pending;
            pending.active = true;
            pending.ip = ip;
            pending.port = port;
            pending.playerName = playerName_;
            pending.password = joinPassword_;
            pending.roomName = roomName;
            p2p.SetPendingJoin(pending);
        }
    }

    bool autoShowOnTitle_ = true;
    bool overlayStarted_ = false;
    bool wasOnTitle_ = false;
    bool wasInWorld_ = false;
    std::uint16_t defaultPort_ = 27050;
    std::uint16_t discoveryPort_ = 27051;
    std::chrono::steady_clock::time_point lastRefresh_{};

    char playerName_[32]{};
    char joinPassword_[64]{};
    char directIp_[64]{};
    int directPort_ = 27050;

    char hostRoomName_[48]{};
    char hostName_[32]{};
    char hostArea_[32]{};
    char hostPassword_[64]{};
    int hostPort_ = 27050;
    int hostMaxPlayers_ = 16;
    bool hostLanBroadcast_ = true;
};

DSR_REGISTER_MOD(ServerBrowserMod);

} // namespace
