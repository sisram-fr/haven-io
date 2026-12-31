// haven-io: the rules of the 1W blinds, without hardware (tested on the PC): what a button does to
// the blind, the radio value of a button, the frame shape, when the blind has arrived, the state
// sent to Home Assistant, when to publish or save the position. devices/remote_1w.cpp applies
// them (radio, MQTT, screen, files).
#ifndef IOHC_REMOTE_1W_LOGIC_H
#define IOHC_REMOTE_1W_LOGIC_H

#include <cstdint>
#include <string>

namespace IOHC {
    enum class RemoteButton {
        Pair,
        Add,
        Remove,
        Open,
        Close,
        Stop,
        Vent,
        ForceOpen,
        Position,
        Absolute,
        Mode1, Mode2, Mode4  // haven-io: no Mode3 (security note F5f: it only sent "open")
    };

    enum class BlindMovement { Idle, Opening, Closing };

    // What to do with the position estimate: move (or stop), the target position (0 = closed,
    // 100 = open) and the state to announce to Home Assistant (nullptr: none).
    struct MoveDecision {
        BlindMovement movement = BlindMovement::Idle;
        float target = -1.0f;
        const char *announce = nullptr;
    };

    // Towards a position: no move for a difference under half a percent.
    MoveDecision moveTowards(float current, float target);

    // Open, Close, Stop, Position and Absolute (percent: the value given with the last two).
    // False for the other buttons: they do not change the estimate.
    bool movementForButton(RemoteButton button, float current, int percent, MoveDecision &out);

    // "Main parameter" of a 0x00 command (2 bytes). False for the buttons without one.
    // Position: "io" scale, 0 = open ... 200 = closed. Absolute: percent x 0x0200.
    bool mainParameter(RemoteButton button, int percent, uint8_t out[2]);

    // Shape of the command frame: Mode1/Mode2 (0x01, 13 bytes) and Mode4 (0x00, 16 bytes) on a
    // remote of type 0; the usual 0x00 command (14 bytes) otherwise.
    enum class CommandFrame { Short13, Long16, Standard14 };
    CommandFrame commandFrame(bool typeZero, RemoteButton button);

    // Percentage typed after the device ("position <device> 40"), kept between 0 and 100.
    int percentFromText(const std::string &text);

    // One step of the position follow-up: the blind reached its target (position set to the
    // target, stopped, target forgotten), or not.
    struct PositionStep {
        float position;
        bool moving;
        bool arrived;      // set the position to the target and stop the estimate
        bool targetDone;   // forget the target (arrived, or stopped on the way)
    };
    PositionStep followTarget(BlindMovement movement, float position, bool moving, float target);

    // State for Home Assistant: OPENING / CLOSING while moving; once stopped, OPEN or CLOSE at
    // the end of the travel, STOP elsewhere.
    const char *coverState(BlindMovement movement, bool moving, float position);

    // A position is published, or saved, once it moved by 1 % or more.
    bool positionChanged(float position, float last);

    // Publish the position now? While moving: every 1 % (positionChanged). Once stopped: the
    // final position as soon as it differs (before: a last step under 1 % was never sent, and
    // Home Assistant kept 99 % for an open blind).
    bool shouldPublishPosition(float position, float lastPublished, bool moving);

    // Button name on the screen and in the log.
    const char *buttonName(RemoteButton button);
}

#endif // IOHC_REMOTE_1W_LOGIC_H
