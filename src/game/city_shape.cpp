// The height of the city. Its blocks never move, and the game holds the list of them all, with a place for each: some
// are drawn each frame as the game would, but for the draws to end here, where their triangles are read. A thread of its
// own lays them over a grid of the land.
//
// A shadow needs what stands on the ground, not what hangs over it: under a bridge the road is not dark from end to end.
// So each cell keeps its lowest floor apart from the walls that cross it, and these count when they begin near it.
#include "game/city_shape.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "game/ray_mesh.h"
#include "game/scene.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kCity = 0x50715C, kBlocks = 0x1C;         // the city, and in it what holds its blocks
constexpr uint32_t kCount = 0x4, kList = 0x8;                // in that
constexpr uint32_t kPlaced = 0x44E79C, kInPlace = 0x44E73C;  // vtables of a block with a matrix of its own, and without
constexpr uint32_t kDraw = 0x10;                             // in them: thiscall(phase)
constexpr uint32_t kPhases = 0xF, kModel = 0x10, kMatrix = 0x20;  // in a block
constexpr uint32_t kShapes = 0x3C, kShapeCount = 10;              // in a model: five for each of its two details
constexpr uint32_t kSolidPhases[] = {2, 8};                       // the ground, and the rest
constexpr uint32_t kDrawnWith = 0x507BB0;  // the matrix of what is being drawn: three axes and the place
constexpr uint32_t kCached = 0x80000000;   // where the console sees its memory, besides 0
constexpr uint32_t kMakeSpace = 0x416850;  // D3DDevice_MakeSpace, stdcall()

constexpr uint32_t kAFrame = 64;    // blocks taken in one
constexpr uint32_t kMost = 0x4000;  // more blocks than any city has
constexpr uint32_t kSettled = 90;   // frames without a new block, after which what is known is all there is to know

constexpr int kSide = 2048;     // cells
constexpr float kMargin = 60;   // metres around the blocks' middles
constexpr float kSteep = 0.6f;  // of a face's direction upwards: below it a wall
constexpr float kStands = 3;    // metres over the floor a wall may begin at
constexpr float kTall = 6;      // metres of a wall that stands whatever it begins at, as no side of a bridge has
constexpr float kStep = 0.05f;  // metres, of the heights kept
constexpr int16_t kNone = INT16_MIN;

enum Order : int { kBegin, kPlace, kPause, kAll };

using Point = std::array<float, 3>;
struct Job {
    Order order;
    uint32_t city;  // counts them
    city_shape::Land land;
    std::vector<Point> corners;  // of triangles, three by three
};

std::mutex g_lock;
std::condition_variable g_wake;
std::deque<Job> g_jobs;
std::vector<uint16_t> g_heights;  // of the city last finished, until the renderer has them
city_shape::Land g_finished{};
uint32_t g_finished_city = 0;

struct Cell {
    int16_t floor = kNone, low = kNone, high = kNone;  // of its walls
};

uint16_t Half(float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, sizeof(bits));
    int exponent = int(bits >> 23 & 0xFF) - 112;
    if (exponent <= 0) return 0;
    return uint16_t((bits >> 16 & 0x8000) | uint32_t(exponent) << 10 | (bits >> 13 & 0x3FF));
}

int16_t Kept(float metres) { return int16_t(std::clamp(metres / kStep, -32000.0f, 32000.0f)); }

// what of a flat shape lies between two values of one of its coordinates
struct Shape {
    std::array<Point, 9> at;
    int count = 0;
};
void Cut(const Shape& in, int axis, float limit, float side, Shape& out) {
    out.count = 0;
    for (int i = 0; i < in.count; i++) {
        const Point &a = in.at[size_t(i)], &b = in.at[size_t((i + 1) % in.count)];
        float from = (a[size_t(axis)] - limit) * side, to = (b[size_t(axis)] - limit) * side;
        if (from >= 0 && out.count < 9) out.at[size_t(out.count++)] = a;
        if ((from < 0) != (to < 0) && out.count < 9) {
            float t = from / (from - to);
            Point& p = out.at[size_t(out.count++)];
            for (size_t k = 0; k < 3; k++) p[k] = a[k] + (b[k] - a[k]) * t;
        }
    }
}

class Grid {
public:
    void Begin(const city_shape::Land& land) {
        land_ = land;
        cells_.assign(size_t(kSide) * kSide, {});
    }
    // x and z in cells from here on
    void Lay(const Point* corner) {
        if (cells_.empty()) return;
        Shape whole;
        whole.count = 3;
        float scale = kSide / land_.size, least[2] = {1e9f, 1e9f}, most[2] = {-1e9f, -1e9f};
        for (size_t i = 0; i < 3; i++) {
            Point& p = whole.at[i];
            p = {(corner[i][0] - land_.middle[0]) * scale + kSide / 2, corner[i][1],
                 (corner[i][2] - land_.middle[1]) * scale + kSide / 2};
            for (int k = 0; k < 2; k++) {
                least[k] = std::min(least[k], p[size_t(k) * 2]);
                most[k] = std::max(most[k], p[size_t(k) * 2]);
            }
        }
        if (!(least[0] >= 0 && least[1] >= 0 && most[0] < kSide && most[1] < kSide)) return;
        bool wall = Wall(corner);
        Shape row, cut, part;
        for (int z = int(least[1]); z <= int(most[1]); z++) {
            Cut(whole, 2, float(z), 1, cut);
            Cut(cut, 2, float(z + 1), -1, row);
            if (!row.count) continue;
            for (int x = int(least[0]); x <= int(most[0]); x++) {
                Cut(row, 0, float(x), 1, cut);
                Cut(cut, 0, float(x + 1), -1, part);
                if (!part.count) continue;
                float low = 1e9f, high = -1e9f;
                for (int i = 0; i < part.count; i++) {
                    low = std::min(low, part.at[size_t(i)][1]);
                    high = std::max(high, part.at[size_t(i)][1]);
                }
                Put(cells_[size_t(z) * kSide + size_t(x)], wall, Kept(low), Kept(high));
            }
        }
    }
    void Finish(std::vector<uint16_t>& out, city_shape::Land& land) const {
        constexpr int stands = int(kStands / kStep), tall = int(kTall / kStep);
        out.resize(cells_.size());
        for (size_t i = 0; i < cells_.size(); i++) {
            const Cell& c = cells_[i];
            bool wall = c.high != kNone && (c.floor == kNone || c.low <= c.floor + stands || c.high - c.low > tall);
            int16_t top = wall ? std::max(c.high, c.floor) : c.floor;
            out[i] = Half(top == kNone ? city_shape::kNowhere : top * kStep);
        }
        land = land_;
    }

private:
    static bool Wall(const Point* p) {
        Point a, b;
        for (size_t k = 0; k < 3; k++) a[k] = p[1][k] - p[0][k], b[k] = p[2][k] - p[0][k];
        float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
        return std::abs(y) < kSteep * std::sqrt(x * x + y * y + z * z);
    }
    static void Put(Cell& c, bool wall, int16_t low, int16_t high) {
        if (!wall) {
            c.floor = c.floor == kNone ? high : std::min(c.floor, high);
            return;
        }
        c.low = c.low == kNone ? low : std::min(c.low, low);
        c.high = std::max(c.high, high);
    }
    city_shape::Land land_{};
    std::vector<Cell> cells_;
};

void Work() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);  // the game goes first
    Grid grid;
    for (;;) {
        std::unique_lock lock(g_lock);
        g_wake.wait(lock, [] { return !g_jobs.empty(); });
        Job job = std::move(g_jobs.front());
        g_jobs.pop_front();
        lock.unlock();
        if (job.order == kBegin) grid.Begin(job.land);
        for (size_t i = 0; i + 2 < job.corners.size(); i += 3) grid.Lay(&job.corners[i]);
        if (job.order != kAll) continue;
        std::vector<uint16_t> heights;
        city_shape::Land land;
        grid.Finish(heights, land);
        lock.lock();
        g_heights = std::move(heights);
        g_finished = land;
        g_finished_city = job.city;
    }
}

void Do(Job&& job) {
    static std::once_flag started;
    std::call_once(started, [] { std::thread(Work).detach(); });
    std::lock_guard lock(g_lock);
    g_jobs.push_back(std::move(job));
    g_wake.notify_one();
}

// of the game thread: the city being taken
struct City {
    uint32_t list = 0, count = 0, first = 0, known = 0;
    std::vector<uint32_t> left;  // blocks still to take
    size_t next = 0;
    uint32_t idle = 0;
    bool done = false;
} g_city;
bool g_gathering = false;  // the draws going on are only to be taken

struct Sent {
    float order;
    float rows[12];  // the axes and place of what is drawn next
};

void Post(Order order, const float* rows = nullptr) {
    Sent s{.order = float(order)};
    if (rows) std::memcpy(s.rows, rows, sizeof(s.rows));
    d3d::Post(scene::kCityShape, reinterpret_cast<const float*>(&s), sizeof(s) / sizeof(float));
}

bool Placed(uint32_t block) { return R32(block) == kPlaced; }

// whether the game has the shape it would draw: the city comes from the disc bit by bit
bool Loaded(uint32_t block) {
    uint32_t model = R32(block + kModel);
    if (!model) return false;
    for (uint32_t i = 0; i < kShapeCount; i++)
        if (R32(model + kShapes + i * 4)) return true;
    return false;
}

// The list is there before the blocks are, and some places of Tokyo's are never filled: what memory holds in these leads
// nowhere
bool Is(uint32_t block) {
    if (!block || block & 3 || (block & ~kCached) >= mem::kPhysicalSize) return false;
    return R32(block) == kPlaced || R32(block) == kInPlace;
}

uint32_t Known(uint32_t list, uint32_t count) {
    uint32_t known = 0;
    for (uint32_t i = 0; i < count; i++) known += Is(R32(list + i * 4));
    return known;
}

void Begin(uint32_t list, uint32_t count, uint32_t known) {
    g_city = {.list = list, .count = count, .first = R32(list), .known = known};
    float least[2] = {1e9f, 1e9f}, most[2] = {-1e9f, -1e9f};
    for (uint32_t i = 0; i < count; i++) {
        uint32_t block = R32(list + i * 4);
        if (!Is(block)) continue;
        if (G<uint8_t>(block + kPhases) & (kSolidPhases[0] | kSolidPhases[1])) g_city.left.push_back(block);
        if (!Placed(block)) continue;
        for (uint32_t k = 0; k < 2; k++) {
            float at = GF(block + kMatrix + 0x24 + k * 8);
            least[k] = std::min(least[k], at);
            most[k] = std::max(most[k], at);
        }
    }
    if (least[0] > most[0]) g_city.left.clear();
    float rows[12] = {(least[0] + most[0]) / 2, (least[1] + most[1]) / 2,
                      std::max(most[0] - least[0], most[1] - least[1]) + 2 * kMargin};
    if (!g_city.left.empty()) Post(kBegin, rows);
}

// of the render thread
bool g_taking = false;
float g_rows[12];
Job g_job;
uint32_t g_begun = 0;  // cities, the last of them that of now
gpu::Picture* g_picture = nullptr;
uint32_t g_pictured = 0;  // the city it shows
city_shape::Land g_land{};

}  // namespace

namespace city_shape {

void Gather(X86Context& ctx) {
    uint32_t city = R32(kCity), blocks = city ? R32(city + kBlocks) : 0;
    uint32_t list = blocks ? R32(blocks + kList) : 0, count = blocks ? R32(blocks + kCount) : 0;
    if (!list || !count || count > kMost) return;
    uint32_t known = Known(list, count);
    if (list != g_city.list || count != g_city.count || R32(list) != g_city.first || known != g_city.known)
        Begin(list, count, known);
    if (g_city.done || g_city.left.empty()) return;

    // some of the game's drawing is written as commands, which must come before and after ours in their order
    CallGuest(ctx, kMakeSpace, {});
    g_gathering = true;
    uint32_t taken = 0;
    size_t looks = std::min<size_t>(g_city.left.size(), 512);
    for (size_t i = 0; i < looks && taken < kAFrame && !g_city.left.empty(); i++) {
        if (g_city.next >= g_city.left.size()) g_city.next = 0;
        uint32_t block = g_city.left[g_city.next];
        if (!Loaded(block)) {
            g_city.next++;
            continue;
        }
        g_city.left[g_city.next] = g_city.left.back();
        g_city.left.pop_back();
        for (uint32_t phase : kSolidPhases) {
            if (!(G<uint8_t>(block + kPhases) & phase)) continue;
            ctx.ecx = block;
            CallGuest(ctx, R32(R32(block) + kDraw), {phase});
            CallGuest(ctx, kMakeSpace, {});
        }
        taken++;
    }
    g_gathering = false;
    if (taken) Post(kPause);
    g_city.idle = taken ? 0 : g_city.idle + 1;
    if (g_city.left.empty() || g_city.idle >= kSettled) {
        g_city.done = true;
        Post(kAll);
    }
}

void BeforeDraw() {
    if (!g_gathering) return;
    float rows[12];
    for (uint32_t k = 0; k < 12; k++) rows[k] = GF(kDrawnWith + k * 4);
    Post(kPlace, rows);
}

void Command(const float* values, uint32_t count) {
    if (count != sizeof(Sent) / sizeof(float)) return;
    Order order = Order(int(values[0]));
    g_taking = order == kPlace;
    if (g_taking) std::memcpy(g_rows, values + 1, sizeof(g_rows));
    if (order == kPlace) return;
    g_job.order = order;
    if (order == kBegin) {
        g_job.corners.clear();
        g_begun++;
    }
    g_job.city = g_begun;
    g_job.land = {.middle = {values[1], values[2]}, .size = values[3]};
    Do(std::move(g_job));
    g_job = {};
}

bool Take(const gpu::State& state, const gpu::Assembled& geometry) {
    if (!g_taking) return false;
    static ray_mesh::Mesh mesh;
    // glass, leaves and railings let the light through
    uint32_t flags = 0;
    float hole = 0;
    if (!ray_mesh::Solid(state, flags, hole) || (flags & rays::kSeeThrough)) return true;
    if (!ray_mesh::Key(geometry, nullptr) || !ray_mesh::Read(geometry, nullptr, mesh)) return true;
    for (uint32_t i : mesh.triangles) {
        const float* p = mesh.vertices[i].place;
        Point& to = g_job.corners.emplace_back();
        for (size_t k = 0; k < 3; k++)
            to[k] = p[0] * g_rows[k] + p[1] * g_rows[3 + k] + p[2] * g_rows[6 + k] + g_rows[9 + k];
    }
    return true;
}

gpu::Picture* Heights(gpu::RenderContext& context, Land& land, uint32_t& city) {
    if (!g_picture || g_pictured != g_begun) {
        std::lock_guard lock(g_lock);
        if (g_heights.empty() || g_finished_city != g_begun) return nullptr;
        if (g_picture) context.ReleasePicture(g_picture);
        g_picture = context.MakePicture(kSide, kSide, DXGI_FORMAT_R16_FLOAT, g_heights.data(), kSide * 2);
        g_land = g_finished;
        g_pictured = g_begun;
    }
    land = g_land;
    city = g_pictured;
    return g_picture;
}

void Reset() { g_picture = nullptr; }

}  // namespace city_shape
