#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <thread>
#include <vector>

// Work on each of a list at once, a thread for each part of the processor. Returns when all of it is done.
namespace parallel {

template <class T, class Work>
void Each(std::vector<T>& list, const Work& work) {
    std::atomic<size_t> next = 0;
    const auto take = [&] {
        for (size_t i; (i = next++) < list.size();) work(list[i]);
    };
    const size_t most = std::min<size_t>(list.size(), std::max(1u, std::thread::hardware_concurrency()));
    std::vector<std::jthread> others;
    for (size_t i = 1; i < most; i++) others.emplace_back(take);
    take();
}

}  // namespace parallel
