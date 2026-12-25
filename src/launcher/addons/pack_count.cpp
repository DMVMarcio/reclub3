#include "launcher/addons/pack_count.h"

#include <filesystem>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/texture_packs.h"
#include "gpu/texturedumper.h"

namespace fs = std::filesystem;

namespace launcher::pack_count {

namespace {

struct Held {
    std::unordered_set<uint64_t> keys;
    uint64_t bytes = 0;
};
std::mutex g_lock;
std::map<std::string, Held> g_held;
std::map<std::string, Count> g_counts;
uint32_t g_run = 0;  // a count started before the last one was asked for is dropped

Held Read(const fs::path& folder) {
    Held held;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
        if (const auto uses = gpu::texturedumper::UsesOf(it->path()); !uses.empty()) {
            for (const auto& use : uses) held.keys.insert(use.key);
            held.bytes += it->file_size(ec);
        }
    return held;
}

void SortLocked(const std::vector<std::pair<std::string, bool>>& order) {
    g_counts.clear();
    std::unordered_set<uint64_t> taken;
    for (const auto& [folder, on] : order) {
        auto found = g_held.find(folder);
        if (found == g_held.end()) continue;
        const Held& held = found->second;
        Count& count = g_counts[folder];
        count = {uint32_t(held.keys.size()), held.bytes, 0};
        if (!on) continue;
        for (uint64_t key : held.keys) count.hidden += !taken.insert(key).second;
    }
}

std::vector<std::pair<std::string, bool>> Order() {
    std::vector<std::pair<std::string, bool>> out;
    for (const texture_packs::Pack& pack : texture_packs::All()) out.emplace_back(pack.folder, pack.on);
    return out;
}

}  // namespace

void Look() {
    std::vector<std::pair<std::string, fs::path>> folders;
    for (const texture_packs::Pack& pack : texture_packs::All())
        folders.emplace_back(pack.folder, texture_packs::Of(pack));
    std::lock_guard lock(g_lock);
    std::thread([folders = std::move(folders), order = Order(), run = ++g_run] {
        std::map<std::string, Held> held;
        for (const auto& [name, folder] : folders) held[name] = Read(folder);
        std::lock_guard inner(g_lock);
        if (run != g_run) return;
        g_held = std::move(held);
        SortLocked(order);
    }).detach();
}

void Sort() {
    std::lock_guard lock(g_lock);
    SortLocked(Order());
}

bool Get(const std::string& folder, Count& out) {
    std::lock_guard lock(g_lock);
    auto found = g_counts.find(folder);
    if (found == g_counts.end()) return false;
    out = found->second;
    return true;
}

}  // namespace launcher::pack_count
