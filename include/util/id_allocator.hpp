#pragma once

#include "macro.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace rmRenderer
{
    /// @brief A simple ID allocator that generates unique IDs and allows for reuse of released IDs.
    /// The class will generate sequential IDs starting from 1 (0 is reserved as InvalidId). 
    /// When an ID is released, it is added to a free list for future reuse.
    class IdAllocator
    {
    public:
        using Id = uint64_t;

        static constexpr Id InvalidId = 0;

        IdAllocator() = default;

        IdAllocator(const IdAllocator&) = delete;
        IdAllocator& operator=(const IdAllocator&) = delete;

        IdAllocator(IdAllocator&&) noexcept = default;
        IdAllocator& operator=(IdAllocator&&) noexcept = default;

        [[nodiscard]] Id allocate()
        {
            if (!freeIds.empty())
            {
                const Id id = freeIds.back();
                freeIds.pop_back();
                return id;
            }

            if (nextId == InvalidId || nextId == std::numeric_limits<Id>::max())
            {
                LOG_WARN("IdAllocator: No more IDs available");
                return InvalidId;
            }

            return nextId++;
        }

        void release(Id id)
        {
            if (id == InvalidId)
            {
                LOG_WARN("IdAllocator: Attempted to release an invalid ID");
                return;
            }

#ifndef NDEBUG
            if (!owns(id) || isFree(id))
            {
                // Invalid id or double-free. In your project you can replace this
                // with RM_ASSERT(false, "...");
                LOG_WARN("IdAllocator: Attempted to release an invalid ID");
                return;
            }
#endif

            freeIds.push_back(id);
        }

        // check if the allocator owns the given ID (i.e. it is within the valid range)
        [[nodiscard]] bool owns(Id id) const
        {
            return id != InvalidId && id < nextId;
        }

        // check if the given ID is currently free (i.e. it has been released and is available for reuse)
        [[nodiscard]] bool isFree(Id id) const
        {
            return std::find(freeIds.begin(), freeIds.end(), id) != freeIds.end();
        }

        void reset()
        {
            nextId = 1;
            freeIds.clear();
        }

    private:
        Id nextId = 1;
        std::vector<Id> freeIds;
    };
}
