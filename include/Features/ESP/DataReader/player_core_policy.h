#pragma once

#include "Features/ESP/esp.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace esp::data
{
    using PlayerTeamSample = uint8_t; // C_BaseEntity::m_iTeamNum; next field is spawn flags.
    static_assert(sizeof(PlayerTeamSample) == 1);
    inline constexpr uint64_t kPendingLocalTeamSwitchWindowUs = 1500000u;
    inline constexpr uint64_t kLocalTeamSwitchEdgeCooldownUs = 2000000u;
    inline constexpr uint64_t kPlayerCoreInitialBatchHoldUs = 150000u;

    enum class PlayerCoreBatchDecision : uint8_t
    {
        Hold = 0,
        Coherent,
        Degraded,
    };

    inline PlayerCoreBatchDecision SelectPlayerCoreBatchDecision(
        int resolvedSlots,
        int plausibleSlots,
        uint64_t partialSinceUs,
        uint64_t lastAcceptedUs,
        uint64_t nowUs) noexcept
    {
        if (resolvedSlots <= 0)
            return PlayerCoreBatchDecision::Hold;
        if (plausibleSlots >= resolvedSlots)
            return PlayerCoreBatchDecision::Coherent;

        // Read failures belong to individual slots, not to their healthy peers.
        // A population ratio must never freeze valid records indefinitely.
        if (plausibleSlots <= 0 ||
            partialSinceUs == 0 ||
            nowUs < partialSinceUs) {
            return PlayerCoreBatchDecision::Hold;
        }

        // Once a coherent batch has been accepted, commit the valid portion
        // immediately. Per-slot continuity protects the missing records; a
        // global hold would unnecessarily freeze every player in the frame.
        if (lastAcceptedUs != 0)
            return PlayerCoreBatchDecision::Degraded;

        return (nowUs - partialSinceUs) >= kPlayerCoreInitialBatchHoldUs
            ? PlayerCoreBatchDecision::Degraded
            : PlayerCoreBatchDecision::Hold;
    }

    struct PlayerCoreReadCompletion
    {
        uint32_t healthBytes = 0;
        uint32_t armorBytes = 0;
        uint32_t lifeStateBytes = 0;
        uint32_t positionBytes = 0;
        bool teamReadRequired = false;
        uint32_t teamBytes = 0;
    };

    struct CoreVitalReadLayout
    {
        bool coalesced = false;
        std::ptrdiff_t baseOffset = 0;
        size_t spanBytes = 0;
        size_t healthDelta = 0;
        size_t lifeStateDelta = 0;
    };

    inline CoreVitalReadLayout ResolveCoreVitalReadLayout(
        std::ptrdiff_t healthOffset,
        std::ptrdiff_t lifeStateOffset,
        size_t maximumSpanBytes = 64u) noexcept
    {
        if (healthOffset <= 0 || lifeStateOffset <= 0 || maximumSpanBytes == 0u)
            return {};
        if (healthOffset > (std::numeric_limits<std::ptrdiff_t>::max)() -
                               static_cast<std::ptrdiff_t>(sizeof(int)) ||
            lifeStateOffset > (std::numeric_limits<std::ptrdiff_t>::max)() -
                                  static_cast<std::ptrdiff_t>(sizeof(uint8_t))) {
            return {};
        }

        const std::ptrdiff_t baseOffset =
            healthOffset < lifeStateOffset ? healthOffset : lifeStateOffset;
        const std::ptrdiff_t healthEnd =
            healthOffset + static_cast<std::ptrdiff_t>(sizeof(int));
        const std::ptrdiff_t lifeStateEnd =
            lifeStateOffset + static_cast<std::ptrdiff_t>(sizeof(uint8_t));
        const std::ptrdiff_t endOffset =
            healthEnd > lifeStateEnd ? healthEnd : lifeStateEnd;
        if (endOffset <= baseOffset)
            return {};

        const auto spanBytes = static_cast<size_t>(endOffset - baseOffset);
        if (spanBytes > maximumSpanBytes)
            return {};

        return {
            true,
            baseOffset,
            spanBytes,
            static_cast<size_t>(healthOffset - baseOffset),
            static_cast<size_t>(lifeStateOffset - baseOffset),
        };
    }

    inline bool DecodeCoreVitalRead(const CoreVitalReadLayout& layout,
        const uint8_t* bytes, size_t capacity, size_t bytesRead,
        int& health, uint8_t& lifeState) noexcept
    {
        if (!layout.coalesced || !bytes || layout.spanBytes > capacity ||
            bytesRead != layout.spanBytes || layout.spanBytes < sizeof(int) ||
            layout.healthDelta > layout.spanBytes - sizeof(int) ||
            layout.lifeStateDelta >= layout.spanBytes)
            return false;
        std::memcpy(&health, bytes + layout.healthDelta, sizeof(health));
        std::memcpy(&lifeState, bytes + layout.lifeStateDelta, sizeof(lifeState));
        return true;
    }

    inline uint16_t PlayerCoreMissingFields(const PlayerCoreReadCompletion& read) noexcept
    {
        return (read.healthBytes != sizeof(int) ? 1u : 0u) |
               (read.armorBytes != sizeof(int) ? 2u : 0u) |
               (read.lifeStateBytes != sizeof(uint8_t) ? 4u : 0u) |
               (read.positionBytes != sizeof(Vector3) ? 8u : 0u) |
               (read.teamReadRequired && read.teamBytes != sizeof(PlayerTeamSample) ? 16u : 0u);
    }

    inline bool IsPlayerCoreReadComplete(const PlayerCoreReadCompletion& read)
    {
        return PlayerCoreMissingFields(read) == 0u;
    }

    enum class CoreRejectionReason : uint16_t { None, Team, Health, Armor, LifeState, Position };

    inline const char* CoreRejectionReasonName(CoreRejectionReason reason) noexcept
    {
        switch (reason) {
        case CoreRejectionReason::Team: return "core_invalid_team";
        case CoreRejectionReason::Health: return "core_invalid_health";
        case CoreRejectionReason::Armor: return "core_invalid_armor";
        case CoreRejectionReason::LifeState: return "core_invalid_life_state";
        case CoreRejectionReason::Position: return "core_invalid_position";
        default: return "core_invalid_unknown";
        }
    }

    inline CoreRejectionReason ResolveCoreRejectionReason(
        bool teamValid,
        int health,
        int armor,
        uint8_t lifeState,
        bool positionValid) noexcept
    {
        if (!teamValid) return CoreRejectionReason::Team;
        if (health < 0 || health > 500) return CoreRejectionReason::Health;
        if (armor < 0 || armor > 500) return CoreRejectionReason::Armor;
        if (lifeState > 2) return CoreRejectionReason::LifeState;

        // Dead and observer pawns may legitimately publish a zero origin. Their
        // completed health/life-state record is still coherent and must not
        // make the entire roster batch look unreadable.
        const bool alive = health > 0 && lifeState == 0;
        return alive && !positionValid ? CoreRejectionReason::Position : CoreRejectionReason::None;
    }

    inline bool IsPlayerCoreStatePlausible(bool teamValid, int health, int armor,
        uint8_t lifeState, bool positionValid) noexcept
    {
        return ResolveCoreRejectionReason(teamValid, health, armor, lifeState, positionValid) ==
            CoreRejectionReason::None;
    }

    inline uint64_t ElapsedSinceOrZero(uint64_t nowUs, uint64_t sinceUs)
    {
        return nowUs >= sinceUs ? nowUs - sinceUs : 0;
    }

    inline bool IsSamePendingLocalTeamSwitch(
        int pendingFrom,
        int currentFrom,
        int pendingTo,
        int currentTo,
        uint64_t pendingSinceUs,
        uint64_t nowUs)
    {
        return pendingFrom == currentFrom &&
               pendingTo == currentTo &&
               pendingSinceUs > 0 &&
               nowUs >= pendingSinceUs &&
               (nowUs - pendingSinceUs) <= kPendingLocalTeamSwitchWindowUs;
    }

    inline bool IsNewLocalTeamSwitchEdge(
        uint64_t lastHandledUs,
        int lastHandledFrom,
        int currentFrom,
        int lastHandledTo,
        int currentTo,
        uint64_t nowUs)
    {
        return lastHandledUs == 0 ||
               nowUs <= lastHandledUs ||
               (nowUs - lastHandledUs) > kLocalTeamSwitchEdgeCooldownUs ||
               lastHandledFrom != currentFrom ||
               lastHandledTo != currentTo;
    }

    inline esp::SubsystemHealthState EvaluatePlayerCoreHealth(
        bool engineInGame,
        int resolvedSlots,
        int plausibleSlots,
        bool recoveredScatterFailure,
        bool hardFailure)
    {
        if (!engineInGame || resolvedSlots <= 0)
            return esp::SubsystemHealthState::Unknown;
        if (hardFailure || plausibleSlots <= 0)
            return esp::SubsystemHealthState::Failed;
        if (recoveredScatterFailure ||
            plausibleSlots < resolvedSlots) {
            return esp::SubsystemHealthState::Degraded;
        }
        return esp::SubsystemHealthState::Healthy;
    }

}
