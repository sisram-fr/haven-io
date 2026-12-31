// haven-io: tests of the MQTT side without a broker: topic names, decoding of the received
// commands (security notes C5 and F1), reconnection rules, and the Home Assistant discovery
// (unique IDs and topics that must never change once boards are installed).
#include <unity.h>
#include <algorithm>
#include <set>
#include <string>
#include <vector>
#include <ArduinoJson.h>

#include "../../src/network/mqtt_command.cpp"
#include "../../src/network/mqtt_reconnect_logic.cpp"
#include "../../src/network/ha_discovery.cpp"

namespace {

// Records what would be sent to the broker.
class FakePublisher final : public MqttPublisher {
public:
    struct Message {
        std::string topic;
        std::string payload;
        bool retain;
        Qos qos;
    };
    std::vector<Message> sent;

    const Message *find(const std::string &topic) const {
        for (const auto &m : sent) {
            if (m.topic == topic) return &m;
        }
        return nullptr;
    }
    JsonDocument json(const std::string &topic) const {
        JsonDocument doc;
        const Message *m = find(topic);
        TEST_ASSERT_NOT_NULL_MESSAGE(m, topic.c_str());
        TEST_ASSERT_FALSE(deserializeJson(doc, m->payload));
        return doc;
    }
    // Topics that received a non-empty retained message.
    std::set<std::string> retainedTopics() const {
        std::set<std::string> topics;
        for (const auto &m : sent) {
            if (m.retain && !m.payload.empty()) topics.insert(m.topic);
        }
        return topics;
    }
    std::set<std::string> clearedTopics() const {
        std::set<std::string> topics;
        for (const auto &m : sent) {
            if (m.retain && m.payload.empty()) topics.insert(m.topic);
        }
        return topics;
    }

private:
    bool send(const std::string &topic, std::string_view payload, bool retain, Qos qos) override {
        sent.push_back({topic, std::string(payload), retain, qos});
        return true;
    }
};

const GatewayIdentity GATEWAY{"0.3.0", "LilyGo T3 V1.6.1", "192.168.1.20", "AA:BB:CC:DD:EE:FF", false};
const BlindDiscovery BLIND{"a1b2c3", "Volet Salon", "shutter", "Salon", 30, 25};
const std::string HA_STATUS = "homeassistant/status";

MqttCommand decode(const std::string &topic, const std::string &payload, bool retained = false) {
    return decodeMqttCommand(topic, payload, payload.size(), true, retained, HA_STATUS);
}

}  // namespace

// ---- Topics ----

void test_mqtt_topic_names() {
    TEST_ASSERT_EQUAL_STRING("havenio/status", AVAILABILITY_TOPIC);
    TEST_ASSERT_EQUAL_STRING("havenio/a1b2c3/position/set", blindTopic("a1b2c3", "position/set").c_str());
    TEST_ASSERT_EQUAL_STRING("havenio/remote/d4e5f6/event", remoteEventTopic("d4e5f6").c_str());
    TEST_ASSERT_EQUAL_STRING("havenio/remote/d4e5f6/rssi", remoteSignalTopic("d4e5f6").c_str());
    TEST_ASSERT_EQUAL_STRING("homeassistant/status", homeAssistantStatusTopic("homeassistant").c_str());
    TEST_ASSERT_EQUAL_STRING("ha/sensor/havenio_frame/state", frameStateTopic("ha").c_str());
}

// ---- Received commands ----

void test_mqtt_command_buttons() {
    using A = MqttCommand::Action;
    const struct { const char *payload; A action; } cases[] = {
        {"OPEN", A::Open}, {"close", A::Close}, {"Stop", A::Stop}, {"vent", A::Vent}, {"FORCE", A::Force}};
    for (const auto &c : cases) {
        const MqttCommand command = decode("havenio/a1b2c3/set", c.payload);
        TEST_ASSERT_TRUE(command.kind == MqttCommand::Kind::Blind);
        TEST_ASSERT_TRUE(command.action == c.action);
        TEST_ASSERT_EQUAL_STRING("a1b2c3", command.blindId.c_str());
    }
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/set", "dance").kind == MqttCommand::Kind::Unknown);
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/pair", "PRESS").action == A::Pair);
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/add", "PRESS").action == A::Add);
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/remove", "PRESS").action == A::Remove);
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/jump", "1").kind == MqttCommand::Kind::Unknown);
    TEST_ASSERT_TRUE(decode("other/a1b2c3/set", "open").kind == MqttCommand::Kind::Unknown);
}

// Home Assistant: 100 = open; the radio counts the other way. Out of range values are clamped.
void test_mqtt_command_position() {
    const struct { const char *payload; uint32_t radio; } cases[] = {
        {"100", 0}, {"0", 100}, {"30", 70}, {"150", 0}, {"-5", 100}};
    for (const auto &c : cases) {
        const MqttCommand command = decode("havenio/a1b2c3/position/set", c.payload);
        TEST_ASSERT_TRUE(command.action == MqttCommand::Action::Position);
        TEST_ASSERT_EQUAL_UINT32(c.radio, command.value);
    }
    // Not a number: refused (before: read as 0, which closed the blind).
    for (const char *broken : {"abc", "4x", " "}) {
        TEST_ASSERT_TRUE(decode("havenio/a1b2c3/position/set", broken).kind == MqttCommand::Kind::Unknown);
    }
}

void test_mqtt_command_travel_times() {
    MqttCommand command = decode("havenio/a1b2c3/travel_time/set", "25");
    TEST_ASSERT_TRUE(command.action == MqttCommand::Action::OpeningTime);
    TEST_ASSERT_EQUAL_UINT32(25, command.value);
    command = decode("havenio/a1b2c3/travel_time_down/set", "40");
    TEST_ASSERT_TRUE(command.action == MqttCommand::Action::ClosingTime);
    TEST_ASSERT_EQUAL_UINT32(40, command.value);
    for (const char *refused : {"0", "-3", "abc"}) {
        TEST_ASSERT_TRUE(decode("havenio/a1b2c3/travel_time/set", refused).kind == MqttCommand::Kind::Unknown);
    }
}

// C5: only short commands in one part; F1: a command kept by the broker is never run.
void test_mqtt_command_safety() {
    using K = MqttCommand::Kind;
    const std::string longPayload(MQTT_MAX_COMMAND_PAYLOAD + 1, '1');
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/position/set", longPayload).kind == K::Refused);
    TEST_ASSERT_TRUE(decodeMqttCommand("havenio/a1b2c3/set", "op", 4, false, false, HA_STATUS).kind == K::Refused);
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/set", "open", true).kind == K::StaleRetained);
    TEST_ASSERT_TRUE(decode("havenio/a1b2c3/set", "").kind == K::Empty);  // our own clearing
    TEST_ASSERT_TRUE(decode(SCAN_2W_TOPIC, "").kind == K::Empty);         // not a press
    TEST_ASSERT_TRUE(decode(SCAN_2W_TOPIC, "PRESS").kind == K::Scan2W);
    // Home Assistant's "online" is usually retained: it still counts.
    TEST_ASSERT_TRUE(decode(HA_STATUS, "online", true).kind == K::HomeAssistantOnline);
    TEST_ASSERT_TRUE(decode(HA_STATUS, "offline").kind == K::HomeAssistantOther);
}

// ---- Reconnection ----

void test_mqtt_retry_delay_grows() {
    TEST_ASSERT_EQUAL_UINT32(5000, mqttRetryDelayMs(0));
    TEST_ASSERT_EQUAL_UINT32(10000, mqttRetryDelayMs(1));
    TEST_ASSERT_EQUAL_UINT32(20000, mqttRetryDelayMs(2));
    TEST_ASSERT_EQUAL_UINT32(40000, mqttRetryDelayMs(3));
    TEST_ASSERT_EQUAL_UINT32(60000, mqttRetryDelayMs(4));
    TEST_ASSERT_EQUAL_UINT32(60000, mqttRetryDelayMs(1000));
}

void test_mqtt_next_step() {
    MqttLinkView link{};
    link.closed = true;
    link.wifiConnected = true;
    link.serverConfigured = true;
    link.nowMs = 100000;
    link.lastAttemptMs = 96000;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Wait);     // 4 s after the last attempt
    link.connectRequested = true;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Connect);  // asked: at once
    link.connectRequested = false;
    link.lastAttemptMs = 95000;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Connect);  // 5 s: retry
    link.failures = 3;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Wait);     // 3 failures: 40 s
    link.lastAttemptMs = 4294967000u;                           // millis() wrapped around
    link.nowMs = 39704;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Connect);
    link.wifiConnected = false;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Wait);
    link.wifiConnected = true;
    link.serverConfigured = false;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Wait);

    // New settings: close first, once; change them only when closed.
    link.serverConfigured = true;
    link.reconfigure = true;
    link.closed = false;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Disconnect);
    link.disconnectSent = true;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::Wait);
    link.closed = true;
    TEST_ASSERT_TRUE(nextMqttStep(link) == MqttStep::ApplySettings);
}

// ---- Home Assistant discovery ----

// The IDs and topics of a blind's entities: changing one creates new entities in Home Assistant.
void test_ha_blind_entities_fixed() {
    FakePublisher out;
    HaDiscovery(out, "homeassistant", GATEWAY).publishBlind(BLIND);

    const std::set<std::string> expected = {
        "homeassistant/cover/havenio_a1b2c3/config",
        "homeassistant/button/havenio_a1b2c3_pair/config",
        "homeassistant/button/havenio_a1b2c3_add/config",
        "homeassistant/button/havenio_a1b2c3_remove/config",
        "homeassistant/number/havenio_a1b2c3_travel_time/config",
        "homeassistant/number/havenio_a1b2c3_travel_time_down/config",
        "havenio/a1b2c3/travel_time",
        "havenio/a1b2c3/travel_time_down",
    };
    TEST_ASSERT_TRUE(out.retainedTopics() == expected);
    TEST_ASSERT_EQUAL_STRING("30", out.find("havenio/a1b2c3/travel_time")->payload.c_str());
    TEST_ASSERT_EQUAL_STRING("25", out.find("havenio/a1b2c3/travel_time_down")->payload.c_str());

    JsonDocument cover = out.json("homeassistant/cover/havenio_a1b2c3/config");
    TEST_ASSERT_TRUE(cover["name"].isNull());
    TEST_ASSERT_EQUAL_STRING("havenio_a1b2c3", cover["unique_id"]);
    TEST_ASSERT_EQUAL_STRING("havenio/a1b2c3/set", cover["command_topic"]);
    TEST_ASSERT_EQUAL_STRING("havenio/a1b2c3/position/set", cover["set_position_topic"]);
    TEST_ASSERT_EQUAL_STRING("havenio/status", cover["availability_topic"]);
    TEST_ASSERT_EQUAL_STRING("shutter", cover["device_class"]);
    TEST_ASSERT_FALSE(cover["retain"].as<bool>());  // F1: commands not kept by the broker
    TEST_ASSERT_EQUAL_STRING("havenio_a1b2c3", cover["device"]["identifiers"]);
    TEST_ASSERT_EQUAL_STRING("havenio_gateway", cover["device"]["via_device"]);
    TEST_ASSERT_EQUAL_STRING("Salon", cover["device"]["suggested_area"]);

    JsonDocument remove = out.json("homeassistant/button/havenio_a1b2c3_remove/config");
    TEST_ASSERT_FALSE(remove["enabled_by_default"].as<bool>());  // not pressed by mistake
    TEST_ASSERT_EQUAL_STRING("havenio/a1b2c3/remove", remove["command_topic"]);
    JsonDocument closing = out.json("homeassistant/number/havenio_a1b2c3_travel_time_down/config");
    TEST_ASSERT_EQUAL_STRING("havenio/a1b2c3/travel_time_down/set", closing["command_topic"]);
}

// Removing a blind or a remote clears every retained topic its discovery created.
void test_ha_remove_clears_everything() {
    FakePublisher created;
    HaDiscovery(created, "homeassistant", GATEWAY).publishBlind(BLIND);
    FakePublisher removed;
    HaDiscovery(removed, "homeassistant", GATEWAY).removeBlind(BLIND.id);
    TEST_ASSERT_TRUE(created.retainedTopics() == removed.clearedTopics());

    FakePublisher remoteCreated;
    HaDiscovery remotes(remoteCreated, "homeassistant", GATEWAY);
    remotes.publishRemote("d4e5f6", "Remote salon");
    FakePublisher remoteRemoved;
    HaDiscovery(remoteRemoved, "homeassistant", GATEWAY).removeRemote("d4e5f6");
    std::set<std::string> expected = remoteCreated.retainedTopics();
    expected.insert(remoteSignalTopic("d4e5f6"));  // its last signal value too
    TEST_ASSERT_TRUE(expected == remoteRemoved.clearedTopics());
}

void test_ha_gateway_entities_fixed() {
    FakePublisher out;
    HaDiscovery(out, "homeassistant", GATEWAY).publishGateway();
    const std::set<std::string> expected = {
        "homeassistant/sensor/havenio_free_mem/config",
        "homeassistant/sensor/havenio_ip/config",
        "homeassistant/sensor/havenio_wifi_rssi/config",
        "homeassistant/sensor/havenio_frame/config",
        "homeassistant/event/havenio_radio_log/config",
        "homeassistant/sensor/havenio_version/config",
        "homeassistant/update/havenio_firmware_update/config",
        "homeassistant/button/havenio_scan_2w/config",
        "homeassistant/sensor/havenio_discovered/config",
        "homeassistant/sensor/havenio_unknown_devices/config",
        "homeassistant/sensor/havenio_tx_airtime/config",
    };
    TEST_ASSERT_TRUE(out.retainedTopics() == expected);  // no battery on this board
    // the entities of the builds before 0.1.0 are removed
    TEST_ASSERT_TRUE(out.clearedTopics().count("homeassistant/sensor/havenio_latest_version/config") == 1);

    JsonDocument rssi = out.json("homeassistant/sensor/havenio_wifi_rssi/config");
    TEST_ASSERT_EQUAL_STRING("dBm", rssi["unit_of_measurement"]);
    TEST_ASSERT_EQUAL_STRING("measurement", rssi["state_class"]);
    JsonObject device = rssi["device"];
    TEST_ASSERT_EQUAL_STRING("havenio_gateway", device["identifiers"]);
    TEST_ASSERT_EQUAL_STRING("0.3.0", device["sw_version"]);
    TEST_ASSERT_EQUAL_STRING("http://192.168.1.20", device["configuration_url"]);
    TEST_ASSERT_EQUAL_STRING("AA:BB:CC:DD:EE:FF", device["connections"][0][1]);
    TEST_ASSERT_TRUE(out.json("homeassistant/sensor/havenio_ip/config")["state_class"].isNull());

    GatewayIdentity withBattery = GATEWAY;
    withBattery.hasBattery = true;
    FakePublisher battery;
    HaDiscovery(battery, "homeassistant", withBattery).publishGateway();
    TEST_ASSERT_EQUAL(expected.size() + 3, battery.retainedTopics().size());
    TEST_ASSERT_NOT_NULL(battery.find("homeassistant/binary_sensor/havenio_external_power/config"));
}

void run_mqtt_tests() {
    RUN_TEST(test_mqtt_topic_names);
    RUN_TEST(test_mqtt_command_buttons);
    RUN_TEST(test_mqtt_command_position);
    RUN_TEST(test_mqtt_command_travel_times);
    RUN_TEST(test_mqtt_command_safety);
    RUN_TEST(test_mqtt_retry_delay_grows);
    RUN_TEST(test_mqtt_next_step);
    RUN_TEST(test_ha_blind_entities_fixed);
    RUN_TEST(test_ha_remove_clears_everything);
    RUN_TEST(test_ha_gateway_entities_fixed);
}
