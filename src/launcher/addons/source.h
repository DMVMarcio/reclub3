#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

// What add-ons are read from: a folder or a .zip.
namespace launcher::source {

using Went = std::function<bool(uint64_t bytes)>;  // as they are copied; false gives it up

class Source {
public:
    struct File {
        std::filesystem::path name;  // with its folders, all inside: one that leads elsewhere is left out
        uint64_t size = 0;
        uint32_t index = 0;
    };
    virtual ~Source() = default;
    virtual std::vector<File> List() = 0;  // empty when it cannot be read
    virtual bool Copy(const File& file, const std::filesystem::path& to, const Went& went) = 0;
};

std::unique_ptr<Source> Open(const std::filesystem::path& path);
bool IsZip(const std::filesystem::path& path);  // by its name

}  // namespace launcher::source
