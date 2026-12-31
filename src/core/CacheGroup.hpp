#pragma once
// Which processors share a cache.
//
// Some CPUs consist of several chips with a third level cache each. Threads that work on the same objects are nearly
// twice as fast when they are all on the same one: otherwise the objects travel between the chips all the time.
#include <Geode/Geode.hpp>

#include <vector>

namespace ruby {

/// The processors with the largest third level cache, as a mask. 0 if there is only one such cache.
inline KAFFINITY largestCacheGroup() {
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationCache, nullptr, &size);
    if (size == 0) return 0;
    std::vector<char> data(size);
    if (!GetLogicalProcessorInformationEx(RelationCache, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(data.data()), &size)) return 0;
    DWORD_PTR allowed = 0, system = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system);
    KAFFINITY best = 0;
    DWORD bestSize = 0;
    int groups = 0;
    for (DWORD offset = 0; offset < size;) {
        auto const* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX const*>(&data[offset]);
        offset += info->Size;
        if (info->Relationship != RelationCache || info->Cache.Level != 3 || info->Cache.GroupMask.Group != 0) continue;
        KAFFINITY const usable = info->Cache.GroupMask.Mask & allowed;
        if (!usable) continue;
        ++groups;
        if (info->Cache.CacheSize > bestSize) {
            bestSize = info->Cache.CacheSize;
            best = usable;
        }
    }
    return groups > 1 ? best : 0;
}

inline int countProcessors(KAFFINITY mask) { return static_cast<int>(__popcnt64(mask)); }

}  // namespace ruby
