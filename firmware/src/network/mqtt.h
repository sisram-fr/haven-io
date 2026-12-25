// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit): discovery functions no longer take the blind key.
#ifndef MQTT_HANDLER_H
#define MQTT_HANDLER_H
#include "user_config.h"
#include <cstddef>

// haven-io: start of all topics ("havenio/") and its length, to split received topics.
#define MQTT_PREFIX MQTT_BASE_TOPIC "/"
constexpr size_t MQTT_PREFIX_LEN = sizeof(MQTT_PREFIX) - 1;

/* MQTT support can be enabled or disabled via the `MQTT` define in
 * `user_config.h`.  When disabled, this header becomes effectively empty so
 * other source files can include it unconditionally. */

#if defined(MQTT)

#include <AsyncMqttClient.h>
#include <ArduinoJson.h>

extern AsyncMqttClient mqttClient;

void initMqtt();
void connectToMqtt();
void publishDiscovery(const std::string &id, const std::string &name);
void publishTravelTimeDiscovery(const std::string &id, const std::string &name,
                                uint32_t travelTime);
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
