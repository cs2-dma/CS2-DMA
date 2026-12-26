#pragma once

#include <algorithm>
#include <cmath>

namespace ui::debug_display
{
    class MetricAnimation {
    public:
        void Reset(float value) noexcept { displayed_ = filtered_ = target_ = value; }
        void SetTarget(float target) noexcept { target_ = target; }

        void Advance(float deltaSeconds, float tauSeconds) noexcept
        {
            if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f)
                return;
            if (tauSeconds <= 0.0f ||
                (std::abs(target_ - displayed_) < 0.005f && std::abs(target_ - filtered_) < 0.005f)) {
                Reset(target_);
                return;
            }
            const float step = (std::min)(deltaSeconds, 0.05f) / tauSeconds;
            const float weight = -std::expm1(-step);
            const float carry = step * (1.0f - weight);
            displayed_ += (filtered_ - displayed_) * carry +
                (target_ - displayed_) * (std::max)(0.0f, weight - carry);
            filtered_ += (target_ - filtered_) * weight;
        }

        [[nodiscard]] float Value() const noexcept { return displayed_; }

    private:
        float displayed_ = 0.0f;
        float filtered_ = 0.0f;
        float target_ = 0.0f;
    };
}
