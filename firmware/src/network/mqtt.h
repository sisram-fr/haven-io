// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit): discovery functions no longer take the blind key.
// Modified by sqidram (2026) for Haven-io (audit): MQTT settings shared between tasks (getMqttSettings/setMqttSettings).
// Modified by sqidram (2026) for Haven-io (audit, quality): unused MQTT_PREFIX_LEN removed.
// Modified by sqidram (2026) for Haven-io: blind discovery with its class and room; physical remotes as Home Assistant devices with an event entity; closing time; radio diagnostics (scan, discovered and unknown devices, send time, remote signal).
#ifndef MQTT_HANDLER_H
#define MQTT_HANDLER_H
#include "user_config.h"
#include <cstddef>
#include <cstdint>
#include <string>

// haven-io: start of all topics ("havenio/") and its length, to split received topics.
#define MQTT_PREFIX MQTT_BASE_TOPIC "/"

/* MQTT support can be enabled or disabled via the `MQTT` define in
 * `user_config.h`.  When disabled, this header becomes effectively empty so
 * other source files can include it unconditionally. */

#if defined(MQTT)

#include <AsyncMqttClient.h>
#include <ArduinoJson.h>

extern AsyncMqttClient mqttClient;

// haven-io (audit E2): MQTT settings, safe to read and change from any task.
// After a change, the MQTT task disconnects and reconnects with the new settings.
struct MqttSettings {
    std::string server;
    uint16_t port;
    std::string user;
    std::string password;
    std::string clientId;
    std::string discoveryTopic;
};
MqttSettings getMqttSettings();
void setMqttSettings(const MqttSettings &settings);  // saved in NVS
std::string mqttDiscoveryTopic();

void initMqtt();
void connectToMqtt();  // asks the MQTT task to connect now
// haven-io: what Home Assistant needs to know about a blind.
struct BlindDiscovery {
    std::string id;           // radio address, 6 hex characters
    std::string name;
    std::string deviceClass;  // cover class: shutter, blind, window...
    std::string area;         // room, "" = none
    uint32_t travelTime;      // seconds to open
    uint32_t travelTimeDown;  // seconds to close
};
void publishBlindDiscovery(const BlindDiscovery &blind);  // cover, its buttons and travel time
// haven-io: a physical remote linked in RemoteMap.json is a device with an event entity
// (open, close, stop, vent, force), to trigger any automation.
void publishRemoteDiscovery(const std::string &id, const std::string &name);
void removeRemoteDiscovery(const std::string &id);
void publishRemoteEvent(const std::string &id, const char *button);
void publishRemoteSignal(const std::string &id, int16_t rssiDbm);  // signal of its last press
// haven-io: radio diagnostics of the gateway: "Scan 2W" button, discovered devices,
// unknown devices heard, radio send time over the last hour.
void publishDiscoveredDevices();
void handleMqttConnect();
void publishCoverState(const std::string &id, const char *state);
void publishCoverPosition(const std::string &id, float position);
namespace IOHC { class iohcPacket; }
// haven-io: each radio frame received (RX) or sent (TX) is published on "havenio/log"
// and visible in Home Assistant (event entity). From djbenbe, commit c527334.
void publishRadioLogEvent(const IOHC::iohcPacket *packet, const char *direction);
void publishVersionInfo();
void removeDiscovery(const std::string &id);

#endif // MQTT

#if !defined(MQTT)
inline void publishVersionInfo() {}
#endif

#endif // MQTT_HANDLER_H
