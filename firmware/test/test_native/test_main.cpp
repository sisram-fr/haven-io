// haven-io: unit tests, run without an ESP32 board (locally and in the CI).
// Run:  pio test -e native
// They check the computations that do not depend on the hardware: AES,
// hex conversions, 1W initial value and signature, blind position estimate,
// MQTT topic parsing, firmware version comparison, battery level and power source, radio send time, guest page rules,
// power saving decisions, Wi-Fi scan steps, one backup upload at a time, plugged in or on battery,
// screen page control.
// Modified by sqidram (2026) for Haven-io (audit): tests of the bounded hex parsing (too long, not hex).
// Modified by sqidram (2026) for Haven-io (audit, quality): MQTT topic tests.
// Modified by sqidram (2026) for Haven-io (audit, architecture): log functions stubbed.
// Modified by sqidram (2026) for Haven-io: firmware version comparison tests.
// Modified by sqidram (2026) for Haven-io: battery level tests.
// Modified by sqidram (2026) for Haven-io: runs the device, frame, file, screen text and radio send time tests of test_devices.cpp.
// Modified by sqidram (2026) for Haven-io: guest page tests (device list, home network, allowed URLs).
// Modified by sqidram (2026) for Haven-io: power saving, Wi-Fi scan and backup upload tests.
// Modified by sqidram (2026) for Haven-io: power source (USB or battery) estimate tests.
// Modified by sqidram (2026) for Haven-io: runs the security tests of test_security.cpp (web requests, uploads, Digest login, setup network).
// Modified by sqidram (2026) for Haven-io: screen page control tests.
#include <unity.h>
#include <string.h>
#include <string>
#include <vector>

// The tested files are compiled directly here (they do not need the board).
#include "../../src/protocol/iohc_crypto.cpp"
#include "../../src/devices/blind_position.cpp"
#include "../../src/network/mqtt_topic.cpp"
#include "../../src/core/tokens.cpp"
#include "../../src/core/utils.h"
#include "../../src/network/guest_access.cpp"
#include "../../src/network/wifi_scan_logic.cpp"
#include "../../src/network/backup_upload_guard.cpp"
#include "../../src/core/power_save_logic.cpp"
#include "../../src/core/power_source.cpp"
#include "../../src/display/page_picker.cpp"
#include "../../src/core/firmware_version.h"
#include "../../src/core/battery.h"
#include "../../src/radio/tx_airtime.h"

// The log functions of the firmware (core/log_buffer.cpp needs the board): messages ignored.
void logDebug(const char *, ...) {}
void logInfo(const char *, ...) {}
void logWarning(const char *, ...) {}
void logError(const char *, ...) {}

void run_device_tests();  // test_devices.cpp
void run_security_tests();  // test_security.cpp
void run_mqtt_tests();  // test_mqtt.cpp

void setUp() { g_fakeTimeUs = 0; }
void tearDown() {}

static std::vector<uint8_t> hex(const std::string &s) {
    std::vector<uint8_t> out(s.size() / 2);
    hexStringToBytes(s, out.data(), out.size());
    return out;
}

// --- AES: official FIPS-197 vector (appendix C.1) ---
void test_aes_fips197() {
    auto key = hex("000102030405060708090a0b0c0d0e0f");
    auto block = hex("00112233445566778899aabbccddeeff");
    AES_ctx c;
    AES_init_ctx(&c, key.data());
    AES_ECB_encrypt(&c, block.data());
    TEST_ASSERT_EQUAL_STRING("69c4e0d86a7b0430d8cdb78070b4c55a", bytesToHexString(block.data(), 16).c_str());
}

// --- Hex conversions ---
void test_hex_round_trip() {
    uint8_t bytes[3];
    TEST_ASSERT_EQUAL_UINT8(3, hexStringToBytes("b60d1a", bytes));
    TEST_ASSERT_EQUAL_HEX8(0xB6, bytes[0]);
    TEST_ASSERT_EQUAL_HEX8(0x0D, bytes[1]);
    TEST_ASSERT_EQUAL_HEX8(0x1A, bytes[2]);
    TEST_ASSERT_EQUAL_STRING("b60d1a", bytesToHexString(bytes, 3).c_str());
}

void test_hex_odd_length_rejected() {
    uint8_t bytes[4] = {};
    TEST_ASSERT_EQUAL_UINT8(0, hexStringToBytes("abc", bytes));
}

// Audit C2: a text longer than the destination is refused and nothing is written past it.
void test_hex_too_long_rejected() {
    uint8_t bytes[4] = {0xAA, 0xAA, 0xAA, 0xAA};
    TEST_ASSERT_EQUAL_UINT(0, hexStringToBytes("0102030405", bytes, 2));
    TEST_ASSERT_EQUAL_HEX8(0xAA, bytes[2]);
    TEST_ASSERT_EQUAL_UINT(0, hexStringToBytes("", bytes));
}

void test_hex_non_hex_rejected() {
    uint8_t bytes[3] = {};
    TEST_ASSERT_EQUAL_UINT(0, hexStringToBytes("b60dzz", bytes));
    TEST_ASSERT_EQUAL_UINT(0, hexStringToBytes("0x0d1a", bytes));
}

// --- Initial value (IV) used for the 1W signature ---
void test_1w_initial_value_layout() {
    std::vector<uint8_t> frame = {0x2e, 0x00};  // command 0x2E + data
    uint8_t seq[2] = {0x12, 0x34};
    auto iv = iohcCrypto::constructInitialValue(frame, nullptr, seq);
    TEST_ASSERT_EQUAL_size_t(16, iv.size());
    TEST_ASSERT_EQUAL_HEX8(0x2e, iv[0]);
    TEST_ASSERT_EQUAL_HEX8(0x00, iv[1]);
    for (int i = 2; i < 8; i++) TEST_ASSERT_EQUAL_HEX8(0x55, iv[i]);   // padding
    TEST_ASSERT_EQUAL_HEX8(0x12, iv[10]);                               // sequence
    TEST_ASSERT_EQUAL_HEX8(0x34, iv[11]);
    for (int i = 12; i < 16; i++) TEST_ASSERT_EQUAL_HEX8(0x55, iv[i]);
}

void test_initial_value_needs_a_mode() {
    std::vector<uint8_t> frame = {0x00};
    TEST_ASSERT_TRUE(iohcCrypto::constructInitialValue(frame, nullptr, nullptr).empty());
}

// --- 1W signature = AES(key, IV); the first 6 bytes go into the frame ---
void test_1w_hmac_is_aes_of_initial_value() {
    auto key = hex("000102030405060708090a0b0c0d0e0f");
    std::vector<uint8_t> frame = {0x00, 0x01, 0x43, 0xd2, 0x00, 0x00, 0x00};
    uint8_t seq[2] = {0x24, 0x17};
    uint8_t hmac[16];
    iohcCrypto::create_1W_hmac(hmac, seq, key.data(), frame);

    auto iv = iohcCrypto::constructInitialValue(frame, nullptr, seq);
    AES_ctx c;
    AES_init_ctx(&c, key.data());
    AES_ECB_encrypt(&c, iv.data());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(iv.data(), hmac, 16);
}

void test_1w_hmac_changes_with_sequence() {
    auto key = hex("000102030405060708090a0b0c0d0e0f");
    std::vector<uint8_t> frame = {0x2e, 0x00};
    uint8_t seqA[2] = {0x00, 0x01}, seqB[2] = {0x00, 0x02};
    uint8_t a[16], b[16];
    iohcCrypto::create_1W_hmac(a, seqA, key.data(), frame);
    iohcCrypto::create_1W_hmac(b, seqB, key.data(), frame);
    TEST_ASSERT_FALSE(memcmp(a, b, 6) == 0);
}

// --- 1W key encryption (command 0x30): encrypting twice gives the key back ---
void test_1w_key_encryption_round_trip() {
    const uint8_t node[3] = {0xB6, 0x0D, 0x1A};
    auto original = hex("00112233445566778899aabbccddeeff");
    std::vector<uint8_t> key = original;
    iohcCrypto::encrypt_1W_key(node, key.data());
    TEST_ASSERT_FALSE(memcmp(key.data(), original.data(), 16) == 0);
    iohcCrypto::encrypt_1W_key(node, key.data());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(original.data(), key.data(), 16);
}

// --- Blind position estimate ---
void test_blind_opens_with_time() {
    IOHC::BlindPosition p(10);  // 10 s to open fully
    p.startOpening();
    g_fakeTimeUs += 5 * 1000000LL;
    p.update();
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, p.getPosition());
    TEST_ASSERT_TRUE(p.isMoving());
    g_fakeTimeUs += 6 * 1000000LL;
    p.update();
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.getPosition());
    TEST_ASSERT_FALSE(p.isMoving());
}

void test_blind_closes_and_stops() {
    IOHC::BlindPosition p(20);
    p.setPosition(100.0f);
    p.startClosing();
    g_fakeTimeUs += 5 * 1000000LL;
    p.stop();
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 75.0f, p.getPosition());
    g_fakeTimeUs += 5 * 1000000LL;
    p.update();
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 75.0f, p.getPosition());  // stopped: no longer moves
}

void test_blind_closes_with_its_own_time() {
    IOHC::BlindPosition p(0);
    p.setTravelTimes(20, 10);  // 20 s up, 10 s down
    p.setPosition(100.0f);
    p.startClosing();
    g_fakeTimeUs += 5 * 1000000LL;
    p.update();
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, p.getPosition());
    p.startOpening();
    g_fakeTimeUs += 5 * 1000000LL;
    p.update();
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 75.0f, p.getPosition());
}

// --- Radio send time (duty cycle) ---
void test_frame_airtime() {
    // 40 preamble bytes + 2 sync + 1 length + 16 frame + 2 CRC = 61 bytes = 488 bits at 38 400 bit/s.
    TEST_ASSERT_EQUAL_UINT32(12708, IOHC::frameAirtimeUs(40, 16));
    // Long preamble of the first frame: (1920 + 21) bytes, about 0.4 s.
    TEST_ASSERT_EQUAL_UINT32(404375, IOHC::frameAirtimeUs(1920, 16));
}

void test_blind_without_travel_time_does_not_move() {
    IOHC::BlindPosition p(0);
    p.startOpening();
    g_fakeTimeUs += 30 * 1000000LL;
    p.update();
    TEST_ASSERT_EQUAL_FLOAT(0.0f, p.getPosition());
}

void test_blind_position_is_clamped() {
    IOHC::BlindPosition p(10);
    p.setPosition(150.0f);
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.getPosition());
    p.setPosition(-5.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, p.getPosition());
}


void test_topic_blind_command() {
    std::string id, action;
    TEST_ASSERT_TRUE(parseBlindTopic("havenio/a1b2c3/position/set", "havenio/", id, action));
    TEST_ASSERT_EQUAL_STRING("a1b2c3", id.c_str());
    TEST_ASSERT_EQUAL_STRING("position/set", action.c_str());
    TEST_ASSERT_TRUE(parseBlindTopic("havenio/A1B2C3/set", "havenio/", id, action));
    TEST_ASSERT_EQUAL_STRING("A1B2C3", id.c_str());
    TEST_ASSERT_EQUAL_STRING("set", action.c_str());
}

void test_topic_other_shapes_rejected() {
    std::string id, action;
    TEST_ASSERT_FALSE(parseBlindTopic("other/a1b2c3/set", "havenio/", id, action));   // other prefix
    TEST_ASSERT_FALSE(parseBlindTopic("havenio/status", "havenio/", id, action));     // no action
    TEST_ASSERT_FALSE(parseBlindTopic("havenio//set", "havenio/", id, action));       // no address
    TEST_ASSERT_FALSE(parseBlindTopic("havenio/a1b2c3/", "havenio/", id, action));    // empty action
    TEST_ASSERT_FALSE(parseBlindTopic("havenio/", "havenio/", id, action));
}

// Console and web commands are split on spaces; several spaces do not make empty arguments.
void test_tokenize() {
    Tokens t;
    tokenize("  open   VELUX_1 ", ' ', t);
    TEST_ASSERT_EQUAL(2, t.size());
    TEST_ASSERT_EQUAL_STRING("open", t[0].c_str());
    TEST_ASSERT_EQUAL_STRING("VELUX_1", t[1].c_str());
    Tokens empty;
    tokenize("", ' ', empty);
    tokenize("   ", ' ', empty);
    TEST_ASSERT_EQUAL(0, empty.size());
    Tokens one;
    tokenize("list1W", ' ', one);
    TEST_ASSERT_EQUAL(1, one.size());
}

// The "cmd" of the frames (havenio/Frame): hexadecimal without leading zero, as before.
void test_hex_command_byte() {
    TEST_ASSERT_EQUAL_STRING("0", IOHC::to_hex_str(0x00).c_str());
    TEST_ASSERT_EQUAL_STRING("a", IOHC::to_hex_str(0x0a).c_str());
    TEST_ASSERT_EQUAL_STRING("2e", IOHC::to_hex_str(0x2e).c_str());
    TEST_ASSERT_EQUAL_STRING("ff", IOHC::to_hex_str(0xff).c_str());
}

void test_battery_percent() {
    TEST_ASSERT_EQUAL_UINT8(100, batteryPercent(4250));  // above full
    TEST_ASSERT_EQUAL_UINT8(100, batteryPercent(4200));
    TEST_ASSERT_EQUAL_UINT8(50, batteryPercent(3800));
    TEST_ASSERT_EQUAL_UINT8(57, batteryPercent(3850));   // between two points of the curve
    TEST_ASSERT_EQUAL_UINT8(0, batteryPercent(3300));
    TEST_ASSERT_EQUAL_UINT8(0, batteryPercent(2000));    // empty, or no battery
}

void test_battery_power_source() {
    BatteryStatus status;
    TEST_ASSERT_FALSE(runsOnBattery(status));            // no measurement (Heltec)
    status.measured = true;
    TEST_ASSERT_FALSE(runsOnBattery(status));            // no battery connected
    status.present = true;
    status.percent = 15;
    TEST_ASSERT_TRUE(runsOnBattery(status));
    TEST_ASSERT_TRUE(batteryLow(status, 20));
    TEST_ASSERT_FALSE(batteryLow(status, 15));           // threshold not reached
    status.externalPower = true;
    TEST_ASSERT_FALSE(runsOnBattery(status));            // USB plugged in
    TEST_ASSERT_FALSE(batteryLow(status, 20));           // plugged in: not "low"
}

static BatteryStatus onBattery(uint8_t percent) {
    BatteryStatus b;
    b.measured = true;
    b.present = true;
    b.percent = percent;
    return b;
}

void test_power_save_on_battery() {
    PowerSaveLogic logic;
    BatteryStatus usb = onBattery(90);
    usb.externalPower = true;

    PowerSaveDecision d = logic.update(true, usb, true, 1000, 20);
    TEST_ASSERT_FALSE(d.active);
    TEST_ASSERT_FALSE(d.activeChanged);
    TEST_ASSERT_TRUE(d.applyWifi);           // first time connected: normal settings applied
    TEST_ASSERT_FALSE(d.wifiSaving);

    d = logic.update(true, onBattery(80), true, 2000, 20);  // unplugged
    TEST_ASSERT_TRUE(d.activeChanged);
    TEST_ASSERT_TRUE(d.active);
    TEST_ASSERT_TRUE(d.applyWifi);
    TEST_ASSERT_TRUE(d.wifiSaving);
    TEST_ASSERT_FALSE(d.screenAsleep);       // not yet: 30 s delay

    d = logic.update(true, onBattery(80), true, 2000 + PowerSaveLogic::SCREEN_DELAY_MS, 20);
    TEST_ASSERT_FALSE(d.activeChanged);
    TEST_ASSERT_FALSE(d.applyWifi);          // already applied
    TEST_ASSERT_TRUE(d.screenAsleep);

    d = logic.update(true, usb, true, 40000, 20);  // plugged in again
    TEST_ASSERT_TRUE(d.activeChanged);
    TEST_ASSERT_FALSE(d.active);
    TEST_ASSERT_TRUE(d.applyWifi);
    TEST_ASSERT_FALSE(d.wifiSaving);
    TEST_ASSERT_FALSE(d.screenAsleep);
}

void test_power_save_setting_and_wifi() {
    PowerSaveLogic logic;
    PowerSaveDecision d = logic.update(false, onBattery(80), true, 1000, 20);  // setting off
    TEST_ASSERT_FALSE(d.active);
    TEST_ASSERT_FALSE(d.wifiSaving);

    d = logic.update(true, onBattery(80), false, 2000, 20);  // setup network: Wi-Fi left alone
    TEST_ASSERT_TRUE(d.active);
    TEST_ASSERT_FALSE(d.applyWifi);
    d = logic.update(true, onBattery(80), true, 3000, 20);   // home Wi-Fi again: applied
    TEST_ASSERT_TRUE(d.applyWifi);
    TEST_ASSERT_TRUE(d.wifiSaving);
    d = logic.update(true, onBattery(80), false, 4000, 20);  // disconnected...
    d = logic.update(true, onBattery(80), true, 5000, 20);   // ...reconnected: applied again
    TEST_ASSERT_TRUE(d.applyWifi);
}

void test_power_save_low_battery_warned_once() {
    PowerSaveLogic logic;
    TEST_ASSERT_FALSE(logic.update(true, onBattery(25), true, 0, 20).batteryBecameLow);
    TEST_ASSERT_TRUE(logic.update(true, onBattery(19), true, 5000, 20).batteryBecameLow);
    TEST_ASSERT_FALSE(logic.update(true, onBattery(18), true, 10000, 20).batteryBecameLow);  // once
    BatteryStatus charging = onBattery(18);
    charging.externalPower = true;
    TEST_ASSERT_FALSE(logic.update(true, charging, true, 15000, 20).batteryBecameLow);
    TEST_ASSERT_TRUE(logic.update(true, onBattery(17), true, 20000, 20).batteryBecameLow);  // low again
}

void test_wifi_scan_steps() {
    WifiScanState state;
    TEST_ASSERT_TRUE(nextWifiScanStep(state, false, -2, 0, 30000) == WifiScanStep::Start);
    state.started = true;  // started by the web server
    state.startedAtMs = 0;
    TEST_ASSERT_TRUE(nextWifiScanStep(state, true, -1, 1000, 30000) == WifiScanStep::Wait);
    TEST_ASSERT_TRUE(nextWifiScanStep(state, false, 0, 2000, 30000) == WifiScanStep::StartHidden);
    TEST_ASSERT_TRUE(nextWifiScanStep(state, false, 0, 4000, 30000) == WifiScanStep::Report);  // tried once
    TEST_ASSERT_FALSE(state.started);
    TEST_ASSERT_TRUE(nextWifiScanStep(state, false, 0, 5000, 30000) == WifiScanStep::Start);   // new request

    state.started = true;
    state.startedAtMs = 5000;
    TEST_ASSERT_TRUE(nextWifiScanStep(state, false, 4, 6000, 30000) == WifiScanStep::Report);  // networks found
    state.started = true;
    state.startedAtMs = 0;
    TEST_ASSERT_TRUE(nextWifiScanStep(state, false, 4, 40000, 30000) == WifiScanStep::Start);  // too old
}

void test_backup_upload_one_at_a_time() {
    BackupUploadGuard guard(10000);
    int first = 0, second = 0;  // two requests (only their addresses are used)

    TEST_ASSERT_TRUE(guard.begin(&first, 0));
    TEST_ASSERT_TRUE(guard.receiving(&first, 100));
    TEST_ASSERT_FALSE(guard.begin(&second, 200));       // another tab: refused
    TEST_ASSERT_FALSE(guard.receiving(&second, 300));
    guard.finish(&second, true);                        // ignored: not the writer
    TEST_ASSERT_TRUE(guard.take(&second) == BackupUploadGuard::Result::Busy);
    guard.finish(&first, true);
    TEST_ASSERT_TRUE(guard.take(&second) == BackupUploadGuard::Result::Invalid);  // not its file
    TEST_ASSERT_TRUE(guard.take(&first) == BackupUploadGuard::Result::Ok);
    TEST_ASSERT_TRUE(guard.take(&first) == BackupUploadGuard::Result::Invalid);   // once only
}

void test_backup_upload_dropped_or_stalled() {
    BackupUploadGuard guard(10000);
    int first = 0, second = 0;
    TEST_ASSERT_TRUE(guard.begin(&first, 0));
    guard.finish(&first, false);                        // too big or not JSON
    TEST_ASSERT_TRUE(guard.take(&first) == BackupUploadGuard::Result::Invalid);

    TEST_ASSERT_TRUE(guard.begin(&first, 1000));        // stops sending...
    TEST_ASSERT_TRUE(guard.begin(&second, 12000));      // ...forgotten after 10 s
    guard.finish(&second, true);
    TEST_ASSERT_TRUE(guard.take(&second) == BackupUploadGuard::Result::Ok);
}

// Feeds the same voltage for some minutes (one measurement every 10 s); returns the last answer.
static bool feedMinutes(PowerSourceEstimator &source, uint16_t millivolts, int minutes) {
    bool external = false;
    for (int i = 0; i < minutes * 6; ++i) external = source.add(millivolts);
    return external;
}

void test_power_source_full_battery_on_usb() {
    PowerSourceEstimator source;  // board on the bench: cable and battery, battery at ~92 %
    TEST_ASSERT_TRUE(feedMinutes(source, 4120, 60));
    TEST_ASSERT_TRUE(source.add(4190));                 // charging again (above 4.15 V)
    TEST_ASSERT_TRUE(feedMinutes(source, 4180, 10));
    TEST_ASSERT_TRUE(feedMinutes(source, 4110, 20));    // charger stopped: settles, still plugged in
}

void test_power_source_unplugged() {
    PowerSourceEstimator source;
    TEST_ASSERT_TRUE(feedMinutes(source, 3950, 10));    // half charged, plugged in
    TEST_ASSERT_TRUE(feedMinutes(source, 3940, 2));     // small move: noise
    TEST_ASSERT_FALSE(feedMinutes(source, 3925, 2));    // dropped by 25 mV: on battery
    TEST_ASSERT_FALSE(feedMinutes(source, 3925, 40));   // flat afterwards: still on battery
    TEST_ASSERT_TRUE(feedMinutes(source, 3960, 3));     // plugged in again: rises
}

void test_power_source_unplugged_when_full() {
    PowerSourceEstimator source;
    TEST_ASSERT_TRUE(feedMinutes(source, 4180, 5));
    TEST_ASSERT_TRUE(feedMinutes(source, 4100, 10));    // above 4.05 V: a drop proves nothing
    TEST_ASSERT_FALSE(feedMinutes(source, 4040, 2));    // below: discharging
}

void test_power_source_low_battery() {
    PowerSourceEstimator source;  // started on an almost empty battery, voltage flat
    TEST_ASSERT_TRUE(feedMinutes(source, 3650, 5));     // not sure yet
    TEST_ASSERT_FALSE(feedMinutes(source, 3650, 10));   // low and not rising: on battery
    TEST_ASSERT_TRUE(feedMinutes(source, 3690, 5));     // charging: rises
}

void test_page_picker_loops() {
    PagePicker picker(5);  // one page every 5 s
    TEST_ASSERT_EQUAL_INT(0, picker.current(0, 3));
    TEST_ASSERT_EQUAL_INT(1, picker.current(5, 3));
    TEST_ASSERT_EQUAL_INT(2, picker.current(14, 3));
    TEST_ASSERT_EQUAL_INT(0, picker.current(15, 3));   // back to the first page
    TEST_ASSERT_EQUAL_INT(1, picker.current(15, 2));   // fewer pages: wraps around
    TEST_ASSERT_EQUAL_INT(0, picker.current(15, 0));   // nothing drawn yet
}

void test_page_picker_previous_next() {
    PagePicker picker(5);
    picker.next(7);                                   // page 1 shown at 7 s: page 2
    TEST_ASSERT_EQUAL_INT(2, picker.current(7, 4));
    TEST_ASSERT_EQUAL_INT(2, picker.current(11, 4));  // stays a full period
    TEST_ASSERT_EQUAL_INT(3, picker.current(12, 4));  // then the loop goes on
    picker.previous(12);
    TEST_ASSERT_EQUAL_INT(2, picker.current(12, 4));
    PagePicker first(5);
    first.previous(0);                                // before the first page: the last one
    TEST_ASSERT_EQUAL_INT(3, first.current(0, 4));
}

void test_page_picker_hold_and_loop() {
    PagePicker picker(5);
    picker.hold(6);                                   // page 1 shown: held
    TEST_ASSERT_TRUE(picker.held());
    TEST_ASSERT_EQUAL_INT(1, picker.current(60, 4));  // still page 1 much later
    picker.next(60);
    TEST_ASSERT_EQUAL_INT(2, picker.current(100, 4)); // held on the new page
    picker.previous(100);
    picker.previous(100);
    TEST_ASSERT_EQUAL_INT(0, picker.current(100, 4));
    picker.loop(100);                                 // loops again from page 0
    TEST_ASSERT_FALSE(picker.held());
    TEST_ASSERT_EQUAL_INT(0, picker.current(104, 4));
    TEST_ASSERT_EQUAL_INT(1, picker.current(105, 4));
}

void test_dev_version_detected() {
    TEST_ASSERT_TRUE(isDevVersion("0.1.0-dev"));
    TEST_ASSERT_FALSE(isDevVersion("0.1.0"));
    TEST_ASSERT_FALSE(isDevVersion("dev"));
}

void test_newer_version() {
    TEST_ASSERT_TRUE(isNewerVersion("v0.2.0", "0.1.0"));
    TEST_ASSERT_TRUE(isNewerVersion("0.1.10", "0.1.9"));      // numbers, not text
    TEST_ASSERT_TRUE(isNewerVersion("1.0.0", "0.9.9"));
    TEST_ASSERT_TRUE(isNewerVersion("0.1.0", "0.1.0-dev"));   // the release after its dev builds
    TEST_ASSERT_FALSE(isNewerVersion("v0.1.0", "0.1.0"));     // same version
    TEST_ASSERT_FALSE(isNewerVersion("0.1.0", "0.2.0-dev"));  // dev build of a later version
    TEST_ASSERT_FALSE(isNewerVersion("0.1.0", "0.2.0"));
}
void test_guest_device_list() {
    const auto ids = parseGuestDevices("a1b2c3,D4E5F6,a1b2c3,,zz1234,abc,1234567,0f0f0f");
    TEST_ASSERT_EQUAL(3, ids.size());  // duplicate, empty, non hex, too short and too long ignored
    TEST_ASSERT_EQUAL_STRING("a1b2c3", ids[0].c_str());
    TEST_ASSERT_EQUAL_STRING("d4e5f6", ids[1].c_str());  // lower case
    TEST_ASSERT_EQUAL_STRING("0f0f0f", ids[2].c_str());
    TEST_ASSERT_EQUAL_STRING("a1b2c3,d4e5f6,0f0f0f", joinGuestDevices(ids).c_str());
    TEST_ASSERT_EQUAL(0, parseGuestDevices("").size());
    TEST_ASSERT_EQUAL_STRING("", joinGuestDevices({}).c_str());
}

// Addresses written as 0xAABBCCDD, the same way for the board, the client and the mask.
void test_guest_home_network() {
    const uint32_t board = 0xC0A80114;  // 192.168.1.20
    const uint32_t mask = 0xFFFFFF00;   // 255.255.255.0
    TEST_ASSERT_TRUE(isSameSubnet(0xC0A80142, board, mask));    // 192.168.1.66
    TEST_ASSERT_FALSE(isSameSubnet(0xC0A80242, board, mask));   // 192.168.2.66: other network
    TEST_ASSERT_FALSE(isSameSubnet(0x08080808, board, mask));   // Internet address
    TEST_ASSERT_FALSE(isSameSubnet(0xC0A80142, board, 0));      // no mask: not connected
    TEST_ASSERT_FALSE(isSameSubnet(0xC0A80142, 0, mask));       // board without address
    TEST_ASSERT_FALSE(isSameSubnet(0, board, mask));
}

void test_guest_urls() {
    TEST_ASSERT_TRUE(isGuestUrl("/guest.html"));
    TEST_ASSERT_TRUE(isGuestUrl("/a/C-nyxBVe.js"));
    TEST_ASSERT_TRUE(isGuestUrl("/api/guest/devices"));
    TEST_ASSERT_TRUE(isGuestUrl("/api/guest/action"));
    TEST_ASSERT_FALSE(isGuestUrl("/api/guest"));      // settings of the guest page: admin only
    TEST_ASSERT_FALSE(isGuestUrl("/api/action"));
    TEST_ASSERT_FALSE(isGuestUrl("/api/devices"));
    TEST_ASSERT_FALSE(isGuestUrl("/"));
    TEST_ASSERT_FALSE(isGuestUrl("/ws"));
    TEST_ASSERT_FALSE(isGuestUrl("/guest.html/../index.html"));
    TEST_ASSERT_FALSE(isGuestUrl("/a/../../1W.json"));          // would read the device keys
    TEST_ASSERT_FALSE(isGuestUrl("/a/..\\..\\1W.json"));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_aes_fips197);
    RUN_TEST(test_hex_round_trip);
    RUN_TEST(test_hex_odd_length_rejected);
    RUN_TEST(test_hex_too_long_rejected);
    RUN_TEST(test_hex_non_hex_rejected);
    RUN_TEST(test_1w_initial_value_layout);
    RUN_TEST(test_initial_value_needs_a_mode);
    RUN_TEST(test_1w_hmac_is_aes_of_initial_value);
    RUN_TEST(test_1w_hmac_changes_with_sequence);
    RUN_TEST(test_1w_key_encryption_round_trip);
    RUN_TEST(test_blind_opens_with_time);
    RUN_TEST(test_blind_closes_and_stops);
    RUN_TEST(test_blind_closes_with_its_own_time);
    RUN_TEST(test_blind_without_travel_time_does_not_move);
    RUN_TEST(test_blind_position_is_clamped);
    RUN_TEST(test_topic_blind_command);
    RUN_TEST(test_tokenize);
    RUN_TEST(test_hex_command_byte);
    RUN_TEST(test_topic_other_shapes_rejected);
    RUN_TEST(test_battery_percent);
    RUN_TEST(test_battery_power_source);
    RUN_TEST(test_power_save_on_battery);
    RUN_TEST(test_power_save_setting_and_wifi);
    RUN_TEST(test_power_save_low_battery_warned_once);
    RUN_TEST(test_wifi_scan_steps);
    RUN_TEST(test_backup_upload_one_at_a_time);
    RUN_TEST(test_backup_upload_dropped_or_stalled);
    RUN_TEST(test_power_source_full_battery_on_usb);
    RUN_TEST(test_power_source_unplugged);
    RUN_TEST(test_power_source_unplugged_when_full);
    RUN_TEST(test_power_source_low_battery);
    RUN_TEST(test_page_picker_loops);
    RUN_TEST(test_page_picker_previous_next);
    RUN_TEST(test_page_picker_hold_and_loop);
    RUN_TEST(test_dev_version_detected);
    RUN_TEST(test_newer_version);
    RUN_TEST(test_frame_airtime);
    RUN_TEST(test_guest_device_list);
    RUN_TEST(test_guest_home_network);
    RUN_TEST(test_guest_urls);
    run_device_tests();  // test_devices.cpp
    run_security_tests();  // test_security.cpp
    run_mqtt_tests();  // test_mqtt.cpp
    return UNITY_END();
}
