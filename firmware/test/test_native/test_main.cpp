// haven-io: unit tests, run without an ESP32 board (locally and in the CI).
// Run:  pio test -e native
// They check the computations that do not depend on the hardware: AES,
// hex conversions, 1W initial value and signature, blind position estimate,
// MQTT topic parsing, firmware version comparison, battery level and power source, radio send time, guest page rules.
// Modified by sqidram (2026) for Haven-io (audit): tests of the bounded hex parsing (too long, not hex).
// Modified by sqidram (2026) for Haven-io (audit, quality): MQTT topic tests.
// Modified by sqidram (2026) for Haven-io (audit, architecture): log functions stubbed.
// Modified by sqidram (2026) for Haven-io: firmware version comparison tests.
// Modified by sqidram (2026) for Haven-io: battery level tests.
// Modified by sqidram (2026) for Haven-io: guest page tests (device list, home network, allowed URLs).
#include <unity.h>
#include <string.h>
#include <string>
#include <vector>

// The tested files are compiled directly here (they do not need the board).
#include "../../src/protocol/iohc_crypto.cpp"
#include "../../src/devices/blind_position.cpp"
#include "../../src/network/mqtt_topic.cpp"
#include "../../src/network/guest_access.cpp"
#include "../../src/core/firmware_version.h"
#include "../../src/core/battery.h"
#include "../../src/radio/tx_airtime.h"

// The log functions of the firmware (core/log_buffer.cpp needs the board): messages ignored.
void logDebug(const char *, ...) {}
void logInfo(const char *, ...) {}
void logWarning(const char *, ...) {}
void logError(const char *, ...) {}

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
    status.charging = true;
    TEST_ASSERT_FALSE(runsOnBattery(status));            // USB plugged in
    TEST_ASSERT_FALSE(batteryLow(status, 20));           // charging: not "low"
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
    RUN_TEST(test_topic_other_shapes_rejected);
    RUN_TEST(test_battery_percent);
    RUN_TEST(test_battery_power_source);
    RUN_TEST(test_dev_version_detected);
    RUN_TEST(test_newer_version);
    RUN_TEST(test_frame_airtime);
    RUN_TEST(test_guest_device_list);
    RUN_TEST(test_guest_home_network);
    RUN_TEST(test_guest_urls);
    return UNITY_END();
}
