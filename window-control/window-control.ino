/*
 * # Libraries
 *
 * EspSoftwareSerial by Dirk Kaar, Peter Lerup
 * https://github.com/plerup/espsoftwareserial/
 * MH-Z19 by Jonathan Dempsey
 * https://github.com/WifWaf/MH-Z19/blob/master/examples/RetrieveDeviceInfo/RetrieveDeviceInfo.ino
 * GFX Library for Arduino by Moon On Our Nation
 * https://github.com/moononournation/Arduino_GFX/blob/master/examples/HelloWorld/HelloWorld.ino
 * FTDebouncer by Ubi de Feo
 * https://github.com/ubidefeo/FTDebouncer
 * DHT sensor library by Adafruit 
 * https://github.com/adafruit/DHT-sensor-library
 * WiFiManager by tzapu
 * https://github.com/tzapu/WiFiManager
 * MQTT by Joel Gaehwiler
 * https://github.com/256dpi/arduino-mqtt
 */

#include <Arduino.h>
#include <Preferences.h>
#include "MHZ19.h"
#include <SoftwareSerial.h>                                // Remove if using HardwareSerial
#include <Arduino_GFX_Library.h>
#include <DHT.h>
#include <FTDebouncer.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <MQTT.h>

#include "fonts.h"
#include "mqtt_config.h"

// Optional default WiFi network and MQTT login, see secrets.example.h
#if __has_include("secrets.h")
#include "secrets.h"
#endif

// CO2 sensor
#define RX_PIN 16                                          // Rx pin which the MHZ19 Tx pin is attached to
#define TX_PIN 17                                          // Tx pin which the MHZ19 Rx pin is attached to
#define BAUDRATE 9600                                      // Device to MH-Z19 Serial baudrate (should not be changed)
MHZ19 myMHZ19;                                             // Constructor for library
SoftwareSerial mySerial(RX_PIN, TX_PIN);                   // (Uno example) create device to MH-Z19 serial

// DHT temperature and humidity
#define DHTPIN 15
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);
int temperatureOffset = 0;
int humidityOffset = 0;

// Display
Arduino_DataBus *bus = new Arduino_ESP32SPI(27 /* DC */, -1 /* CS */, 14 /* SCK */, 13 /* MOSI */, -1 /* MISO */, VSPI /* spi_num */);
Arduino_GFX *gfx = new Arduino_ST7789(bus, 12 /* RST */, 3 /* rotation */, true /* IPS */,
                                      240 /* width */, 240 /* height */, 0 /* col offset 1 */, 80 /* row offset 1 */);
#undef TFT_BL
#define TFT_BL 26
#define TFT_BRIGHTNESS 128
short tftBrightness = TFT_BRIGHTNESS;
unsigned int toastTime = 2000;
#undef PURPLE
#define PURPLE 0xA45F
#undef CYAN
#define CYAN 0x4E3F

// setting PWM properties
const int freq = 5000;
const int ledChannel = 0;
const int resolution = 8;

// LED
#define LED 2

// Buttons
FTDebouncer pinDebouncer;

// Output MOSFET
#define CLOSE_OUT 23
#define CLOSE_OUT_2 22

// Network
WiFiManager wm;
WiFiClient net;
MQTTClient mqtt(512);  // buffer for topic and payload, status texts are the longest

// Configuration
Preferences preferences;

int screenTimeout = 60;                 // seconds without a button press before the screen goes dark
int screenBrightness = TFT_BRIGHTNESS;  // backlight, 1-255
int mode = 0;
int ledWarning = 1;
int co2UpperThreshold = 2000;
int co2LowerThreshold = 1000;
int openTimeUpperThreshold = 10;
int openTimeLowerThreshold = 5;
int openTime2Threshold = 10;
int tempLowerThreshold = 16;

// MQTT settings in use, defaults from mqtt_config.h. An empty user means
// connecting without user name.
String mqttServer = MQTT_SERVER;
String mqttPort = MQTT_PORT;
String mqttUser = "";
String mqttPassword = "";
String mqttPrefix = MQTT_PREFIX;
String mqttClientId = MQTT_CLIENT_ID;

// Feed names in use, defaults from mqtt_config.h. "-" means not sent.
String feedCo2 = FEED_CO2;
String feedTemperature = FEED_TEMPERATURE;
String feedHumidity = FEED_HUMIDITY;
String feedHall1 = FEED_HALL_1;
String feedHall2 = FEED_HALL_2;
String feedHall1Autoclose = FEED_HALL_1_AUTOCLOSE;
String feedHall2Autoclose = FEED_HALL_2_AUTOCLOSE;
String feedStatusLog = FEED_STATUS_LOG;
String feedStatusException = FEED_STATUS_EXCEPTION;

// Stats
enum {
  displayStats,
  displayWindowOpen,
  displayWindowOpening,
  displayWindowClosing,
  displayPreferences
} displayState = displayStats;

unsigned long statsTimer = 0;
unsigned long secondTimer = 0;
unsigned long counter = 0;

unsigned int minCO = 5000;
unsigned int maxCO = 0;

unsigned int avg1[6];
unsigned int avg5[30];
unsigned int avg15[90];

unsigned long openTime = millis();
unsigned long openTime2 = millis();
unsigned long closeTime = millis();
unsigned long closeTime2 = millis();
unsigned long lastActionTime = millis();
unsigned long toastStartTime = 0;
bool inPreferences = false;
unsigned long mqttTime = -30000;

// Network watchdog
#define WIFI_RECONNECT_INTERVAL 30000        // ms between reconnect attempts while WiFi is down
#define MQTT_RESTART_TIMEOUT 600000          // ms without MQTT contact before restarting
#define MQTT_RESTART_TIMEOUT_REPEAT 3600000  // the same, when the last start was such a restart
#define MQTT_OUTAGE_REPORT 120000            // ms without MQTT before it is reported to status.exception
#define WATCHDOG_RESTART_MAGIC 0x57444f47    // marks a restart by the watchdog
bool wifiDown = false;
unsigned long wifiDownTime = 0;
unsigned long wifiDownTotal = 0;             // ms WiFi was down since MQTT was last connected
unsigned long wifiReconnectTime = 0;
unsigned long mqttOkTime = 0;                // last time MQTT was connected
bool mqttEverConnected = false;
unsigned long mqttRestartTimeout = MQTT_RESTART_TIMEOUT;
// Kept through ESP.restart(), so the next start can tell why it happened
RTC_NOINIT_ATTR uint32_t watchdogRestartMagic;
RTC_NOINIT_ATTR uint32_t watchdogRestartMinutes;
String startReason;

// State
unsigned int CO2;
bool windowOpen = false;
bool windowOpen2 = false;
unsigned int a1;
unsigned int a5;
unsigned int a15;
float temperature = NAN;  // NAN while unknown
float humidity = NAN;     // NAN while unknown

// Sensor health
#define CO2_FAILURES 3         // failed CO2 readings in a row before CO2 counts as unknown
#define DHT_TIMEOUT 300000     // ms without a DHT reading before temperature and humidity count as unknown
#define CO2_LOW_LIMIT 380            // ppm. Outdoor air holds about 420, so less than this is not a real level
#define CO2_LOW_TIME 1800000         // ms below CO2_LOW_LIMIT before the sensor is reported as needing calibration
#define CO2_LOW_REPORT_INTERVAL 86400000  // ms between such reports while it lasts
#define CO2_STUCK_TIME 3600000       // ms with the very same reading before CO2 counts as unknown
#define CO2_TOP_TIME 600000          // ms at the top of the measuring range before it is reported
#define CO2_DEFAULT_RANGE 5000       // ppm, used when the sensor does not tell its range
#define CO2_ABC_CHECK_DELAY 60000    // ms after start before the sensor's automatic calibration is checked
#define WARNING_COLOR 0xFD20         // orange
int co2Failures = 0;
bool co2Error = false;
unsigned int co2Range = CO2_DEFAULT_RANGE;  // top of the sensor's measuring range, ppm
unsigned int co2LastReading = 0;
unsigned long co2ChangeTime = 0;     // when the reading last changed
bool co2Stuck = false;               // the same reading for CO2_STUCK_TIME
bool co2AtTop = false;               // the latest reading is at the top of the range
unsigned long co2BelowTopTime = 0;   // last time the reading was below the top of the range
bool co2TopReported = false;
unsigned long co2NotLowTime = 0;     // last time the 1 minute average was at least CO2_LOW_LIMIT
bool co2Low = false;                 // below CO2_LOW_LIMIT for CO2_LOW_TIME: the sensor has drifted
unsigned long co2LowReportTime = 0;
unsigned long dhtValidTime = 0;
bool dhtError = false;

// Valid readings since the last MQTT send, for one minute averages
float temperatureSum = 0;
float humiditySum = 0;
int temperatureCount = 0;
int humidityCount = 0;

// For working out if both buttons were pressed at the same time to stop windows
#define STOP_PRESS_RESET 5000
bool stop = false;
bool stop2 = false;

typedef enum {
  OFF,
  CO2TIME,
  TEMPTIME
} ModeType;

typedef enum {
  RECEIVE_OPEN,
  RECEIVE_OPEN_2,
  RECEIVE_CLOSE,
  RECEIVE_CLOSE_2,
  RECEIVE_STOP,
  RECEIVE_STOP_2,
  SEND_OPEN,
  SEND_OPEN_2,
  SEND_CLOSE,
  SEND_CLOSE_2
} Event;

// Backlight PWM. Arduino-ESP32 3.x addresses LEDC by pin, 2.x by channel.
void setupBacklight() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(TFT_BL, freq, resolution);
#else
  ledcSetup(ledChannel, freq, resolution);
  ledcAttachPin(TFT_BL, ledChannel);
#endif
}

void setBacklight(int brightness) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(TFT_BL, brightness);
#else
  ledcWrite(ledChannel, brightness);
#endif
}

// CO2 level is known: a valid reading since start, no recent failures and a
// reading that still changes
bool co2Known() {
  return a1 > 0 && co2Failures < CO2_FAILURES && !co2Stuck;
}

// CO2 level can be trusted to be at or below a limit. At the top of the
// measuring range the real level can be anything above it.
bool co2AtOrBelow(int limit) {
  return co2Known() && !co2AtTop && a1 <= (unsigned int) limit;
}

// Lit while CO2 is at the warning level, unless the LED is turned off
void refreshLED() {
  if (ledWarning && co2Known() && a1 >= co2UpperThreshold) {
    digitalWrite(LED, HIGH);
  } else {
    digitalWrite(LED, LOW);
  }
}

void closeWindow() {
  Serial.println("Closing window in main hall");
  windowClosingDisplay(1);
  
  digitalWrite(CLOSE_OUT, HIGH);
  delay(100);
  digitalWrite(CLOSE_OUT, LOW);

  // Count the window as closed now. The close input cannot be relied on to
  // see the pulse: the buttons are only read in loop(), and the whole pulse
  // happens inside the delay above. Without this the pulse would repeat
  // every 10 s.
  windowOpen = false;
  closeTime = millis();

  mqttSendEvent(SEND_CLOSE);
}

void closeWindow2() {
  Serial.println("Closing window in secondary hall");
  windowClosingDisplay(2);
  
  digitalWrite(CLOSE_OUT_2, HIGH);
  delay(100);
  digitalWrite(CLOSE_OUT_2, LOW);

  // Count the window as closed now, see closeWindow()
  windowOpen2 = false;
  closeTime2 = millis();

  mqttSendEvent(SEND_CLOSE_2);
}

void actionOnSensor() {
  int diff;
  
  if (mode != OFF && windowOpen) {
    diff = (millis() - openTime) / 60000;

    if (diff >= openTimeUpperThreshold)
      closeWindow();
    else if (!isnan(temperature) && temperature <= tempLowerThreshold)
      closeWindow();
    else if (diff >= openTimeLowerThreshold) {
      if ((mode == CO2TIME) && co2AtOrBelow(co2LowerThreshold)) {
        closeWindow();
      }
    }
  }

  if (mode != OFF && windowOpen2) {
    diff = (millis() - openTime2) / 60000;

    if (diff >= openTime2Threshold)
      closeWindow2();
  }
}

void readAndRefresh() {
  readSensors();

  serialLog();

  refreshLED();

  // Screens with refreshing data
  switch(displayState) {
    case displayStats:
      refreshDisplay();
      break;
    case displayWindowOpen:
      windowOpenDisplay();
      break;
  }
}

// Setup
void setup()
{
  Serial.begin(115200);

  // Configuration
  preferences.begin("settings", true);
  mode = preferences.getInt("mode", 0);
  co2UpperThreshold = preferences.getInt("co2Max", 2000);
  co2LowerThreshold = preferences.getInt("co2Min", 1000);
  openTimeUpperThreshold = preferences.getInt("openMax", 10);
  openTimeLowerThreshold = preferences.getInt("openMin", 5);
  openTime2Threshold = preferences.getInt("open2", 10);
  tempLowerThreshold = preferences.getInt("tempMin", 16.0);
  screenTimeout = preferences.getInt("screenOff", screenTimeout);
  screenBrightness = preferences.getInt("brightness", screenBrightness);
  ledWarning = preferences.getInt("led", ledWarning);
  preferences.end();
  // MQTT settings and feed names
  applyDefaultMqttLogin();
  loadTextSettings();

  // CO2 sensor
  setupMHZ19();

  // DHT
  dht.begin();

  // LED
  pinMode(LED, OUTPUT);
  digitalWrite(LED, LOW);

  // Display
  setupDisplay();

  // Set display brightness
  setupBacklight();
  tftBrightness = screenBrightness;
  setBacklight(tftBrightness);

  displayStartupScreen();

  // Input buttons
  setupButtons();

  // Output MOSFET
  pinMode(CLOSE_OUT, OUTPUT);
  pinMode(CLOSE_OUT_2, OUTPUT);
  digitalWrite(CLOSE_OUT, LOW);
  digitalWrite(CLOSE_OUT_2, LOW);

  // Why the device started, for status.log. Restart less often if the last
  // start was a watchdog restart.
  if (esp_reset_reason() == ESP_RST_SW && watchdogRestartMagic == WATCHDOG_RESTART_MAGIC) {
    startReason = "omstart av nätverksvakten efter " + String(watchdogRestartMinutes) + " min utan MQTT";
    mqttRestartTimeout = MQTT_RESTART_TIMEOUT_REPEAT;
  } else {
    startReason = resetReasonText();
  }
  watchdogRestartMagic = 0;

  // Setup WiFiManager and MQTT
  setupCustomParameters();
  setupWiFi();

  // Read sensor data, log to serial and update display
  readAndRefresh();
}

// Main loop
void loop()
{
  pinDebouncer.update();
  wm.process();
  mqtt.loop();
  networkWatchdog();

  // Screen timout / Blank screen
  if (tftBrightness > 0 && (millis() - lastActionTime >= (unsigned long) screenTimeout * 1000)) {
    tftBrightness = 0;
    setBacklight(tftBrightness);
  }

  // Reset state of mulitple buttons being pressed
  if (millis() - lastActionTime >= STOP_PRESS_RESET) {
    stop = false;
    stop2 = false;
  }

  // Update time display  
  if (millis() - secondTimer >= 500) {
    refreshTime();

    secondTimer = millis();
  }

  // Read sensors and update display
  if (millis() - statsTimer >= 10000) {
    readAndRefresh();

    actionOnSensor();
    
    statsTimer = millis();
  }

  // Send one minute averages to MQTT
  if (millis() - mqttTime >= 60000) {
    if (WiFi.status() == WL_CONNECTED)
      mqttSend();

    logDiagnostics();
    resetMinuteAverages();
    mqttTime = millis();
  }

  // Return to the default view when a toast has been shown long enough
  if ((displayState == displayWindowClosing || displayState == displayWindowOpening) && (millis() - toastStartTime) > toastTime) {
    showDefaultDisplay();
  }

  // Leave the window open view when it no longer applies
  if (displayState == displayWindowOpen && (mode == OFF || !windowOpen)) {
    refreshDisplay();
  }

  // Save menu changes however the menu was left
  if (displayState == displayPreferences) {
    inPreferences = true;
  } else if (inPreferences) {
    inPreferences = false;
    leavePreferences();
  }
}
