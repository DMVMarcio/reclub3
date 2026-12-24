// Disc files
#include "xdk/hle.h"

using namespace kernel;

// XGetFilePhysicalSortKey, stdcall(file handle): where the file lies on the disc. The game's streaming orders its
// reads by it to spare the drive's head, which a PC's disk does not need, so every file gets the same place. The
// library's own body reads the console file system's structures behind the handle.
X86_FUNC(sub_00017A60) { Return(ctx, 0, 1); }
