#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace esp::render {
    // Count every draw attempt, including gaps shorter than a diagnostics poll.
    // From NoLivePlayers onward the values follow progress through the player loop.
    enum class PlayerFrame {
        InactiveScene, Disabled, NoViewport, NoSnapshot, SceneChanged, StaleSnapshot,
        NoDrawList, NoView, NoLivePlayers, Filtered, StalePlayers, NotProjected,
        NoGeometry, Submitted, Count
    };
    inline constexpr std::array kPlayerFrameNames{
        "inactive_scene", "disabled", "no_viewport", "no_snapshot", "scene_changed", "stale_snapshot",
        "no_draw_list", "no_view", "no_live_players", "filtered", "stale_players", "not_projected",
        "no_geometry", "submitted"
    };
    static_assert(kPlayerFrameNames.size() == static_cast<std::size_t>(PlayerFrame::Count));
    inline std::array<std::atomic<uint64_t>, kPlayerFrameNames.size()> playerFrames{};
    // Independent of the outcome: a valid cached projection may still be used.
    inline std::atomic<uint64_t> rejectedProjectionFrames{0};

    inline void RecordPlayerFrame(PlayerFrame outcome) noexcept {
        playerFrames[static_cast<std::size_t>(outcome)].fetch_add(1, std::memory_order_relaxed);
    }
}

namespace esp {
    class EspRenderer {
    public:
        EspRenderer() = default;
        ~EspRenderer() = default;

        void Draw();
    };
}
