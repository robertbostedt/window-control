// MQTT settings that are not secret: where the device connects and which
// topics it publishes to. A login, for when the broker requires one, goes in
// secrets.h (see secrets.example.h) or in the configuration portal.
#ifndef MQTT_CONFIG_H
#define MQTT_CONFIG_H

// Mosquitto broker on the Pi, without TLS. Server, port and prefix are the
// values used until others are saved in the configuration portal.
#define MQTT_SERVER "10.0.0.75"
#define MQTT_PORT "1883"
#define MQTT_PREFIX "sobhanasensors/feeds"

// Fixed client id, also the first part of every status text
#define MQTT_CLIENT_ID "fonsterstyrning-dhammasal"

// Topics under the prefix, one number per message, as the other sensors at
// the centre send them.

// One minute averages
#define FEED_CO2 "inomhusklimat-co2.dhammasal-co2"
#define FEED_TEMPERATURE "inomhusklimat-temp.dhammasal-temp"
#define FEED_HUMIDITY "inomhusklimat-fukt.dhammasal-fukt"

// Window buttons: 1 open, 0 closed, 0.5 stopped
#define FEED_HALL_1 "fonster.dhammasal-sal1"
#define FEED_HALL_2 "fonster.dhammasal-sal2"

// 1 when the device closes the window
#define FEED_HALL_1_AUTOCLOSE "fonster.dhammasal-sal1-autostangt"
#define FEED_HALL_2_AUTOCLOSE "fonster.dhammasal-sal2-autostangt"

// Startup text, and errors such as a sensor not responding
#define FEED_STATUS_LOG "status.log"
#define FEED_STATUS_EXCEPTION "status.exception"

#endif
