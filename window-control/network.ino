// Broker address and topic names are in mqtt_config.h

WiFiManagerParameter paramMqttServer("mqttserver", "MQTT server", MQTT_SERVER, 40);
WiFiManagerParameter paramMqttPort("mqttport", "MQTT port", MQTT_PORT, 6);
WiFiManagerParameter paramMqttUser("mqttuser", "MQTT user (empty: no login)", "", 40);
// The saved password is never put in the portal page, which anyone near the
// device can open: the access point has no password. The field starts empty.
WiFiManagerParameter paramMqttPassword("mqttpassword", "MQTT password (empty: keep the saved one)", "", 40, "autocomplete='off'");
WiFiManagerParameter paramMqttPrefix("mqttprefix", "MQTT topic prefix", MQTT_PREFIX, 40);

// Status texts for status.log and status.exception, kept until MQTT is up
#define STATUS_QUEUE_SIZE 8
String statusQueue[STATUS_QUEUE_SIZE];
bool statusQueueException[STATUS_QUEUE_SIZE];
int statusQueueLength = 0;

// Topic prefix without a trailing slash
void cleanMqttPrefix() {
  while (mqttPrefix.endsWith("/"))
    mqttPrefix.remove(mqttPrefix.length() - 1);
}

// Called when the configuration portal saves
void saveConfigCallback() {
  mqttServer = paramMqttServer.getValue();
  mqttPort = paramMqttPort.getValue();
  mqttUser = paramMqttUser.getValue();
  // An empty password field keeps the saved password, since the field is
  // never filled in with it. Without a user there is no login, and the
  // password is dropped.
  if (strlen(paramMqttPassword.getValue()) > 0)
    mqttPassword = paramMqttPassword.getValue();
  if (mqttUser.length() == 0)
    mqttPassword = "";
  // Don't show what was just typed if the page is opened again
  paramMqttPassword.setValue("", 40);
  mqttPrefix = paramMqttPrefix.getValue();
  cleanMqttPrefix();

  preferences.begin("broker", false);
  preferences.putString("server", mqttServer);
  preferences.putString("port", mqttPort);
  preferences.putString("user", mqttUser);
  preferences.putString("password", mqttPassword);
  preferences.putString("prefix", mqttPrefix);
  preferences.end();
  Serial.println("MQTT Preferences saved");

  // Use the new settings at the next connect
  mqtt.disconnect();
  mqtt.setHost(mqttServer.c_str(), mqttPort.toInt());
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

void setupWiFi() {
  // WiFi & Config
  WiFi.mode(WIFI_STA);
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
                mqttServer.c_str(), mqttPort.c_str(), mqttUser.c_str(), mqttPrefix.c_str(), MQTT_CLIENT_ID);

  mqtt.begin(mqttServer.c_str(), mqttPort.toInt(), net);
}

void setupCustomParameters() {
  // Show the saved values in the portal, not the defaults (issue #5), except
  // the password
  paramMqttServer.setValue(mqttServer.c_str(), 40);
  paramMqttPort.setValue(mqttPort.c_str(), 6);
  paramMqttUser.setValue(mqttUser.c_str(), 40);
  paramMqttPrefix.setValue(mqttPrefix.c_str(), 40);

  wm.addParameter(&paramMqttServer);
  wm.addParameter(&paramMqttPort);
  wm.addParameter(&paramMqttUser);
  wm.addParameter(&paramMqttPassword);
  wm.addParameter(&paramMqttPrefix);
  wm.setSaveConfigCallback(saveConfigCallback);
  wm.setPreSaveConfigCallback(saveConfigCallback);
  wm.setSaveParamsCallback(saveConfigCallback);
}

// Start the configuration portal on demand (issue #6), for example to move
// the device to another WiFi network. It runs for 5 minutes or until saved,
// and the current WiFi connection stays up meanwhile.
void startWiFiPortal() {
  Serial.println("Starting configuration portal");
  wm.setConfigPortalTimeout(300);
  wm.startConfigPortal("Window Control");
}

// Reconnect WiFi while it stays down: Arduino-ESP32 2.0.5 and older do not
// reconnect by themselves after several common disconnect reasons.
// As a last resort restart when MQTT has been down too long, but only while
// both windows count as closed. A restart forgets that a window is open, so
// it would never be closed automatically.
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

  if (mqttServer.length() > 0 && !windowOpen && !windowOpen2 && millis() - mqttOkTime >= mqttRestartTimeout) {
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

String startupText() {
  return "startad, " + startReason + ". WiFi " + WiFi.SSID() + " " + String(WiFi.RSSI()) +
         " dBm, IP " + WiFi.localIP().toString() + ". Byggd " __DATE__ " " __TIME__ ".";
}

bool mqttConnect() {
  if (mqtt.connected()) {
    return true;
  }

  Serial.print("Connecting to MQTT... ");
  bool connected;
  if (mqttUser.length() > 0)
    connected = mqtt.connect(MQTT_CLIENT_ID, mqttUser.c_str(), mqttPassword.c_str());
  else
    connected = mqtt.connect(MQTT_CLIENT_ID);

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
bool mqttPublish(const char *feed, const char *payload) {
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
    mqttPublish(FEED_CO2, value);
  }

  if (temperatureCount > 0) {
    snprintf(value, sizeof(value), "%.1f", temperatureSum / temperatureCount);
    mqttPublish(FEED_TEMPERATURE, value);
  }

  if (humidityCount > 0) {
    snprintf(value, sizeof(value), "%.0f", humiditySum / humidityCount);
    mqttPublish(FEED_HUMIDITY, value);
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
  const char *feed;
  const char *value;

  switch (event) {
    case RECEIVE_OPEN:
      feed = FEED_HALL_1;
      value = "1";
      break;
    case RECEIVE_OPEN_2:
      feed = FEED_HALL_2;
      value = "1";
      break;
    case RECEIVE_CLOSE:
      feed = FEED_HALL_1;
      value = "0";
      break;
    case RECEIVE_CLOSE_2:
      feed = FEED_HALL_2;
      value = "0";
      break;
    case RECEIVE_STOP:
      feed = FEED_HALL_1;
      value = "0.5";
      break;
    case RECEIVE_STOP_2:
      feed = FEED_HALL_2;
      value = "0.5";
      break;
    case SEND_CLOSE:
      feed = FEED_HALL_1_AUTOCLOSE;
      value = "1";
      break;
    case SEND_CLOSE_2:
      feed = FEED_HALL_2_AUTOCLOSE;
      value = "1";
      break;
    default:
      Serial.println("MQTT send event: Unknown Event");
      return;
  }

  // No connect attempt here: a failing connect blocks for seconds while the
  // buttons are not read. The main loop reconnects every minute.
  if (mqtt.connected())
    mqttPublish(feed, value);
  else
    Serial.printf("MQTT not connected, %s %s not sent\n", feed, value);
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
  }

  statusQueue[statusQueueLength] = text;
  statusQueueException[statusQueueLength] = exception;
  statusQueueLength++;

  sendStatusQueue();
}

void sendStatusQueue() {
  while (statusQueueLength > 0 && mqtt.connected()) {
    String payload = String(MQTT_CLIENT_ID) + ": " + statusQueue[0];
    if (!mqttPublish(statusQueueException[0] ? FEED_STATUS_EXCEPTION : FEED_STATUS_LOG, payload.c_str()))
      return;

    for (int i = 1; i < statusQueueLength; i++) {
      statusQueue[i - 1] = statusQueue[i];
      statusQueueException[i - 1] = statusQueueException[i];
    }
    statusQueueLength--;
  }
}
