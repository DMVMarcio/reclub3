#include "menu/frame_figures.h"

#include <algorithm>
#include <chrono>
#include <string>

#include "core/log.h"

using namespace frame_parts;

namespace frame_figures {

namespace {

using Clock = std::chrono::steady_clock;
constexpr double kRenew = 0.5, kLog = 10;  // seconds
constexpr float kFollow = 0.5f;            // of the way to the new figure, so that rows do not jump about
constexpr float kLeast = 0.02f;            // ms: less is not worth a row

Figures g_now;
float g_ms[cost::kPlaces][cost::kParts] = {};
uint32_t g_most[kCountCount] = {};
Clock::time_point g_renewed, g_logged;
bool g_first = true;

double Since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

void Renew() {
    for (uint8_t place = 0; place < cost::kPlaces; place++) {
        float ms[cost::kParts];
        if (!cost::Take(cost::Place(place), ms)) continue;
        g_now.busy[place] = 0;
        for (uint32_t i = 0; i < kPartCount; i++) {
            g_ms[place][i] += (ms[i] - g_ms[place][i]) * (g_first ? 1 : kFollow);
            if (i != kWaits) g_now.busy[place] += g_ms[place][i];
        }
    }
    g_first = false;
    g_now.rows.clear();
    for (uint32_t i = 0; i < kPartCount; i++) {
        const Row row{Part(i), {g_ms[cost::kTitle][i], g_ms[cost::kRenderer][i], g_ms[cost::kCard][i]}};
        if (i != kWaits && row.Most() >= kLeast) g_now.rows.push_back(row);
    }
    std::ranges::stable_sort(g_now.rows, std::ranges::greater{}, &Row::Most);
    g_now.counts.clear();
    for (uint32_t i = 0; i < kCountCount; i++) {
        const uint32_t now = g_counts[i];
        g_most[i] = std::max(g_most[i], now);
        if (g_most[i]) g_now.counts.push_back({Count(i), now, g_most[i]});
    }
}

// for reports: whoever sends the log sends these too
void Log() {
    LOGR("profiler: ms a frame, game %.2f, renderer %.2f, GPU %.2f", g_now.busy[cost::kTitle],
         g_now.busy[cost::kRenderer], g_now.busy[cost::kCard]);
    for (const Row& row : g_now.rows)
        LOGR("profiler: %-20s %6.2f %6.2f %6.2f", kNames[row.part], row.ms[cost::kTitle], row.ms[cost::kRenderer],
             row.ms[cost::kCard]);
    std::string counts;
    for (const Counted& c : g_now.counts)
        counts += std::string(kCountNames[c.what] + 6) + " " + std::to_string(c.now) + " (most " +
                  std::to_string(c.most) + ")  ";
    LOGR("profiler: %s", counts.c_str());
}

}  // namespace

float Row::Most() const { return std::ranges::max(ms); }

void Measure(bool on) {
    if (cost::g_on.exchange(on) == on || !on) return;
    float unused[cost::kParts];
    for (uint8_t place = 0; place < cost::kPlaces; place++) cost::Take(cost::Place(place), unused);
    std::ranges::fill(g_most, 0);
    g_now = {};
    g_first = true;
    g_renewed = g_logged = Clock::now();
}

const Figures& Now() {
    if (Since(g_renewed) > kRenew) {
        g_renewed = Clock::now();
        Renew();
    }
    if (Since(g_logged) > kLog) {
        g_logged = Clock::now();
        Log();
    }
    return g_now;
}

}  // namespace frame_figures
