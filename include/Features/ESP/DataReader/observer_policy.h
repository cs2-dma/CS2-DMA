#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace esp::data
{
    using ObserverReadBytes = std::conditional_t<sizeof(unsigned long) == 4, unsigned long, uint32_t>;
    struct ObserverOffsets {
        ptrdiff_t observerPawn = 0, basePawn = 0, playerPawn = 0;
        ptrdiff_t services = 0, mode = 0, target = 0;
    };

    struct ObserverSample {
        uintptr_t controller = 0, pawn = 0, services = 0, confirmedServices = 0;
        uint32_t handles[3] = {};
        ObserverReadBytes handleBytes[3] = {};
        uint32_t selected = 0, confirmedHandle = 0, target = 0;
        ObserverReadBytes modeBytes = 0, targetBytes = 0;
        ObserverReadBytes confirmedServicesBytes = 0, confirmedHandleBytes = 0;
        uint8_t mode = 0;
        bool resolved = false;
    };

    struct ObserverPawnCandidate {
        uint32_t handle = 0;
        uintptr_t pawn = 0;
        ObserverReadBytes pawnBytes = 0;
        uintptr_t services = 0;
        ObserverReadBytes servicesBytes = 0;
    };

    struct ObserverState {
        uintptr_t controller = 0;
        uint32_t pawnHandle = 0, target = 0;
        uint8_t mode = 0;
        uint64_t sampleUs = 0;
    };

    inline bool IsObserverHandle(uint32_t handle) noexcept
    {
        const auto index = handle & 0x7FFFu;
        return handle != 0 && handle != 0xFFFFFFFFu && index != 0 && index != 0x7FFFu;
    }

    inline bool IsFollowingObserver(uint8_t mode) noexcept
    {
        return mode == 2u || mode == 3u;
    }

    inline bool IsObserverStateFresh(const ObserverState& state,
        uintptr_t controller, uint64_t nowUs) noexcept
    {
        return controller != 0 && state.controller == controller && state.sampleUs != 0 &&
            nowUs >= state.sampleUs && nowUs - state.sampleUs <= 250000u;
    }

    template<size_t N, class Queue, class Execute, class ResolveBatch, class ValidPointer>
    void ReadObserverBatch(ObserverSample (&samples)[N], const ObserverOffsets& offsets,
        Queue queue, Execute execute, ResolveBatch resolveBatch, ValidPointer validPointer)
    {
        if (offsets.services <= 0 || offsets.mode <= 0 || offsets.target <= 0)
            return;
        const ptrdiff_t handleOffsets[] = {offsets.observerPawn, offsets.basePawn, offsets.playerPawn};
        bool queued = false;
        for (auto& sample : samples) {
            if (!validPointer(sample.controller))
                continue;
            for (size_t field = 0; field < 3; ++field) {
                if (handleOffsets[field] <= 0)
                    continue;
                queue(sample.controller + handleOffsets[field], &sample.handles[field],
                    sizeof(uint32_t), &sample.handleBytes[field]);
                queued = true;
            }
        }
        if (!queued)
            return;
        execute();
        queued = false;
        ObserverPawnCandidate pawns[N][3]{};
        for (size_t i = 0; i < N; ++i) {
            auto& sample = samples[i];
            if (!validPointer(sample.controller))
                continue;
            bool complete = true, foundHandle = false;
            for (size_t field = 0; field < 3; ++field) {
                if (handleOffsets[field] <= 0)
                    continue;
                if (sample.handleBytes[field] != sizeof(uint32_t)) {
                    complete = false;
                    continue;
                }
                const auto handle = sample.handles[field];
                if (!IsObserverHandle(handle))
                    continue;
                foundHandle = true;
                bool duplicate = false;
                for (size_t earlier = 0; earlier < field; ++earlier)
                    duplicate |= pawns[i][earlier].handle == handle;
                if (!duplicate) {
                    pawns[i][field].handle = handle;
                    queued = true;
                }
            }
            sample.resolved = complete && !foundHandle;
        }
        if (!queued)
            return;
        resolveBatch(pawns);
        queued = false;
        for (auto& row : pawns) {
            for (auto& candidate : row) {
                if (candidate.pawnBytes != sizeof(uintptr_t) || !validPointer(candidate.pawn))
                    continue;
                queue(candidate.pawn + offsets.services, &candidate.services,
                    sizeof(uintptr_t), &candidate.servicesBytes);
                queued = true;
            }
        }
        if (!queued)
            return;
        execute();
        queued = false;
        for (size_t i = 0; i < N; ++i) {
            auto& sample = samples[i];
            size_t field = 0;
            while (field < 3 && (pawns[i][field].servicesBytes != sizeof(uintptr_t) ||
                   !validPointer(pawns[i][field].services)))
                ++field;
            if (field == 3)
                continue;
            sample.selected = static_cast<uint32_t>(field);
            sample.pawn = pawns[i][field].pawn;
            sample.services = pawns[i][field].services;
            queue(sample.services + offsets.mode, &sample.mode, sizeof(uint8_t), &sample.modeBytes);
            queue(sample.services + offsets.target, &sample.target, sizeof(uint32_t), &sample.targetBytes);
            queue(sample.pawn + offsets.services, &sample.confirmedServices,
                sizeof(uintptr_t), &sample.confirmedServicesBytes);
            queue(sample.controller + handleOffsets[sample.selected], &sample.confirmedHandle,
                sizeof(uint32_t), &sample.confirmedHandleBytes);
            queued = true;
        }
        if (!queued)
            return;
        execute();
        for (auto& sample : samples) {
            if (sample.modeBytes != sizeof(uint8_t) || sample.targetBytes != sizeof(uint32_t) ||
                sample.confirmedServicesBytes != sizeof(uintptr_t) ||
                sample.confirmedHandleBytes != sizeof(uint32_t))
                continue;
            sample.resolved = sample.services == sample.confirmedServices &&
                sample.handles[sample.selected] == sample.confirmedHandle && sample.mode < 5u;
        }
    }

    inline uint32_t SelectWatchedObserverHandle(bool localDead, const ObserverState* localObserver,
        uint32_t rosterPawn, uint32_t controllerPawn) noexcept
    {
        if (localDead)
            return localObserver && IsFollowingObserver(localObserver->mode) &&
                IsObserverHandle(localObserver->target) ? localObserver->target : 0u;
        return IsObserverHandle(rosterPawn) ? rosterPawn :
            (IsObserverHandle(controllerPawn) ? controllerPawn : 0u);
    }

    inline void CommitObserverSample(ObserverState& state, const ObserverSample& sample,
        uint64_t nowUs) noexcept
    {
        if (state.controller != sample.controller)
            state = {};
        if (sample.resolved) {
            state = {sample.controller, sample.handles[sample.selected], sample.target, sample.mode, nowUs};
        } else if (!IsObserverStateFresh(state, sample.controller, nowUs)) {
            state = {};
        }
    }
}
