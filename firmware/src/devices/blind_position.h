// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: getTravelTime (never called) removed.
// Modified by sqidram (2026) for Haven-io: separate opening and closing times.
#ifndef IOHC_BLIND_POSITION_H
#define IOHC_BLIND_POSITION_H

#include <stdint.h>

namespace IOHC {
    class BlindPosition {
    public:
        explicit BlindPosition(uint32_t travelTimeSec = 0);  // same time both ways

        // haven-io: a blind often goes down faster than up (its weight helps).
        void setTravelTimes(uint32_t openSec, uint32_t closeSec);

        void startOpening();
        void startClosing();
        void stop();
        void update();

        float getPosition() const;
        bool isMoving() const;
        void setPosition(float pos);

    private:
        enum class State { Idle, Opening, Closing };
        State state;
        uint32_t openTime;   // seconds to open fully
        uint32_t closeTime;  // seconds to close fully
        uint64_t lastUpdateUs;
        float position; // 0..100
    };
}

#endif // IOHC_BLIND_POSITION_H
