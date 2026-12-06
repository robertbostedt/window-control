char message[80];
String clientId = "ESP32WindowControl";

// FIXME: WiFiManager will show default values, not what is persisted
WiFiManagerParameter paramMqttServer("mqttserver", "MQTT server", mqttServer.c_str(), 40);
WiFiManagerParameter paramMqttPort("mqttport", "MQTT port", mqttPort.c_str(), 6);
WiFiManagerParameter paramMqttUser("mqttuser", "MQTT user", mqttUser.c_str(), 40);
WiFiManagerParameter paramMqttPassword("mqttpassword", "MQTT password", mqttPassword.c_str(), 40);
WiFiManagerParameter paramMqttTopic("mqtttopic", "MQTT topic", mqttTopic.c_str(), 40);

//callback notifying us of the need to save config
void saveConfigCallback () { 
  mqttServer = paramMqttServer.getValue();
  mqttPort = paramMqttPort.getValue();
  mqttUser = paramMqttUser.getValue();
  mqttPassword = paramMqttPassword.getValue();
  mqttTopic = paramMqttTopic.getValue();

  preferences.begin("mqtt", false);
  preferences.putString("server", mqttServer);
  preferences.putString("port", mqttPort);
  preferences.putString("user", mqttUser);
  preferences.putString("password", mqttPassword);
  preferences.putString("topic", mqttTopic);
  preferences.end();
  Serial.println("MQTT Preferences saved");
}

void setupWiFi() {
  // WiFi & Config
  WiFi.mode(WIFI_STA);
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
  //wm.startConfigPortal("Window Control");

  clientId = "ESP32Client-";
  clientId += String(random(0xffffff), HEX);
  Serial.print("Client ID: ");
  Serial.println(clientId.c_str());
  Serial.println("DEBUG MQTT");
  Serial.println(mqttServer);
  Serial.println(mqttPort);
  Serial.println(mqttUser);
  Serial.println(mqttPassword);
  Serial.println(mqttTopic);
  Serial.println("END DEBUG MQTT");

  mqtt.setServer(mqttServer.c_str(), mqttPort.toInt());
}

void setupCustomParameters() {
  wm.addParameter(&paramMqttServer);
  wm.addParameter(&paramMqttPort);
  wm.addParameter(&paramMqttUser);
  wm.addParameter(&paramMqttPassword);
  wm.addParameter(&paramMqttTopic);
  wm.setSaveConfigCallback(saveConfigCallback);
  wm.setPreSaveConfigCallback(saveConfigCallback);
}

// Reconnect WiFi while it stays down: Arduino-ESP32 2.0.5 and older do not
// reconnect by themselves after several common disconnect reasons.
// As a last resort restart when MQTT has been silent too long, but only while
// both windows count as closed. A restart forgets that a window is open, so
// it would never be closed automatically.
void networkWatchdog() {
  // Leave WiFi alone while the configuration portal runs
  if (wm.getConfigPortalActive())
    return;

  if (WiFi.status() == WL_CONNECTED) {
    wifiDown = false;
  } else if (!wifiDown) {
    wifiDown = true;
    wifiReconnectTime = millis();
    Serial.println("WiFi lost");
  } else if (millis() - wifiReconnectTime >= WIFI_RECONNECT_INTERVAL) {
    Serial.println("WiFi still down, reconnecting");
    WiFi.reconnect();
    wifiReconnectTime = millis();
  }

  if (mqttTopic.length() > 0 && !windowOpen && !windowOpen2 && millis() - mqttOkTime >= mqttRestartTimeout) {
    Serial.println("No MQTT contact, restarting");
    delay(100);
    ESP.restart();
  }
}

bool mqttConnect() {
  client.setInsecure();

  if (mqtt.connected()) {
    return true;
  }

  Serial.print("Connecting to MQTT... ");
  if (mqtt.connect(clientId.c_str(), mqttUser.c_str(), mqttPassword.c_str())) {
    Serial.println("MQTT Connected!");
    return true;
  } else {
    Serial.print("MQTT connection failed, rc=");
    Serial.println(mqtt.state());
    return false;
  }
}

void mqttSend() {
  if (a1 == 0)
    return;

  sprintf(message, "co2,%d\nco2-a1,%d\nco2-a5,%d\nco2-a15,%d\ntemperature,%.1f\nhumidity,%d", CO2, a1, a5, a15, temperature, humidity);

  if (mqttConnect()) {
    if (mqtt.publish(mqttTopic.c_str(), message)) {
      mqttOkTime = millis();
      Serial.println("MQTT send OK!");
    } else {
      Serial.println("MQTT send Failed"); 
    }
  }
}

// Signal strength (dBm), free heap, largest free heap block (bytes; TLS
// needs one of about 40 kB) and uptime (minutes). Sent apart from the sensor
// values, so a full Adafruit IO account that cannot create these feeds does
// not affect them. Also works as the heartbeat for the network watchdog.
void mqttSendDiagnostics() {
  char diag[80];
  snprintf(diag, sizeof(diag), "rssi,%d\nheap,%u\nheap-block,%u\nuptime,%lu",
           WiFi.RSSI(), (unsigned) ESP.getFreeHeap(), (unsigned) ESP.getMaxAllocHeap(), millis() / 60000);

  Serial.print("RSSI/Heap/Block/Uptime: ");
  Serial.print(WiFi.RSSI());
  Serial.print("/");
  Serial.print(ESP.getFreeHeap());
  Serial.print("/");
  Serial.print(ESP.getMaxAllocHeap());
  Serial.print("/");
  Serial.println(millis() / 60000);

  if (mqttConnect()) {
    if (mqtt.publish(mqttTopic.c_str(), diag)) {
      mqttOkTime = millis();
      Serial.println("MQTT send diagnostics OK!");
    } else {
      Serial.println("MQTT send diagnostics Failed");
    }
  }
}

void mqttSendEvent(Event event) {
  switch (event) {
    case RECEIVE_OPEN:
      sprintf(message, "in,1\n");
      break;
    case RECEIVE_OPEN_2:
      sprintf(message, "in_2,1\n");
      break;
    case RECEIVE_CLOSE:
      sprintf(message, "in,0\n");
      break;
    case RECEIVE_CLOSE_2:
      sprintf(message, "in_2,0\n");
      break;
    case RECEIVE_STOP:
      sprintf(message, "in,0.5\n");
      break;
    case RECEIVE_STOP_2:
      sprintf(message, "in_2,0.5\n");
      break;
    case SEND_CLOSE:
      sprintf(message, "out,0\n");
      break;
    case SEND_CLOSE_2:
      sprintf(message, "out_2,0\n");
      break;
    default:
      Serial.println("MQTT send event: Unknown Event");      
  }
  
  if (mqttConnect()) {
    if (mqtt.publish(mqttTopic.c_str(), message)) {
      mqttOkTime = millis();
      Serial.print("MQTT send event OK! ");
      Serial.print(message);      
    } else {
      Serial.println("MQTT send event Failed"); 
    }
  }
}