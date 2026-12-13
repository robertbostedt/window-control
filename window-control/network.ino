// Broker address and default topic names are in mqtt_config.h

// ---------------------------------------------------------------------------
// Settings page of the portal
//
// Everything that can be changed in the menu on the device can be changed
// here too, together with settings that have no place in the menu.
// ---------------------------------------------------------------------------

enum {
  SECTION_WINDOWS,
  SECTION_DEVICE,
  SECTION_BROKER,
  SECTION_FEEDS,
  SECTION_COUNT
};

const char *sectionHtml[SECTION_COUNT] = {
  "<h3>Window control</h3>",
  "<h3>Device</h3>",
  "<h3>MQTT broker</h3>",
  "<h3>MQTT feeds</h3><p>Topic after the prefix. Empty: the default name. A single -: not sent.</p>"
};

// An on/off setting, shown as a list with OFF and ON. Stored with the menu
// settings by preferencesSave().
struct ChoiceSetting {
  int section;
  const char *id;  // portal field id, letters and digits only
  const char *label;
  int *value;
  char html[256];
};

ChoiceSetting choiceSettings[] = {
  {SECTION_WINDOWS, "mode", "Mode", &mode, ""},
  {SECTION_DEVICE, "led", "CO2 warning LED", &ledWarning, ""}
};

// A number. Stored with the menu settings by preferencesSave().
struct NumberSetting {
  int section;
  const char *id;
  const char *label;
  int *value;
  int min;
  int max;
  WiFiManagerParameter *param;
};

#define NUMBER_FIELD_LENGTH 6

NumberSetting numberSettings[] = {
  // The same settings, with the same names, as in the menu
  {SECTION_WINDOWS, "co2max", "CO2 Warning (ppm)", &co2UpperThreshold, 0, 10000, NULL},
  {SECTION_WINDOWS, "co2min", "CO2 Target (ppm)", &co2LowerThreshold, 0, 10000, NULL},
  {SECTION_WINDOWS, "tempmin", "Minimum Temperature (C)", &tempLowerThreshold, 0, 50, NULL},
  {SECTION_WINDOWS, "openmax", "Max Open Time (min)", &openTimeUpperThreshold, 0, 1440, NULL},
  {SECTION_WINDOWS, "openmin", "Min Open Time (min)", &openTimeLowerThreshold, 0, 1440, NULL},
  {SECTION_WINDOWS, "open2", "Hall 2 Open Time (min)", &openTime2Threshold, 0, 1440, NULL},
  // Not in the menu
  {SECTION_DEVICE, "screenoff", "Screen off after (s)", &screenTimeout, 5, 3600, NULL},
  {SECTION_DEVICE, "brightness", "Screen brightness (1-255)", &screenBrightness, 1, 255, NULL}
};

// A text. It is saved only when it differs from the firmware default, so a new
// default in a later firmware takes effect unless the text was changed here.
struct TextSetting {
  int section;
  const char *id;
  const char *space;     // NVS namespace
  const char *key;       // NVS key
  const char *label;
  const char *fallback;  // firmware default
  bool allowEmpty;       // an empty field is a value, not a request for the default
  String *value;
  int length;
  WiFiManagerParameter *param;
};

TextSetting textSettings[] = {
  {SECTION_BROKER, "mqttserver", "broker", "server", "MQTT server (empty: no MQTT)", MQTT_SERVER, true, &mqttServer, 40, NULL},
  {SECTION_BROKER, "mqttport", "broker", "port", "MQTT port", MQTT_PORT, false, &mqttPort, 6, NULL},
  {SECTION_BROKER, "mqttuser", "broker", "user", "MQTT user (empty: no login)", "", true, &mqttUser, 40, NULL},
  {SECTION_BROKER, "mqttprefix", "broker", "prefix", "MQTT topic prefix", MQTT_PREFIX, false, &mqttPrefix, 40, NULL},
  {SECTION_BROKER, "mqttclientid", "broker", "clientid", "MQTT client id, also first in status texts", MQTT_CLIENT_ID, false, &mqttClientId, 40, NULL},
  {SECTION_FEEDS, "feedco2", "feeds", "co2", "CO2, 1 minute average", FEED_CO2, false, &feedCo2, 60, NULL},
  {SECTION_FEEDS, "feedtemp", "feeds", "temp", "Temperature, 1 minute average", FEED_TEMPERATURE, false, &feedTemperature, 60, NULL},
  {SECTION_FEEDS, "feedhumidity", "feeds", "humidity", "Humidity, 1 minute average", FEED_HUMIDITY, false, &feedHumidity, 60, NULL},
  {SECTION_FEEDS, "feedhall1", "feeds", "hall1", "Hall 1 window button", FEED_HALL_1, false, &feedHall1, 60, NULL},
  {SECTION_FEEDS, "feedhall2", "feeds", "hall2", "Hall 2 window button", FEED_HALL_2, false, &feedHall2, 60, NULL},
  {SECTION_FEEDS, "feedauto1", "feeds", "auto1", "Hall 1 closed by the device", FEED_HALL_1_AUTOCLOSE, false, &feedHall1Autoclose, 60, NULL},
  {SECTION_FEEDS, "feedauto2", "feeds", "auto2", "Hall 2 closed by the device", FEED_HALL_2_AUTOCLOSE, false, &feedHall2Autoclose, 60, NULL},
  {SECTION_FEEDS, "feedlog", "feeds", "log", "Startup text", FEED_STATUS_LOG, false, &feedStatusLog, 60, NULL},
  {SECTION_FEEDS, "feedexception", "feeds", "exception", "Errors", FEED_STATUS_EXCEPTION, false, &feedStatusException, 60, NULL}
};

// The saved password is never put in the portal page, which anyone near the
// device can open: the access point has no password. The field starts empty.
WiFiManagerParameter paramMqttPassword("mqttpassword", "MQTT password (empty: keep the saved one)", "", 40, "autocomplete='off'");

bool portalFieldsReady = false;

// Status texts for status.log and status.exception, kept until MQTT is up
#define STATUS_QUEUE_SIZE 8
String statusQueue[STATUS_QUEUE_SIZE];
bool statusQueueException[STATUS_QUEUE_SIZE];
int statusQueueLength = 0;

// How many times the first text in the queue is tried. A text the broker
// never accepts would otherwise stay first for good, and every failed try
// closes the connection, so nothing else would be sent either.
#define STATUS_SEND_ATTEMPTS 3
int statusSendFailures = 0;

// Topic prefix without a trailing slash
void cleanMqttPrefix() {
  while (mqttPrefix.endsWith("/"))
    mqttPrefix.remove(mqttPrefix.length() - 1);
  if (mqttPrefix.length() == 0)
    mqttPrefix = MQTT_PREFIX;
}

String readSavedText(const char *space, const char *key, const char *fallback) {
  String value = fallback;
  preferences.begin(space, false);
  if (preferences.isKey(key))
    value = preferences.getString(key, fallback);
  preferences.end();
  return value;
}

// Keeps a text only when it differs from the firmware default
void saveText(const char *space, const char *key, const String &value, const char *fallback) {
  preferences.begin(space, false);
  if (value == fallback) {
    if (preferences.isKey(key))
      preferences.remove(key);
  } else if (!preferences.isKey(key) || preferences.getString(key, "") != value) {
    preferences.putString(key, value);
  }
  preferences.end();
}

// MQTT settings and feed names: the saved texts, or the firmware defaults.
// The old "mqtt" namespace holds the Adafruit IO settings and is not read.
void loadTextSettings() {
  for (auto &s : textSettings)
    *s.value = readSavedText(s.space, s.key, s.fallback);
  mqttPassword = readSavedText("broker", "password", "");
  cleanMqttPrefix();
}

// What a change of means connecting to the broker again
String brokerSignature() {
  return mqttServer + "\n" + mqttPort + "\n" + mqttUser + "\n" + mqttPassword + "\n" + mqttClientId;
}

// Put the current values in the portal fields. Called whenever a setting
// changes, also from the menu, so the page never shows an old value.
void updatePortalFields() {
  if (!portalFieldsReady)
    return;

  for (auto &s : choiceSettings) {
    snprintf(s.html, sizeof(s.html),
             "<label for='%s'>%s</label><br/><select id='%s' name='%s'>"
             "<option value='0'%s>OFF</option><option value='1'%s>ON</option></select>\n",
             s.id, s.label, s.id, s.id, *s.value ? "" : " selected", *s.value ? " selected" : "");
  }

  char number[12];
  for (auto &s : numberSettings) {
    snprintf(number, sizeof(number), "%d", *s.value);
    s.param->setValue(number, NUMBER_FIELD_LENGTH);
  }

  for (auto &s : textSettings)
    s.param->setValue(s.value->c_str(), s.length);

  // The saved password is not shown, nor one that was just typed
  paramMqttPassword.setValue("", 40);
}

// Called when the settings page of the portal is saved. Everything is read
// from the fields before anything is saved, because saving puts the current
// values back in the fields.
//
// A setting whose field is not in the request is left as it is. WiFiManager
// calls this for every request to /paramsave, also a plain page request
// without the form, for example when a browser fills in the address from its
// history, and has by then emptied all the fields. Without the check such a
// request would switch MQTT off and put every text back to its default.
void savePortalSettings() {
  String brokerBefore = brokerSignature();

  for (auto &s : choiceSettings) {
    if (!wm.server->hasArg(s.id))
      continue;
    int value = wm.server->arg(s.id).toInt() != 0 ? 1 : 0;
    if (value != *s.value) {
      *s.value = value;
      pChanged = true;
    }
  }

  for (auto &s : numberSettings) {
    if (!wm.server->hasArg(s.id))
      continue;
    const char *text = s.param->getValue();
    char *end;
    long value = strtol(text, &end, 10);
    // Empty or not a number: keep the current value
    if (end == text)
      continue;
    value = constrain(value, (long) s.min, (long) s.max);
    if (value != *s.value) {
      *s.value = value;
      pChanged = true;
    }
  }

  for (auto &s : textSettings) {
    if (!wm.server->hasArg(s.id))
      continue;
    String value = s.param->getValue();
    value.trim();
    // Characters that would break the page when the value is shown in it
    for (const char *c = "'\"<>"; *c; c++)
      value.replace(String(*c), "");
    // No wildcards in a topic: the broker closes the connection when
    // something is published to one, and then nothing else gets through
    if (s.section == SECTION_FEEDS || s.value == &mqttPrefix) {
      value.replace("+", "");
      value.replace("#", "");
    }
    // A port that is not a port number is not taken: the device would never
    // reach the broker with it
    if (s.value == &mqttPort && value.length() > 0) {
      long port = value.toInt();
      if (port < 1 || port > 65535)
        continue;
      value = String(port);
    }
    if (value.length() == 0 && !s.allowEmpty)
      value = s.fallback;
    *s.value = value;
  }
  cleanMqttPrefix();

  // An empty password field keeps the saved password, since the field is
  // never filled in with it. Without a user there is no login, and the
  // password is dropped.
  if (strlen(paramMqttPassword.getValue()) > 0)
    mqttPassword = paramMqttPassword.getValue();
  if (mqttUser.length() == 0)
    mqttPassword = "";

  // Numbers and choices, in the same place as changes made in the menu
  preferencesSave();
  applyDeviceSettings();

  for (auto &s : textSettings)
    saveText(s.space, s.key, *s.value, s.fallback);
  saveText("broker", "password", mqttPassword, "");
  Serial.println("Portal settings saved");

  // Use new broker settings at the next connect. The watchdog counts from
  // now: MQTT may have been off or out of reach for long before the change,
  // and the device would otherwise restart as soon as the portal closes.
  if (brokerSignature() != brokerBefore) {
    mqtt.disconnect();
    mqtt.setHost(mqttServer.c_str(), mqttPort.toInt());
    mqttOkTime = millis();
  }

  updatePortalFields();
}

// Let changed settings show at once
void applyDeviceSettings() {
  if (tftBrightness > 0) {
    tftBrightness = screenBrightness;
    setBacklight(tftBrightness);
  }
  refreshLED();
  if (displayState == displayPreferences)
    preferencesDisplay();
}

// FNV-1a. Identifies a default from secrets.h, to tell when it has changed
// without keeping a second copy of the password.
uint32_t textHash(const char *text) {
  uint32_t hash = 2166136261u;
  for (; *text; text++)
    hash = (hash ^ (uint8_t) *text) * 16777619u;
  return hash;
}

// Default MQTT login from secrets.h, for when the broker requires one. It is
// applied like the default WiFi network: once, at the first start with it, so
// a login saved later in the portal stays until the default changes. It is
// written to the saved settings, which setup() reads right afterwards. An
// empty user is not applied.
void applyDefaultMqttLogin() {
#if defined(DEFAULT_MQTT_USER) && defined(DEFAULT_MQTT_PASSWORD)
  // The portal fields hold 40 characters, a longer value would be cut there
  static_assert(sizeof(DEFAULT_MQTT_USER) <= 41 && sizeof(DEFAULT_MQTT_PASSWORD) <= 41,
                "DEFAULT_MQTT_USER and DEFAULT_MQTT_PASSWORD can be at most 40 characters");

  if (sizeof(DEFAULT_MQTT_USER) <= 1)
    return;

  uint32_t hash = textHash(DEFAULT_MQTT_USER "\n" DEFAULT_MQTT_PASSWORD);

  preferences.begin("broker", false);
  if (preferences.getUInt("loginhash", 0) != hash) {
    Serial.println("Applying default MQTT user " DEFAULT_MQTT_USER);
    preferences.putString("user", DEFAULT_MQTT_USER);
    preferences.putString("password", DEFAULT_MQTT_PASSWORD);
    preferences.putUInt("loginhash", hash);
  }
  preferences.end();
#endif
}

// Default WiFi network from secrets.h, which is not in git. A new default is
// applied once, at the first start with it, so a network chosen later in the
// portal stays until the default changes. WiFiManager then connects to it as
// the saved network.
void applyDefaultWiFi() {
#if defined(DEFAULT_WIFI_SSID) && defined(DEFAULT_WIFI_PASSWORD)
  if (sizeof(DEFAULT_WIFI_PASSWORD) <= 1) {
    Serial.println("Default WiFi in secrets.h has no password, not applied");
    return;
  }

  uint32_t hash = textHash(DEFAULT_WIFI_SSID "\n" DEFAULT_WIFI_PASSWORD);

  preferences.begin("wifidefault", false);
  if (preferences.getUInt("hash", 0) != hash) {
    Serial.println("Applying default WiFi network " DEFAULT_WIFI_SSID);
    WiFi.begin(DEFAULT_WIFI_SSID, DEFAULT_WIFI_PASSWORD);
    preferences.putUInt("hash", hash);
  }
  preferences.end();
#endif
}

// Connect to the access point with the strongest signal. Arduino-ESP32 by
// default takes the first one it finds with the right network name, which in
// a network with several access points can be one far away. The choice is
// saved together with the network, so a network saved by an older version is
// corrected here. Must run before anything starts to connect.
void preferStrongestAccessPoint() {
  // For networks saved from now on
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

  // For the network that is saved already
  wifi_config_t conf;
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK)
    return;
  if (conf.sta.scan_method == WIFI_ALL_CHANNEL_SCAN && conf.sta.sort_method == WIFI_CONNECT_AP_BY_SIGNAL)
    return;

  conf.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  conf.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  if (esp_wifi_set_config(WIFI_IF_STA, &conf) == ESP_OK)
    Serial.println("Saved WiFi network changed to connect to the strongest access point");
  else
    Serial.println("Could not change the saved WiFi network to the strongest access point");
}

void setupWiFi() {
  // WiFi & Config
  WiFi.mode(WIFI_STA);
  preferStrongestAccessPoint();
  applyDefaultWiFi();
  //wm.resetSettings();
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(60);
  // Buttons are not read during setup, so don't wait long for WiFi there
  wm.setConnectTimeout(20);
  wm.setParamsPage(true);

  // invert theme, dark
  wm.setDarkMode(true);
  // set Hostname
  //wm.setHostname("WindowControl");
  wm.setBreakAfterConfig(true);

  if (wm.autoConnect("Window Control")) {
      Serial.println("Connected to WiFi");
  }
  else {
      Serial.println("Configuration portal running");
  }

  // The password is not printed
  Serial.printf("MQTT %s:%s, user \"%s\", prefix %s, client id %s\n",
                mqttServer.c_str(), mqttPort.c_str(), mqttUser.c_str(), mqttPrefix.c_str(), mqttClientId.c_str());

  // A connect attempt to a broker host that does not answer blocks loop(),
  // and the wall buttons are not read meanwhile. One second is plenty on the
  // local network; the default is three.
  net.setTimeout(1);
  mqtt.begin(mqttServer.c_str(), mqttPort.toInt(), net);
}

// Build the settings page: a heading for each section, then its fields
void setupCustomParameters() {
  for (int section = 0; section < SECTION_COUNT; section++) {
    wm.addParameter(new WiFiManagerParameter(sectionHtml[section]));

    for (auto &s : choiceSettings) {
      if (s.section == section)
        wm.addParameter(new WiFiManagerParameter(s.html));
    }

    for (auto &s : numberSettings) {
      if (s.section != section)
        continue;
      s.param = new WiFiManagerParameter(s.id, s.label, "", NUMBER_FIELD_LENGTH, "type='number' min='0'");
      wm.addParameter(s.param);
    }

    for (auto &s : textSettings) {
      if (s.section != section)
        continue;
      s.param = new WiFiManagerParameter(s.id, s.label, "", s.length);
      wm.addParameter(s.param);
      if (s.value == &mqttUser)
        wm.addParameter(&paramMqttPassword);
    }
  }

  // Show the current values in the portal, not the defaults (issue #5)
  portalFieldsReady = true;
  updatePortalFields();

  // The settings have their own page, so saving a WiFi network does not
  // touch them
  wm.setSaveParamsCallback(savePortalSettings);
}

// Start the configuration portal on demand (issue #6), to change settings or
// move the device to another WiFi network. It runs for 5 minutes or until a
// WiFi network is saved, and the current WiFi connection stays up meanwhile.
void startPortal() {
  Serial.println("Starting configuration portal");
  updatePortalFields();
  wm.setConfigPortalTimeout(300);
  wm.startConfigPortal("Window Control");
}

// Reconnect WiFi while it stays down: Arduino-ESP32 2.0.5 and older do not
// reconnect by themselves after several common disconnect reasons.
// As a last resort restart when MQTT has been down too long, but only while
// both windows count as closed. A restart forgets that a window is open, so
// it would never be closed automatically. Nor while the menu is open: a
// value being changed there is not saved yet.
void networkWatchdog() {
  static unsigned long lastRun = 0;
  if (millis() - lastRun < 1000)
    return;
  lastRun = millis();

  if (mqtt.connected())
    mqttOkTime = millis();

  // Leave WiFi alone while the configuration portal runs
  if (wm.getConfigPortalActive())
    return;

  if (WiFi.status() == WL_CONNECTED) {
    if (wifiDown) {
      wifiDownTotal += millis() - wifiDownTime;
      wifiDown = false;
      Serial.println("WiFi back");
    }
  } else if (!wifiDown) {
    wifiDown = true;
    wifiDownTime = millis();
    wifiReconnectTime = millis();
    Serial.println("WiFi lost");
  } else if (millis() - wifiReconnectTime >= WIFI_RECONNECT_INTERVAL) {
    Serial.println("WiFi still down, reconnecting");
    WiFi.reconnect();
    wifiReconnectTime = millis();
  }

  if (mqttServer.length() > 0 && !windowOpen && !windowOpen2 && displayState != displayPreferences &&
      millis() - mqttOkTime >= mqttRestartTimeout) {
    Serial.println("No MQTT contact, restarting");
    watchdogRestartMinutes = (millis() - mqttOkTime) / 60000;
    watchdogRestartMagic = WATCHDOG_RESTART_MAGIC;
    delay(100);
    ESP.restart();
  }
}

const char *resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
      return "strömpåslag";
    case ESP_RST_EXT:
      return "extern återställning";
    case ESP_RST_SW:
      return "omstart från programmet";
    case ESP_RST_PANIC:
      return "krasch";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return "vakthund";
    case ESP_RST_BROWNOUT:
      return "för låg spänning";
    default:
      return "okänd orsak";
  }
}

// The access point's address and channel tell which one the device chose,
// when the network has several
String startupText() {
  return "startad, " + startReason + ". WiFi " + WiFi.SSID() + " " + String(WiFi.RSSI()) +
         " dBm, AP " + WiFi.BSSIDstr() + " kanal " + String(WiFi.channel()) +
         ", IP " + WiFi.localIP().toString() + ". Byggd " __DATE__ " " __TIME__ ".";
}

bool mqttConnect() {
  if (mqtt.connected()) {
    return true;
  }

  // No server: MQTT is not used
  if (mqttServer.length() == 0)
    return false;

  Serial.print("Connecting to MQTT... ");
  bool connected;
  if (mqttUser.length() > 0)
    connected = mqtt.connect(mqttClientId.c_str(), mqttUser.c_str(), mqttPassword.c_str());
  else
    connected = mqtt.connect(mqttClientId.c_str());

  if (!connected) {
    Serial.printf("MQTT connection failed, error %d, return code %d\n", mqtt.lastError(), mqtt.returnCode());
    return false;
  }
  Serial.println("MQTT Connected!");

  if (!mqttEverConnected) {
    statusLog(startupText());
  } else {
    unsigned long down = millis() - mqttOkTime;
    unsigned long wifiDownMs = wifiDownTotal + (wifiDown ? millis() - wifiDownTime : 0);
    if (down >= MQTT_OUTAGE_REPORT) {
      String text = "ingen kontakt med MQTT på " + String(down / 60000) + " min";
      if (wifiDownMs >= 60000)
        text += ", varav WiFi nere " + String(wifiDownMs / 60000) + " min";
      statusException(text);
    }
  }
  mqttEverConnected = true;
  mqttOkTime = millis();
  wifiDownTotal = 0;
  if (wifiDown)
    wifiDownTime = millis();

  sendStatusQueue();
  return true;
}

// One number per message, QoS 1, not retained
bool mqttPublish(const String &feed, const char *payload) {
  // A feed set to "-" in the portal is not sent
  if (feed == "-")
    return true;

  String topic = mqttPrefix + "/" + feed;
  if (mqtt.publish(topic.c_str(), payload, false, 1)) {
    Serial.printf("MQTT %s %s\n", topic.c_str(), payload);
    return true;
  }
  Serial.printf("MQTT send failed: %s (error %d)\n", topic.c_str(), mqtt.lastError());
  return false;
}

// One minute averages
void mqttSend() {
  if (!mqttConnect())
    return;

  char value[16];

  if (co2Known()) {
    snprintf(value, sizeof(value), "%u", a1);
    mqttPublish(feedCo2, value);
  }

  if (temperatureCount > 0) {
    snprintf(value, sizeof(value), "%.1f", temperatureSum / temperatureCount);
    mqttPublish(feedTemperature, value);
  }

  if (humidityCount > 0) {
    snprintf(value, sizeof(value), "%.0f", humiditySum / humidityCount);
    mqttPublish(feedHumidity, value);
  }
}

// Serial log only: signal strength (dBm), free heap, largest free heap block
// (bytes) and uptime (minutes)
void logDiagnostics() {
  Serial.print("RSSI/Heap/Block/Uptime: ");
  Serial.print(WiFi.RSSI());
  Serial.print("/");
  Serial.print(ESP.getFreeHeap());
  Serial.print("/");
  Serial.print(ESP.getMaxAllocHeap());
  Serial.print("/");
  Serial.println(millis() / 60000);
}

void mqttSendEvent(Event event) {
  const String *feed;
  const char *value;

  switch (event) {
    case RECEIVE_OPEN:
      feed = &feedHall1;
      value = "1";
      break;
    case RECEIVE_OPEN_2:
      feed = &feedHall2;
      value = "1";
      break;
    case RECEIVE_CLOSE:
      feed = &feedHall1;
      value = "0";
      break;
    case RECEIVE_CLOSE_2:
      feed = &feedHall2;
      value = "0";
      break;
    case RECEIVE_STOP:
      feed = &feedHall1;
      value = "0.5";
      break;
    case RECEIVE_STOP_2:
      feed = &feedHall2;
      value = "0.5";
      break;
    // Closed by the device. The value is the reason: 1 time, 2 temperature,
    // 3 CO2.
    case SEND_CLOSE:
      feed = &feedHall1Autoclose;
      value = "1";
      break;
    case SEND_CLOSE_TEMPERATURE:
      feed = &feedHall1Autoclose;
      value = "2";
      break;
    case SEND_CLOSE_CO2:
      feed = &feedHall1Autoclose;
      value = "3";
      break;
    case SEND_CLOSE_2:
      feed = &feedHall2Autoclose;
      value = "1";
      break;
    default:
      Serial.println("MQTT send event: Unknown Event");
      return;
  }

  // No connect attempt here: a failing connect blocks for seconds while the
  // buttons are not read. The main loop reconnects every minute.
  if (mqtt.connected())
    mqttPublish(*feed, value);
  else
    Serial.printf("MQTT not connected, %s %s not sent\n", feed->c_str(), value);
}

// Startup text and other information, to status.log
void statusLog(String text) {
  queueStatus(false, text);
}

// Errors, to status.exception
void statusException(String text) {
  queueStatus(true, text);
}

void queueStatus(bool exception, String text) {
  Serial.print(exception ? "Exception: " : "Log: ");
  Serial.println(text);

  // Drop the oldest text when the queue is full
  if (statusQueueLength == STATUS_QUEUE_SIZE) {
    for (int i = 1; i < STATUS_QUEUE_SIZE; i++) {
      statusQueue[i - 1] = statusQueue[i];
      statusQueueException[i - 1] = statusQueueException[i];
    }
    statusQueueLength--;
    statusSendFailures = 0;
  }

  statusQueue[statusQueueLength] = text;
  statusQueueException[statusQueueLength] = exception;
  statusQueueLength++;

  sendStatusQueue();
}

void sendStatusQueue() {
  while (statusQueueLength > 0 && mqtt.connected()) {
    String payload = mqttClientId + ": " + statusQueue[0];
    if (!mqttPublish(statusQueueException[0] ? feedStatusException : feedStatusLog, payload.c_str())) {
      // Tried again at the next connect, a limited number of times
      if (++statusSendFailures < STATUS_SEND_ATTEMPTS)
        return;
      Serial.println("Status text dropped after repeated failures");
    }
    statusSendFailures = 0;

    for (int i = 1; i < statusQueueLength; i++) {
      statusQueue[i - 1] = statusQueue[i];
      statusQueueException[i - 1] = statusQueueException[i];
    }
    statusQueueLength--;
  }
}
