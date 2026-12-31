#include "raytracing/pass.h"

#include <chrono>
#include <cstring>
#include <future>
#include <map>
#include <utility>

namespace rays {

struct Passes::Parts {
    Card* card;
    struct Entry {
        std::future<std::shared_ptr<void>> coming;
        std::shared_ptr<void> pipeline;
    };
    std::map<std::pair<const std::string*, std::string>, Entry> entries;

    void* Find(const Pass& pass) {
        auto [it, fresh] = entries.try_emplace({pass.hlsl, pass.ps});
        Entry& e = it->second;
        if (fresh) {
            e.coming = std::async(std::launch::async, [card = card, hlsl = *pass.hlsl, ps = std::string(pass.ps)] {
                return card->MakePipeline(hlsl, ps);
            });
        }
        if (e.coming.valid() && e.coming.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            e.pipeline = e.coming.get();
        return e.pipeline.get();
    }
};

Passes::Passes() = default;
Passes::~Passes() = default;

void Passes::Start(Card& card) {
    parts_ = std::make_unique<Parts>();
    parts_->card = &card;
}

void Passes::Stop() { parts_.reset(); }

bool Passes::Run(World& world, const Sent& records, const Pass& pass) {
    void* pipeline = parts_ ? parts_->Find(pass) : nullptr;
    if (!pipeline) return false;
    DrawInput input{.pipeline = pipeline, .records = records, .extra = records, .out = pass.out};
    void* to = world.Upload(pass.bytes, input.constants);
    if (!to) return false;
    std::memcpy(to, pass.constants, pass.bytes);
    if (pass.extra_bytes) {
        if (!(to = world.Upload(pass.extra_bytes, input.extra))) return false;
        std::memcpy(to, pass.extra, pass.extra_bytes);
    }
    for (int i = 0; i < 4; i++) {
        input.in[i] = pass.in[i];
        input.rect[i] = pass.rect[i];
    }
    parts_->card->Draw(input);
    return true;
}

}  // namespace rays
