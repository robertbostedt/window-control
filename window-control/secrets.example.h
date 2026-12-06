// Copy this file to secrets.h in the same folder and fill it in. secrets.h is
// ignored by git, so the passwords never end up in the repository.
//
// Both parts are applied once: at the first start with new values here. What
// is saved later in the configuration portal stays until the values here
// change.

// WiFi network. With both set, the device switches to this network. An empty
// password is not applied.
#define DEFAULT_WIFI_SSID "network name"
#define DEFAULT_WIFI_PASSWORD ""

// MQTT login, for a broker that requires one, at most 40 characters each. An
// empty user is not applied: the device then connects without login, unless
// one is saved in the portal.
#define DEFAULT_MQTT_USER ""
#define DEFAULT_MQTT_PASSWORD ""
