// haven-io : tests automatiques lancés sur PC (sans carte ESP32).
// Lancer :  pio test -e native
// Ils vérifient les calculs qui ne dépendent pas du matériel : AES, CRC des trames,
// conversions hexadécimales, valeur initiale et signature 1W, estimation de position des volets.
#include <unity.h>
#include <string.h>
#include <string>
#include <vector>

// Les fichiers testés sont compilés directement ici (ils n'ont pas besoin de la carte).
#include "../../src/protocol/iohc_crypto.cpp"
#include "../../src/devices/blind_position.cpp"

void setUp() { g_fakeTimeUs = 0; }
void tearDown() {}

static std::vector<uint8_t> hex(const std::string &s) {
    std::vector<uint8_t> out(s.size() / 2);
    hexStringToBytes(s, out.data());
    return out;
}

// --- AES : vecteur officiel FIPS-197 (annexe C.1) ---
void test_aes_fips197() {
    auto key = hex("000102030405060708090a0b0c0d0e0f");
    auto block = hex("00112233445566778899aabbccddeeff");
    AES_ctx c;
    AES_init_ctx(&c, key.data());
    AES_ECB_encrypt(&c, block.data());
    TEST_ASSERT_EQUAL_STRING("69c4e0d86a7b0430d8cdb78070b4c55a", bytesToHexString(block.data(), 16).c_str());
}

// --- Conversions hexadécimales ---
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

// --- CRC des trames : CRC-16/KERMIT (valeur de contrôle officielle 0x2189) ---
void test_crc_check_value() {
    std::vector<uint8_t> data = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    TEST_ASSERT_EQUAL_HEX16(0x2189, iohcCrypto::radioPacketComputeCrc(data));
    TEST_ASSERT_EQUAL_HEX16(0x2189, iohcCrypto::radioPacketComputeCrc(data.data(), data.size()));
}

void test_crc_of_frame_with_its_crc_is_zero() {
    std::vector<uint8_t> frame = hex("f60000003fb60d1a00014300000000227f");
    uint16_t crc = iohcCrypto::radioPacketComputeCrc(frame);
    frame.push_back(crc & 0xFF);
    frame.push_back(crc >> 8);
    TEST_ASSERT_EQUAL_HEX16(0x0000, iohcCrypto::radioPacketComputeCrc(frame));
}

// --- Valeur initiale (IV) utilisée pour la signature 1W ---
void test_1w_initial_value_layout() {
    std::vector<uint8_t> frame = {0x2e, 0x00};  // commande 0x2E + donnée
    uint8_t seq[2] = {0x12, 0x34};
    auto iv = iohcCrypto::constructInitialValue(frame, nullptr, seq);
    TEST_ASSERT_EQUAL_size_t(16, iv.size());
    TEST_ASSERT_EQUAL_HEX8(0x2e, iv[0]);
    TEST_ASSERT_EQUAL_HEX8(0x00, iv[1]);
    for (int i = 2; i < 8; i++) TEST_ASSERT_EQUAL_HEX8(0x55, iv[i]);   // remplissage
    TEST_ASSERT_EQUAL_HEX8(0x12, iv[10]);                               // séquence
    TEST_ASSERT_EQUAL_HEX8(0x34, iv[11]);
    for (int i = 12; i < 16; i++) TEST_ASSERT_EQUAL_HEX8(0x55, iv[i]);
}

void test_initial_value_needs_a_mode() {
    std::vector<uint8_t> frame = {0x00};
    TEST_ASSERT_TRUE(iohcCrypto::constructInitialValue(frame, nullptr, nullptr).empty());
}

// --- Signature 1W = AES(clé, IV) ; les 6 premiers octets partent dans la trame ---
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

// --- Chiffrement de la clé 1W (commande 0x30) : chiffrer deux fois redonne la clé ---
void test_1w_key_encryption_round_trip() {
    const uint8_t node[3] = {0xB6, 0x0D, 0x1A};
    auto original = hex("00112233445566778899aabbccddeeff");
    std::vector<uint8_t> key = original;
    iohcCrypto::encrypt_1W_key(node, key.data());
    TEST_ASSERT_FALSE(memcmp(key.data(), original.data(), 16) == 0);
    iohcCrypto::encrypt_1W_key(node, key.data());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(original.data(), key.data(), 16);
}

// --- Estimation de la position d'un volet ---
void test_blind_opens_with_time() {
    IOHC::BlindPosition p(10);  // 10 s pour s'ouvrir complètement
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
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 75.0f, p.getPosition());  // arrêté : ne bouge plus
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

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_aes_fips197);
    RUN_TEST(test_hex_round_trip);
    RUN_TEST(test_hex_odd_length_rejected);
    RUN_TEST(test_crc_check_value);
    RUN_TEST(test_crc_of_frame_with_its_crc_is_zero);
    RUN_TEST(test_1w_initial_value_layout);
    RUN_TEST(test_initial_value_needs_a_mode);
    RUN_TEST(test_1w_hmac_is_aes_of_initial_value);
    RUN_TEST(test_1w_hmac_changes_with_sequence);
    RUN_TEST(test_1w_key_encryption_round_trip);
    RUN_TEST(test_blind_opens_with_time);
    RUN_TEST(test_blind_closes_and_stops);
    RUN_TEST(test_blind_without_travel_time_does_not_move);
    RUN_TEST(test_blind_position_is_clamped);
    return UNITY_END();
}
