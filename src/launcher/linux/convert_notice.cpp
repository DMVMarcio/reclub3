#include "launcher/convert_notice.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include "common/ps2/convert.h"
#include "common/utf8.h"
#include "launcher/words.h"
#include "linux/progress_window.h"

namespace launcher::convert_notice {

// the window stays on this thread, the program's first, which the other windows will be of: the work moves aside
void During(const std::function<void()>& work) {
    constexpr uint32_t kWorthIt = 150;  // files, about a second of work
    std::atomic<bool> over = false;
    std::thread beside([&] {
        work();
        over = true;
    });
    std::unique_ptr<ProgressWindow> window;
    while (!over) {
        const uint32_t all = ps2::g_progress.all, done = std::min<uint32_t>(ps2::g_progress.done, all);
        if (!window && all >= kWorthIt) window = std::make_unique<ProgressWindow>("ReClub 3");
        if (window && all) {
            const std::u16string text =
                utf8::To16(words::With(words::ModsPrepared, std::to_string(uint64_t(done) * 100 / all)));
            window->Show(std::wstring(text.begin(), text.end()), float(done) / float(all));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(window ? 100 : 5));
    }
    beside.join();
}

}  // namespace launcher::convert_notice
