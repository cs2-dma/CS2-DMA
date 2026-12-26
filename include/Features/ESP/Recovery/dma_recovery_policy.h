#pragma once

#include <cstdint>
#include <cstddef>
#include "app/Core/memory_address.h"
#include "Features/ESP/DataReader/scene_transition_policy.h"

namespace esp::recovery
{
    template<class Read>
    bool ReadRecoveryEngineState(Read&& read, uintptr_t engineBase,
        std::ptrdiff_t rootOffset, std::ptrdiff_t signOnOffset,
        std::ptrdiff_t maxClientsOffset, std::ptrdiff_t backgroundOffset)
    {
        if (!engineBase || rootOffset <= 0 || signOnOffset <= 0 ||
            maxClientsOffset <= 0 || backgroundOffset <= 0)
            return false;
        uintptr_t client = 0;
        if (!read(engineBase + rootOffset, &client, sizeof(client)))
            return false;
        if (client == 0)
            return true;
        if (!app::memory_address::IsLikelyGamePointer(client))
            return false;
        int32_t signOn = -1, maxClients = -1;
        uint8_t background = 0xFF;
        return read(client + signOnOffset, &signOn, sizeof(signOn)) &&
            read(client + maxClientsOffset, &maxClients, sizeof(maxClients)) &&
            read(client + backgroundOffset, &background, sizeof(background)) &&
            esp::data::IsCompleteEngineActivitySample(signOn, maxClients, background,
                sizeof(maxClients), sizeof(background));
    }

    inline constexpr uint32_t kDmaHardReinitializeFailureThreshold = 5;

    inline bool ShouldHardReinitializeDma(
        uint32_t consecutiveFailures,
        uint32_t threshold = kDmaHardReinitializeFailureThreshold)
    {
        return threshold > 0 && consecutiveFailures >= threshold;
    }
}
