// haven-io: the rules of the 1W blinds, without hardware (see remote_1w_logic.h).
#include "devices/remote_1w_logic.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace IOHC {
    namespace {
        constexpr float SAME_POSITION = 0.5f;   // percent: closer than this, the blind does not move
        constexpr float END_OF_TRAVEL = 0.5f;   // percent from 0 or 100: fully closed or open
        constexpr float PUBLISH_STEP = 1.0f;    // percent
    }

    MoveDecision moveTowards(float current, float target) {
        if (target > current + SAME_POSITION) return {BlindMovement::Opening, target, "OPENING"};
        if (target < current - SAME_POSITION) return {BlindMovement::Closing, target, "CLOSING"};
        return {BlindMovement::Idle, target, nullptr};
    }

    bool movementForButton(RemoteButton button, float current, int percent, MoveDecision &out) {
        switch (button) {
            case RemoteButton::Open: out = {BlindMovement::Opening, 100.0f, "OPENING"}; return true;
            case RemoteButton::Close: out = {BlindMovement::Closing, 0.0f, "CLOSING"}; return true;
            case RemoteButton::Stop: out = {BlindMovement::Idle, current, "STOP"}; return true;
            case RemoteButton::Position: out = moveTowards(current, static_cast<float>(percent)); return true;
            // Absolute: percent closed (the opposite of Position)
            case RemoteButton::Absolute: out = moveTowards(current, 100.0f - static_cast<float>(percent)); return true;
            default: return false;
        }
    }

    bool mainParameter(RemoteButton button, int percent, uint8_t out[2]) {
        switch (button) {
            case RemoteButton::Open: out[0] = 0x00; out[1] = 0x00; return true;
            case RemoteButton::Close: out[0] = 0xc8; out[1] = 0x00; return true;
            case RemoteButton::Stop: out[0] = 0xd2; out[1] = 0x00; return true;
            case RemoteButton::Vent: out[0] = 0xd8; out[1] = 0x03; return true;
            case RemoteButton::ForceOpen: out[0] = 0x64; out[1] = 0x00; return true;
            case RemoteButton::Position:
                out[0] = static_cast<uint8_t>((100 - percent) * 2);
                out[1] = 0x00;
                return true;
            case RemoteButton::Absolute: {
                const auto value = static_cast<uint16_t>(percent * 0x0200);
                out[0] = static_cast<uint8_t>(value >> 8);
                out[1] = static_cast<uint8_t>(value & 0xff);
                return true;
            }
            default: return false;
        }
    }

    CommandFrame commandFrame(bool typeZero, RemoteButton button) {
        if (typeZero && (button == RemoteButton::Mode1 || button == RemoteButton::Mode2)) return CommandFrame::Short13;
        if (typeZero && button == RemoteButton::Mode4) return CommandFrame::Long16;
        return CommandFrame::Standard14;
    }

    int percentFromText(const std::string &text) {
        return std::clamp(atoi(text.c_str()), 0, 100);
    }

    PositionStep followTarget(BlindMovement movement, float position, bool moving, float target) {
        PositionStep step{position, moving, false, false};
        if (target < 0.0f) return step;  // no target
        if ((movement == BlindMovement::Opening && position >= target) ||
            (movement == BlindMovement::Closing && position <= target)) {
            step.position = target;
            step.moving = false;
            step.arrived = true;
        }
        step.targetDone = !step.moving;
        return step;
    }

    const char *coverState(BlindMovement movement, bool moving, float position) {
        if (moving) return movement == BlindMovement::Opening ? "OPENING" : "CLOSING";
        if (movement == BlindMovement::Opening && position >= 100.0f - END_OF_TRAVEL) return "OPEN";
        if (movement == BlindMovement::Closing && position <= END_OF_TRAVEL) return "CLOSE";
        return "STOP";
    }

    bool positionChanged(float position, float last) {
        return std::fabs(position - last) >= PUBLISH_STEP;
    }

    bool shouldPublishPosition(float position, float lastPublished, bool moving) {
        return moving ? positionChanged(position, lastPublished) : position != lastPublished;
    }

    const char *buttonName(RemoteButton button) {
        switch (button) {
            case RemoteButton::Open: return "OPEN";
            case RemoteButton::Close: return "CLOSE";
            case RemoteButton::Stop: return "STOP";
            case RemoteButton::Vent: return "VENT";
            case RemoteButton::ForceOpen: return "FORCE";
            case RemoteButton::Position: return "POSITION";
            case RemoteButton::Absolute: return "ABSOLUTE";
            case RemoteButton::Pair: return "PAIR";
            case RemoteButton::Add: return "ADD";
            case RemoteButton::Remove: return "REMOVE";
            case RemoteButton::Mode1: return "MODE1";
            case RemoteButton::Mode2: return "MODE2";
            case RemoteButton::Mode4: return "MODE4";
        }
        return "UNKNOWN";
    }
}
