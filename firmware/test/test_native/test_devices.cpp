// haven-io: unit tests for the radio frames as text, the discovered objects, the devices heard,
// the remote map and system table files (in a fake file system, test/stubs/FS.h), the text
// scrolling of the screen, the radio send time of the last hour and the rules of the 1W blinds;
// discovery window and bounded table, files written without loss (security notes S4, F2, F5b, F5c).
#include <unity.h>
#include <array>
#include <string>
#include <vector>
#include <esp_timer.h>
#include <LittleFS.h>

// The remote map only asks the 1W list which blind an address or a name is: a small fake
// list replaces devices/remote_1w.h (radio, timers, MQTT).
#define IOHC_1W_DEVICE_H
#include "protocol/iohc_packet.h"
namespace IOHC {
    class iohcRemote1W {
    public:
        struct remote {
            address node{};
            std::string description;
        };
        static iohcRemote1W *getInstance() { static iohcRemote1W list; return &list; }
        std::vector<remote> getRemotes() const { return {{{0xa1, 0xb2, 0xc3}, "VELUX_1"}, {{0xd4, 0xe5, 0xf6}, "SALON"}}; }
    };
}

#include "../../src/protocol/iohc_packet.cpp"
#include "../../src/devices/iohc_object.cpp"
#include "../../src/devices/heard_devices.cpp"
#include "../../src/devices/remote_map.cpp"
#include "../../src/devices/system_table.cpp"
#include "../../src/display/text_scroller.cpp"
#include "../../src/radio/tx_airtime.cpp"
#include "../../src/devices/remote_1w_logic.cpp"
#include "../../src/core/safe_file.cpp"

// core/file_system.cpp needs the board: the same checks on the fake file system.
bool fileExists(const char *path) { return LittleFS.exists(path); }
void removeFile(const char *path) { LittleFS.remove(path); }

namespace {
    // A frame from its bytes in hex: header (control bytes, target, source, command) then data.
    IOHC::iohcPacket frame(const std::string &hexBytes) {
        IOHC::iohcPacket p;
        p.buffer_length = static_cast<uint8_t>(hexStringToBytes(hexBytes, p.payload.buffer, sizeof(p.payload.buffer)));
        return p;
    }

    bool has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

    std::array<uint8_t, 3> addr(uint8_t a, uint8_t b, uint8_t c) { return {a, b, c}; }
}

// --- Frames as text (protocol/iohc_packet) ---

void test_frame_1w_command() {
    // 1W (0x20), start and end, 23 bytes; to a roller shutter (type 2); command 0x00 with 14 bytes of data
    auto p = frame("f600000080123456000143c8000000" "0102" "aabbccddeeff");
    const std::string text = p.decode();
    TEST_ASSERT_TRUE(has(text, "1W S 1 E 1"));
    TEST_ASSERT_TRUE(has(text, "FROM 123456 TO 000080 CMD 00"));
    TEST_ASSERT_TRUE(has(text, "DATA(14)"));
    TEST_ASSERT_TRUE(has(text, "SEQ 0102 MAC aabbccddeeff"));
    TEST_ASSERT_TRUE(has(text, "Type Roller shutter"));
}

void test_frame_1w_too_short() {
    const std::string text = frame("e8000000801234560001").decode();
    TEST_ASSERT_TRUE(has(text, "INVALID 1W DATA LENGTH 1"));
}

void test_frame_1w_every_shape() {
    // command, data length: each known layout gives its sequence number
    const struct { const char *cmd; int len; const char *part; } shapes[] = {
        {"30", 20, "KEY"}, {"2e", 9, "SEQ"}, {"39", 9, "SEQ"},
        {"20", 13, "Manuf"}, {"20", 15, "fp3"}, {"20", 16, "Data"},
        {"00", 13, "Org"}, {"01", 16, "Data"}, {"28", 14, "Org"},
    };
    for (const auto &s : shapes) {
        char header[32];
        snprintf(header, sizeof(header), "%02x00000080123456%s", 0xe0 | (9 + s.len - 1), s.cmd);
        const std::string text = frame(std::string(header) + std::string(2 * s.len, '1')).decode();
        TEST_ASSERT_TRUE_MESSAGE(has(text, s.part), text.c_str());
    }
}

void test_frame_2w_with_flags_and_time() {
    // 2W, all the flags of the 2nd control byte, then the time since the previous frame
    IOHC::packetStamp = 2000000;
    IOHC::relStamp = 1999000;
    auto p = frame("4cff1234560a0b0c01" "0143000000");
    const std::string text = p.decode(true);
    TEST_ASSERT_TRUE(has(text, "2W S 1 E 0"));
    TEST_ASSERT_TRUE(has(text, "[LPM][B][R][PRIO][U2][U3][V]3"));
    TEST_ASSERT_TRUE(has(text, "+1.000"));
    TEST_ASSERT_TRUE(has(text, " > "));
    TEST_ASSERT_TRUE(has(text, "Org 1 Acei 43"));
}

void test_frame_direction() {
    TEST_ASSERT_TRUE(has(frame("8c001234560a0b0c02").decode(), " < "));  // 2W, end without start: answer
    TEST_ASSERT_TRUE(has(frame("0c001234560a0b0c02").decode(), "DATA(00)"));
}

// --- Discovered objects (devices/iohc_object) ---

void test_object_round_trip_and_text() {
    const IOHC::address node = {0x12, 0x34, 0x56};
    const IOHC::address backbone = {0xab, 0xcd, 0xef};
    const uint8_t actuator[2] = {0x00, 0x81};
    const IOHC::iohcObject object(node, backbone, actuator, 1, 0x0d);
    const IOHC::iohcObject copy(object.serialize());
    TEST_ASSERT_EQUAL_STRING(object.serialize().c_str(), copy.serialize().c_str());
    TEST_ASSERT_EQUAL_STRING("123456: VELUX, type 2/1, backbone abcdef, lp 1 io 1 rf 1 ta 5ms", copy.describe().c_str());
}

void test_object_damaged_text() {
    // Unknown manufacturer (0) and a too long text: "Other", no write past the end.
    const IOHC::iohcObject object(std::string(40, '0') + "ffff");
    TEST_ASSERT_TRUE(has(object.describe(), "000000: Other"));
}

// --- Devices heard (devices/heard_devices) ---

void test_heard_same_press() {
    g_fakeTimeUs = 10000000;
    const IOHC::address remote = {0x01, 0x02, 0x03};
    TEST_ASSERT_TRUE(IOHC::recordHeard(remote, -60, "close", true));   // first frame
    g_fakeTimeUs += 300000;
    TEST_ASSERT_FALSE(IOHC::recordHeard(remote, 0, "close", true));    // repeated frame
    TEST_ASSERT_TRUE(IOHC::recordHeard(remote, -61, "open", true));    // other button
    g_fakeTimeUs += 1500000;
    TEST_ASSERT_TRUE(IOHC::recordHeard(remote, 0, "open", true));      // pressed again later
    const auto heard = IOHC::getHeardDevices();
    TEST_ASSERT_EQUAL(-61, heard.front().rssi);  // 0: level not measured, the last one kept
    TEST_ASSERT_EQUAL_STRING("open", heard.front().action.c_str());
}

void test_heard_list_is_bounded() {
    for (uint8_t i = 0; i < 20; ++i) {
        g_fakeTimeUs = 20000000 + i * 1000;
        const IOHC::address noise = {0xee, 0x00, i};
        IOHC::recordHeard(noise, -90, "cmd 20", false);
    }
    const auto heard = IOHC::getHeardDevices();
    TEST_ASSERT_EQUAL(16, heard.size());
    TEST_ASSERT_EQUAL_UINT8(19, heard.front().node[2]);  // most recent first
    for (const auto &d : heard) TEST_ASSERT_TRUE(d.node[0] != 0xee || d.node[2] >= 4);  // the oldest made room
}

// --- Remote map file (devices/remote_map) ---

void test_remote_map_load() {
    fs::g_files[REMOTE_MAP_FILE] =
        R"({"fd316f":{"name":"Salon remote","devices":["d4e5f6","VELUX_1","GONE"]},"zz":{"name":"bad"}})";
    auto *map = IOHC::iohcRemoteMap::getInstance();
    TEST_ASSERT_TRUE(map->load());
    TEST_ASSERT_EQUAL(1, map->getEntries().size());  // invalid address skipped
    const auto *e = map->find(addr(0xfd, 0x31, 0x6f).data());
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_STRING("Salon remote", e->name.c_str());
    // address -> blind name; unknown names kept as they are
    TEST_ASSERT_EQUAL(3, e->devices.size());
    TEST_ASSERT_EQUAL_STRING("SALON", e->devices[0].c_str());
    TEST_ASSERT_EQUAL_STRING("VELUX_1", e->devices[1].c_str());
    TEST_ASSERT_EQUAL_STRING("GONE", e->devices[2].c_str());
}

void test_remote_map_missing_or_damaged() {
    auto *map = IOHC::iohcRemoteMap::getInstance();
    fs::g_files.erase(REMOTE_MAP_FILE);
    TEST_ASSERT_FALSE(map->load());
    fs::g_files[REMOTE_MAP_FILE] = "{ not json";
    TEST_ASSERT_FALSE(map->load());
    TEST_ASSERT_EQUAL(0, map->getEntries().size());
}

void test_remote_map_changes_are_saved() {
    fs::g_files[REMOTE_MAP_FILE] = "{}";
    auto *map = IOHC::iohcRemoteMap::getInstance();
    map->load();
    const auto remote = addr(0xb4, 0xf3, 0x6c);
    const auto other = addr(0x00, 0x00, 0x01);

    TEST_ASSERT_TRUE(map->add(remote.data(), "Bedroom remote"));
    TEST_ASSERT_FALSE(map->add(remote.data(), "Twice"));
    TEST_ASSERT_TRUE(map->linkDevice(remote.data(), "a1b2c3"));
    TEST_ASSERT_FALSE(map->linkDevice(remote.data(), "VELUX_1"));  // same blind, by its name
    TEST_ASSERT_FALSE(map->linkDevice(other.data(), "SALON"));
    TEST_ASSERT_TRUE(map->renameDevice(remote.data(), "Kids remote"));
    TEST_ASSERT_FALSE(map->renameDevice(other.data(), "Nobody"));
    TEST_ASSERT_TRUE(has(fs::g_files[REMOTE_MAP_FILE], R"("b4f36c":{"name":"Kids remote","devices":["VELUX_1"]})"));

    // The file read again gives the same remote.
    TEST_ASSERT_TRUE(map->load());
    TEST_ASSERT_EQUAL_STRING("Kids remote", map->find(remote.data())->name.c_str());

    TEST_ASSERT_TRUE(map->unlinkDevice(remote.data(), "VELUX_1"));
    TEST_ASSERT_FALSE(map->unlinkDevice(remote.data(), "VELUX_1"));
    TEST_ASSERT_FALSE(map->unlinkDevice(other.data(), "VELUX_1"));
    TEST_ASSERT_TRUE(map->remove(remote.data()));
    TEST_ASSERT_FALSE(map->remove(remote.data()));
    TEST_ASSERT_FALSE(has(fs::g_files[REMOTE_MAP_FILE], "b4f36c"));
}

void test_remote_map_write_refused() {
    fs::g_files[REMOTE_MAP_FILE] = "{}";
    auto *map = IOHC::iohcRemoteMap::getInstance();
    map->load();
    LittleFS.failWrites = true;
    TEST_ASSERT_FALSE(map->add(addr(0x0a, 0x0b, 0x0c).data(), "Not saved"));
    LittleFS.failWrites = false;
}

// --- System table file (devices/system_table) ---

void test_system_table_load_add_save() {
    const IOHC::address node = {0x12, 0x34, 0x56};
    IOHC::address backbone = {0xab, 0xcd, 0xef};
    uint8_t actuator[2] = {0x00, 0x81};
    const std::string saved = IOHC::iohcObject(node, backbone, actuator, 2, 0).serialize();
    fs::g_files[IOHC_SYS_TABLE] = R"({"123456":{"values":")" + saved + R"("},"777777":{}})";

    auto *table = IOHC::iohcSystemTable::getInstance();
    auto entries = table->entries();
    TEST_ASSERT_EQUAL(1, entries.size());  // entry without values skipped
    TEST_ASSERT_EQUAL_STRING("123456", entries[0].first.c_str());
    TEST_ASSERT_TRUE(has(entries[0].second, "Somfy"));

    IOHC::address seen = {0x65, 0x43, 0x21};
    TEST_ASSERT_TRUE(table->addObject(seen, backbone, actuator, 1, 0));
    TEST_ASSERT_FALSE(table->addObject(seen, backbone, actuator, 1, 0));  // replaced
    TEST_ASSERT_EQUAL(2, table->entries().size());
    TEST_ASSERT_TRUE(has(fs::g_files[IOHC_SYS_TABLE], R"("654321":{"values":")"));
    table->dump();
}

// Security note S4: answers only after a discovery started here, table bounded, unchanged
// answers not written again.
void test_system_table_discovery_window() {
    auto *table = IOHC::iohcSystemTable::getInstance();
    TEST_ASSERT_FALSE(table->acceptsAnswers(1000));  // no discovery yet
    table->openDiscovery(5000);
    TEST_ASSERT_TRUE(table->acceptsAnswers(5000));
    TEST_ASSERT_TRUE(table->acceptsAnswers(5000 + IOHC::iohcSystemTable::ANSWER_WINDOW_MS - 1));
    TEST_ASSERT_FALSE(table->acceptsAnswers(5000 + IOHC::iohcSystemTable::ANSWER_WINDOW_MS));
}

void test_system_table_bounded() {
    auto *table = IOHC::iohcSystemTable::getInstance();
    IOHC::address backbone = {0xab, 0xcd, 0xef};
    uint8_t actuator[2] = {0x00, 0x81};
    IOHC::address node = {0x70, 0x00, 0x00};
    table->addObject(node, backbone, actuator, 2, 0);
    fs::g_files[IOHC_SYS_TABLE] = "unchanged";
    TEST_ASSERT_FALSE(table->addObject(node, backbone, actuator, 2, 0));  // same answer again
    TEST_ASSERT_EQUAL_STRING("unchanged", fs::g_files[IOHC_SYS_TABLE].c_str());  // not written
    for (uint8_t i = 1; i < 60; ++i) {
        IOHC::address other = {0x71, 0x00, i};
        table->addObject(other, backbone, actuator, 2, 0);
    }
    TEST_ASSERT_EQUAL(IOHC::iohcSystemTable::MAX_OBJECTS, table->entries().size());
}

// --- Files written without loss (core/safe_file), security notes F2, F5b, F5c ---

void test_safe_file_write() {
    fs::g_files.clear();
    TEST_ASSERT_TRUE(writeFileSafely("/a.json", "new"));
    TEST_ASSERT_EQUAL_STRING("new", fs::g_files["/a.json"].c_str());
    TEST_ASSERT_TRUE(writeFileSafely("/a.json", "newer"));
    TEST_ASSERT_EQUAL_STRING("newer", fs::g_files["/a.json"].c_str());
    TEST_ASSERT_EQUAL(1, fs::g_files.size());  // no .tmp or .bak left
    LittleFS.failWrites = true;  // memory full: the old file stays
    TEST_ASSERT_FALSE(writeFileSafely("/a.json", "lost"));
    LittleFS.failWrites = false;
    TEST_ASSERT_EQUAL_STRING("newer", fs::g_files["/a.json"].c_str());
    LittleFS.failRenames = true;
    TEST_ASSERT_FALSE(writeFileSafely("/a.json", "lost"));
    LittleFS.failRenames = false;
    TEST_ASSERT_EQUAL_STRING("newer", fs::g_files["/a.json"].c_str());
    fs::g_shortWrites = true;  // written only in part
    TEST_ASSERT_FALSE(writeFileSafely("/a.json", "lost"));
    fs::g_shortWrites = false;
    TEST_ASSERT_EQUAL_STRING("newer", fs::g_files["/a.json"].c_str());
    LittleFS.failRenameFrom = "/a.json.tmp";  // old file kept aside, new one not put in place
    TEST_ASSERT_FALSE(writeFileSafely("/a.json", "lost"));
    LittleFS.failRenameFrom.clear();
    TEST_ASSERT_EQUAL_STRING("newer", fs::g_files["/a.json"].c_str());  // put back
    TEST_ASSERT_EQUAL(1, fs::g_files.size());
}

void test_safe_file_replace_checked() {
    fs::g_files.clear();
    fs::g_files["/1W.json"] = "old";
    fs::g_files["/upload.tmp"] = "wrong";
    int reloads = 0;
    auto reload = [&] { ++reloads; return fs::g_files["/1W.json"] != "wrong"; };
    TEST_ASSERT_FALSE(replaceFileChecked("/1W.json", "/upload.tmp", reload));
    TEST_ASSERT_EQUAL_STRING("old", fs::g_files["/1W.json"].c_str());  // old file back
    TEST_ASSERT_EQUAL(2, reloads);                                     // and read again
    TEST_ASSERT_FALSE(LittleFS.exists("/upload.tmp"));
    // renaming fails: nothing changes, the upload is removed
    fs::g_files["/upload.tmp"] = "good";
    LittleFS.failRenames = true;
    TEST_ASSERT_FALSE(replaceFileChecked("/1W.json", "/upload.tmp", reload));
    LittleFS.failRenames = false;
    fs::g_files["/upload.tmp"] = "good";
    LittleFS.failRenameFrom = "/upload.tmp";
    TEST_ASSERT_FALSE(replaceFileChecked("/1W.json", "/upload.tmp", reload));
    LittleFS.failRenameFrom.clear();
    TEST_ASSERT_EQUAL_STRING("old", fs::g_files["/1W.json"].c_str());
    TEST_ASSERT_FALSE(LittleFS.exists("/upload.tmp"));
    fs::g_files["/upload.tmp"] = "good";
    TEST_ASSERT_TRUE(replaceFileChecked("/1W.json", "/upload.tmp", reload));
    TEST_ASSERT_EQUAL_STRING("good", fs::g_files["/1W.json"].c_str());
    TEST_ASSERT_EQUAL(1, fs::g_files.size());
}

// A blind file (1W.json) restored in the remotes slot is not a remote map.
void test_remote_map_refuses_blind_file() {
    fs::g_files[REMOTE_MAP_FILE] = R"({"a1b2c3":{"key":"00","sequence":"0001","type":[0]}})";
    TEST_ASSERT_FALSE(IOHC::iohcRemoteMap::getInstance()->load());
    fs::g_files[REMOTE_MAP_FILE] = "{}";
    TEST_ASSERT_TRUE(IOHC::iohcRemoteMap::getInstance()->load());  // empty map: fine
}

// --- Screen text scrolling (display/text_scroller) ---

void test_line_fits() {
    Line line("Salon", "open");
    TEST_ASSERT_EQUAL_STRING(("Salon" + std::string(7, ' ') + "open").c_str(), line.get(16).c_str());
}

void test_long_line_scrolls() {
    Line line("ABCDEFGHIJKLMNOPQRST", "x");
    TEST_ASSERT_EQUAL_STRING("ABCDEF.. x", line.get(10).c_str());  // cut, ".." shows there is more
    for (int i = 0; i < 9; ++i) line.get(10);                       // waits 10 refreshes at the start
    TEST_ASSERT_EQUAL_STRING("BCDEFG.. x", line.get(10).c_str());   // then moves one letter
    std::string last;
    for (int i = 0; i < 60; ++i) {
        last = line.get(10);
        if (last == "MNOPQRST x") break;  // the end, without ".."
    }
    TEST_ASSERT_EQUAL_STRING("MNOPQRST x", last.c_str());
}

void test_display_buffer_lines() {
    DisplayBuffer buffer;
    buffer.addLine("A", "1");
    buffer.addLine("B", "2");
    buffer.addLine("A", "3");  // same line, new value
    auto text = buffer.getTextToDisplay(21, 4);
    TEST_ASSERT_EQUAL(2, text.size());
    TEST_ASSERT_EQUAL_STRING(("A" + std::string(19, ' ') + "3").c_str(), text[0].c_str());
    for (const char *key : {"C", "D", "E"}) buffer.addLine(key, "");
    text = buffer.getTextToDisplay(21, 4);
    TEST_ASSERT_EQUAL(4, text.size());  // 3 lines, then how many are hidden
    TEST_ASSERT_EQUAL_STRING((std::string(10, ' ') + ".. +2 lines").c_str(), text[3].c_str());
    for (int i = 0; i < 600; ++i) buffer.getTextToDisplay(21, 4);  // old lines go away
    TEST_ASSERT_EQUAL(0, buffer.getTextToDisplay(21, 4).size());
    buffer.addLine("F", "");
    buffer.clear();
    TEST_ASSERT_EQUAL(0, buffer.getTextToDisplay(21, 4).size());
}

// --- Radio send time of the last hour (radio/tx_airtime) ---

void test_tx_airtime_last_hour() {
    constexpr int64_t MINUTE_US = 60000000LL;
    g_fakeTimeUs = 1000 * MINUTE_US;
    IOHC::recordTxAirtime(2000000);
    g_fakeTimeUs = 1030 * MINUTE_US;
    IOHC::recordTxAirtime(3000000);
    TEST_ASSERT_EQUAL_UINT32(5000, IOHC::txAirtimeLastHourMs());
    g_fakeTimeUs = 1061 * MINUTE_US;  // the first one is more than an hour old
    TEST_ASSERT_EQUAL_UINT32(3000, IOHC::txAirtimeLastHourMs());
    g_fakeTimeUs = 1120 * MINUTE_US;  // same slot as minute 1000: starts again
    IOHC::recordTxAirtime(1000000);
    TEST_ASSERT_EQUAL_UINT32(1000, IOHC::txAirtimeLastHourMs());
}

void test_tx_airtime_limits_scans() {
    constexpr int64_t MINUTE_US = 60000000LL;
    constexpr uint32_t limitMs = 3600UL * 1000UL * TX_AIRTIME_LIMIT_PERCENT / 100UL;
    g_fakeTimeUs = 2000 * MINUTE_US;
    TEST_ASSERT_TRUE(IOHC::txAirtimeAllowsScan());
    IOHC::recordTxAirtime(limitMs * 1000UL);
    TEST_ASSERT_FALSE(IOHC::txAirtimeAllowsScan());  // orders to blinds are never limited, scans are
    g_fakeTimeUs = 2100 * MINUTE_US;
    TEST_ASSERT_TRUE(IOHC::txAirtimeAllowsScan());
}

// --- Rules of the 1W blinds (devices/remote_1w_logic) ---

using IOHC::BlindMovement;
using IOHC::RemoteButton;

void test_1w_buttons_move_the_blind() {
    IOHC::MoveDecision move;
    TEST_ASSERT_TRUE(IOHC::movementForButton(RemoteButton::Open, 30, 0, move));
    TEST_ASSERT_TRUE(move.movement == BlindMovement::Opening);
    TEST_ASSERT_EQUAL_FLOAT(100, move.target);
    TEST_ASSERT_EQUAL_STRING("OPENING", move.announce);
    TEST_ASSERT_TRUE(IOHC::movementForButton(RemoteButton::Close, 30, 0, move));
    TEST_ASSERT_TRUE(move.movement == BlindMovement::Closing);
    TEST_ASSERT_EQUAL_FLOAT(0, move.target);
    TEST_ASSERT_TRUE(IOHC::movementForButton(RemoteButton::Stop, 42.5f, 0, move));
    TEST_ASSERT_TRUE(move.movement == BlindMovement::Idle);
    TEST_ASSERT_EQUAL_FLOAT(42.5f, move.target);  // stays where it is
    TEST_ASSERT_EQUAL_STRING("STOP", move.announce);
    TEST_ASSERT_FALSE(IOHC::movementForButton(RemoteButton::Vent, 30, 0, move));
    TEST_ASSERT_FALSE(IOHC::movementForButton(RemoteButton::Mode1, 30, 0, move));
}

void test_1w_position_and_absolute() {
    IOHC::MoveDecision move;
    IOHC::movementForButton(RemoteButton::Position, 30, 80, move);  // 80 % open
    TEST_ASSERT_TRUE(move.movement == BlindMovement::Opening);
    TEST_ASSERT_EQUAL_FLOAT(80, move.target);
    IOHC::movementForButton(RemoteButton::Absolute, 30, 80, move);  // 80 % closed = 20 % open
    TEST_ASSERT_TRUE(move.movement == BlindMovement::Closing);
    TEST_ASSERT_EQUAL_FLOAT(20, move.target);
    move = IOHC::moveTowards(30, 30.4f);                             // too close: no move
    TEST_ASSERT_TRUE(move.movement == BlindMovement::Idle);
    TEST_ASSERT_NULL(move.announce);
}

void test_1w_main_parameter() {
    uint8_t main[2];
    const struct { RemoteButton button; int percent; uint8_t b0, b1; } values[] = {
        {RemoteButton::Open, 0, 0x00, 0x00}, {RemoteButton::Close, 0, 0xc8, 0x00},
        {RemoteButton::Stop, 0, 0xd2, 0x00}, {RemoteButton::Vent, 0, 0xd8, 0x03},
        {RemoteButton::ForceOpen, 0, 0x64, 0x00},
        {RemoteButton::Position, 100, 0x00, 0x00}, {RemoteButton::Position, 0, 0xc8, 0x00},
        {RemoteButton::Position, 40, 0x78, 0x00},
        {RemoteButton::Absolute, 100, 0xc8, 0x00}, {RemoteButton::Absolute, 1, 0x02, 0x00},
    };
    for (const auto &v : values) {
        TEST_ASSERT_TRUE(IOHC::mainParameter(v.button, v.percent, main));
        TEST_ASSERT_EQUAL_HEX8(v.b0, main[0]);
        TEST_ASSERT_EQUAL_HEX8(v.b1, main[1]);
    }
    for (auto other : {RemoteButton::Mode1, RemoteButton::Mode2, RemoteButton::Pair}) {
        TEST_ASSERT_FALSE(IOHC::mainParameter(other, 0, main));
    }
}

void test_1w_frame_shape_and_percent() {
    TEST_ASSERT_TRUE(IOHC::commandFrame(true, RemoteButton::Mode1) == IOHC::CommandFrame::Short13);
    TEST_ASSERT_TRUE(IOHC::commandFrame(true, RemoteButton::Mode2) == IOHC::CommandFrame::Short13);
    TEST_ASSERT_TRUE(IOHC::commandFrame(true, RemoteButton::Mode4) == IOHC::CommandFrame::Long16);
    TEST_ASSERT_TRUE(IOHC::commandFrame(false, RemoteButton::Mode1) == IOHC::CommandFrame::Standard14);
    TEST_ASSERT_TRUE(IOHC::commandFrame(true, RemoteButton::Open) == IOHC::CommandFrame::Standard14);
    TEST_ASSERT_EQUAL(40, IOHC::percentFromText("40"));
    TEST_ASSERT_EQUAL(100, IOHC::percentFromText("150"));
    TEST_ASSERT_EQUAL(0, IOHC::percentFromText("-5"));
    TEST_ASSERT_EQUAL(0, IOHC::percentFromText("open"));
}

void test_1w_follow_target() {
    // no target: nothing changes
    auto step = IOHC::followTarget(BlindMovement::Opening, 50, true, -1);
    TEST_ASSERT_TRUE(step.moving);
    TEST_ASSERT_FALSE(step.arrived || step.targetDone);
    // on the way
    step = IOHC::followTarget(BlindMovement::Opening, 50, true, 60);
    TEST_ASSERT_TRUE(step.moving);
    TEST_ASSERT_FALSE(step.targetDone);
    // arrived (a bit past): set to the target and stopped
    step = IOHC::followTarget(BlindMovement::Opening, 61, true, 60);
    TEST_ASSERT_EQUAL_FLOAT(60, step.position);
    TEST_ASSERT_FALSE(step.moving);
    TEST_ASSERT_TRUE(step.arrived && step.targetDone);
    step = IOHC::followTarget(BlindMovement::Closing, 19, true, 20);
    TEST_ASSERT_EQUAL_FLOAT(20, step.position);
    TEST_ASSERT_TRUE(step.arrived);
    // stopped on the way (end of the travel time): target forgotten, position kept
    step = IOHC::followTarget(BlindMovement::Closing, 35, false, 20);
    TEST_ASSERT_EQUAL_FLOAT(35, step.position);
    TEST_ASSERT_FALSE(step.arrived);
    TEST_ASSERT_TRUE(step.targetDone);
}

void test_1w_home_assistant_state() {
    TEST_ASSERT_EQUAL_STRING("OPENING", IOHC::coverState(BlindMovement::Opening, true, 50));
    TEST_ASSERT_EQUAL_STRING("CLOSING", IOHC::coverState(BlindMovement::Closing, true, 50));
    TEST_ASSERT_EQUAL_STRING("OPEN", IOHC::coverState(BlindMovement::Opening, false, 99.6f));
    TEST_ASSERT_EQUAL_STRING("STOP", IOHC::coverState(BlindMovement::Opening, false, 60));
    TEST_ASSERT_EQUAL_STRING("CLOSE", IOHC::coverState(BlindMovement::Closing, false, 0.4f));
    TEST_ASSERT_EQUAL_STRING("STOP", IOHC::coverState(BlindMovement::Closing, false, 30));
    TEST_ASSERT_EQUAL_STRING("STOP", IOHC::coverState(BlindMovement::Idle, false, 100));
    TEST_ASSERT_TRUE(IOHC::positionChanged(51, 50));
    TEST_ASSERT_FALSE(IOHC::positionChanged(50.9f, 50));
    // seen on the board: last step 99.3 % -> 100 % while stopping, never sent before
    TEST_ASSERT_FALSE(IOHC::shouldPublishPosition(99.8f, 99.3f, true));
    TEST_ASSERT_TRUE(IOHC::shouldPublishPosition(100, 99.3f, false));
    TEST_ASSERT_FALSE(IOHC::shouldPublishPosition(100, 100, false));
    const struct { RemoteButton button; const char *name; } names[] = {
        {RemoteButton::Pair, "PAIR"}, {RemoteButton::Add, "ADD"}, {RemoteButton::Remove, "REMOVE"},
        {RemoteButton::Open, "OPEN"}, {RemoteButton::Close, "CLOSE"}, {RemoteButton::Stop, "STOP"},
        {RemoteButton::Vent, "VENT"}, {RemoteButton::ForceOpen, "FORCE"}, {RemoteButton::Position, "POSITION"},
        {RemoteButton::Absolute, "ABSOLUTE"}, {RemoteButton::Mode1, "MODE1"}, {RemoteButton::Mode2, "MODE2"},
        {RemoteButton::Mode4, "MODE4"},
    };
    for (const auto &n : names) TEST_ASSERT_EQUAL_STRING(n.name, IOHC::buttonName(n.button));
}

void run_device_tests() {
    RUN_TEST(test_frame_1w_command);
    RUN_TEST(test_frame_1w_too_short);
    RUN_TEST(test_frame_1w_every_shape);
    RUN_TEST(test_frame_2w_with_flags_and_time);
    RUN_TEST(test_frame_direction);
    RUN_TEST(test_object_round_trip_and_text);
    RUN_TEST(test_object_damaged_text);
    RUN_TEST(test_heard_same_press);
    RUN_TEST(test_heard_list_is_bounded);
    RUN_TEST(test_remote_map_load);
    RUN_TEST(test_remote_map_missing_or_damaged);
    RUN_TEST(test_remote_map_changes_are_saved);
    RUN_TEST(test_remote_map_write_refused);
    RUN_TEST(test_system_table_load_add_save);
    RUN_TEST(test_line_fits);
    RUN_TEST(test_long_line_scrolls);
    RUN_TEST(test_display_buffer_lines);
    RUN_TEST(test_tx_airtime_last_hour);
    RUN_TEST(test_tx_airtime_limits_scans);
    RUN_TEST(test_system_table_discovery_window);
    RUN_TEST(test_system_table_bounded);
    RUN_TEST(test_safe_file_write);
    RUN_TEST(test_safe_file_replace_checked);
    RUN_TEST(test_remote_map_refuses_blind_file);
    RUN_TEST(test_1w_buttons_move_the_blind);
    RUN_TEST(test_1w_position_and_absolute);
    RUN_TEST(test_1w_main_parameter);
    RUN_TEST(test_1w_frame_shape_and_percent);
    RUN_TEST(test_1w_follow_target);
    RUN_TEST(test_1w_home_assistant_state);
}
