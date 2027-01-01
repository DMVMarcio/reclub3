#include "common/usage_source.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "linux/graphics_card.h"

namespace usage {

namespace {

namespace fs = std::filesystem;

constexpr float kGiga = float(1 << 30);

double Number(const fs::path& file) {  // below 0 without one
    std::ifstream in(file);
    double value = -1;
    return in >> value ? value : -1;
}

// What the open drivers tell of the card in /sys: AMD's all of it, the others nothing of this, and then it stays unknown
class Linux final : public Source {
public:
    Linux() {
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator("/sys/class/drm", ec)) {
            const fs::path device = entry.path() / "device";
            // the one with the most memory, as the renderer takes the dedicated one
            if (const double all = Number(device / "mem_info_vram_total"); all > most_) most_ = all, device_ = device;
        }
        Processor();
    }
    void Memory(Reading& now) override {
        if (const double used = device_.empty() ? -1 : Number(device_ / "mem_info_vram_used"); used >= 0)
            now.memory = float(used) / kGiga;
    }
    void Loads(Reading& now) override {
        now.graphics = device_.empty() ? -1 : float(Number(device_ / "gpu_busy_percent"));
        now.processor = Processor();
    }

private:
    float Processor() {
        std::ifstream in("/proc/stat");
        std::string name;
        in >> name;
        // user, nice, system, idle, waiting for a disk, and the interrupts' two
        uint64_t all = 0, rest = 0, part;
        for (int i = 0; i < 8 && in >> part; i++) {
            all += part;
            if (i == 3 || i == 4) rest += part;
        }
        const float load = all > all_ ? 100 * (1 - float(rest - rest_) / float(all - all_)) : -1;
        all_ = all;
        rest_ = rest;
        return load;
    }

    fs::path device_;
    double most_ = 0;
    uint64_t all_ = 0, rest_ = 0;
};

}  // namespace

std::unique_ptr<Source> MakeSource(Reading& now) {
    const graphics_card::Card& card = graphics_card::Get();
    now.card = card.name;
    now.memory_all = float(card.memory) / kGiga;
    return std::make_unique<Linux>();
}

}  // namespace usage
