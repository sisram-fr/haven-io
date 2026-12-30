// haven-io: plugged in or on battery, from the battery voltage (see power_source.h).
#include "core/power_source.h"

bool PowerSourceEstimator::add(uint16_t millivolts) {
    sum_ += millivolts;
    if (++sumCount_ < SAMPLES_PER_POINT && pointCount_ > 0) {
        if (millivolts >= ON_USB_MV) external_ = true;
        return external_;
    }
    // A new point (the first one at once, then one per minute), oldest dropped when full.
    const auto point = static_cast<uint16_t>(sum_ / sumCount_);
    sum_ = 0;
    sumCount_ = 0;
    if (pointCount_ == HISTORY) {
        for (size_t i = 1; i < HISTORY; ++i) points_[i - 1] = points_[i];
        --pointCount_;
    }
    points_[pointCount_++] = point;
    external_ = decide(millivolts);
    return external_;
}

bool PowerSourceEstimator::decide(uint16_t millivolts) const {
    if (millivolts >= ON_USB_MV) return true;
    const uint16_t last = points_[pointCount_ - 1];
    // Newest to oldest: the first point far enough from the last one tells the direction.
    for (size_t i = pointCount_ - 1; i-- > 0;) {
        if (points_[i] + MOVE_MV <= last) return true;    // it went up: charging
        if (points_[i] >= last + MOVE_MV) return last >= FULL_REST_MV && external_;  // down: on battery
    }
    if (last < LOW_MV && pointCount_ >= LOW_MIN_POINTS) return false;
    return external_;
}
