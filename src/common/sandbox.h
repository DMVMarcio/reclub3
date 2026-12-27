#pragma once

#include <atomic>
#include <cstdint>

struct X86Context;

// Lightweight Sandbox / Dev tools for testing cars, mods, and garages without grinding a career save.
// Also honors MC3_UNLOCK_ALL=1 and MC3_MONEY=<amount> environment variables for automated mod testing.
namespace sandbox {

inline std::atomic<bool> g_unlock_all{false};
inline std::atomic<int32_t> g_pending_cash{0};
inline std::atomic<bool> g_pending_garage{false};

inline void RequestCash(int32_t delta) { g_pending_cash.fetch_add(delta, std::memory_order_relaxed); }
inline void RequestGarage() { g_pending_garage.store(true, std::memory_order_relaxed); }

void Tick(X86Context& ctx, uint32_t stage);

}  // namespace sandbox
