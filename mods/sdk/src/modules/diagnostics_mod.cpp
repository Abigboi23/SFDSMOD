#include "dsr_sdk/engine/addresses.hpp"
#include "dsr_sdk/engine/rtti.hpp"
#include "dsr_sdk/log.hpp"
#include "dsr_sdk/memory.hpp"
#include "dsr_sdk/mod.hpp"
#include "dsr_sdk/sdk.hpp"

#include <atomic>
#include <chrono>
#include <thread>

namespace {

/// Non-destructive runtime diagnostic module: waits briefly for game singletons
/// to initialize and logs verified RTTI names for WorldChrManImp,
/// FrpgSessionManagerImp, FrpgNetManImp, and MsbMan.
class DiagnosticsMod final : public dsr::IMod {
public:
    std::string_view Name() const override { return "sdk.diagnostics"; }
    std::string_view Version() const override { return "0.1.0"; }

    bool OnLoad(dsr::SdkContext& ctx) override {
        if (!ctx.config.enableDiagnostics) {
            DSR_LOG_INFO("diag", "Diagnostics disabled by dsr_sdk.ini");
            return false;
        }

        running_.store(true);
        worker_ = std::thread([this]() { ProbeLoop(); });
        return true;
    }

    void OnUnload(dsr::SdkContext&) override {
        running_.store(false);
        if (worker_.joinable()) {
            worker_.join();
        }
    }

private:
    void ProbeSingleton(const char* label, std::uintptr_t staticPtrVa) const {
        const std::uintptr_t slotAddr = dsr::mem::Rebase(staticPtrVa);
        auto instanceAddr = dsr::mem::TryRead<std::uintptr_t>(slotAddr);
        if (!instanceAddr || *instanceAddr == 0) {
            DSR_LOG_DEBUG("diag", "%s (slot 0x%llx) -> null",
                label, static_cast<unsigned long long>(slotAddr));
            return;
        }
        auto rttiName = dsr::rtti::GetRawTypeName(reinterpret_cast<const void*>(*instanceAddr));
        DSR_LOG_INFO("diag", "%s = 0x%llx (RTTI: %s)",
            label,
            static_cast<unsigned long long>(*instanceAddr),
            rttiName ? rttiName->c_str() : "<unknown>");
    }

    void ProbeLoop() const {
        for (int attempt = 0; attempt < 120 && running_.load(); ++attempt) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            const auto worldPtr = dsr::mem::TryRead<std::uintptr_t>(
                dsr::mem::Rebase(dsr::addr::globals::WorldChrManImpPtr));
            if (worldPtr && *worldPtr != 0) {
                ProbeSingleton("WorldChrManImp", dsr::addr::globals::WorldChrManImpPtr);
                ProbeSingleton("FrpgSessionManagerImp", dsr::addr::globals::FrpgSessionManagerImpPtr);
                ProbeSingleton("FrpgNetManImp", dsr::addr::globals::FrpgNetManImpPtr);
                ProbeSingleton("MsbMan", dsr::addr::globals::MsbManPtr);
                ProbeSingleton("GameDataMan", dsr::addr::globals::GameDataManPtr);
                return;
            }
        }
        if (running_.load()) {
            DSR_LOG_INFO("diag", "Timed out waiting 120s for WorldChrManImp initialization.");
        }
    }

    std::atomic<bool> running_{false};
    std::thread worker_;
};

DSR_REGISTER_MOD(DiagnosticsMod);

} // namespace
