// The executable's way into the game code, a shared object opened at run time: each recompiled function it calls is a jump
// through an address of the section x86_imports (cmake/linux_imports.awk), looked up here by name
#include <dlfcn.h>

#include "core/log.h"
#include "linux/code_imports.h"

namespace {
struct Import {
    const char* name;
    void* address;
};
}  // namespace

extern "C" {
__attribute__((weak, visibility("hidden"))) extern Import __start_x86_imports[];
__attribute__((weak, visibility("hidden"))) extern Import __stop_x86_imports[];
}

bool code_imports::Fill(void* code) {
    size_t count = 0;
    for (Import* i = __start_x86_imports; i != __stop_x86_imports; i++, count++) {
        i->address = dlsym(code, i->name);
        if (i->address) continue;
        LOGE("the game code has no %s", i->name);
        return false;
    }
    LOGI("game code: %zu functions called from here", count);
    return true;
}
