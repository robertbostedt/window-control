#include <Arduino.h>
#line 1 "window-control.ino"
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
void setupBacklight();
void setBacklight(int brightness);
bool co2Known();
bool co2AtOrBelow(int limit);
void refreshLED();
void closeWindow();
void closeWindow2();
void actionOnSensor();
void readAndRefresh();
void setupButtons();
void onPinActivated(int pinNumber);
void windowClosePress(int hall);
void windowOpenPress(int hall);
void onPinDeactivated(int pinNumber);
void setupDisplay();
void displayStartupScreen();
void printHeader(const char *text, unsigned int x, unsigned int y);
void printValue(unsigned int value, unsigned int x, unsigned int y);
void printValueText(const char *text, unsigned int x, unsigned int y);
void printTextLarge(const char *text, unsigned int x, unsigned int y);
void printTextSmall(const char *text, unsigned int x, unsigned int y);
void printSmallValueText(const char *text, unsigned int x, unsigned int y);
void printCo2Header(unsigned int x, unsigned int y);
const char *temperatureText();
void refreshDisplay();
void drawNetworkStatus();
void showDefaultDisplay();
void windowOpenDisplay();
void windowOpeningDisplay(int hall);
void windowClosingDisplay(int hall);
void enumToText(int value);
void calibrationConfirmDisplay();
void preferencesDisplay();
void increaseValue();
void decreaseValue();
void preferencesSelectedButtons(int button);
void preferencesSave();
void leavePreferences();
void preferencesHandleButtons(int button);
void refreshTime();
void displayTimeWithHeader(int x, int y, int hall);
void displayTime(unsigned long seconds, unsigned int x, unsigned int y, unsigned int width, unsigned int height);
void cleanMqttPrefix();
String readSavedText(const char *space, const char *key, const char *fallback);
void saveText(const char *space, const char *key, const String &value, const char *fallback);
void loadTextSettings();
void limitNumberSetting(int *value);
String brokerSignature();
void updatePortalFields();
void savePortalSettings();
void applyDeviceSettings();
uint32_t textHash(const char *text);
void applyDefaultMqttLogin();
void applyDefaultWiFi();
void setupWiFi();
void setupCustomParameters();
void startPortal();
void networkWatchdog();
const char *resetReasonText();
String startupText();
bool mqttConnect();
bool mqttPublish(const String &feed, const char *payload);
void mqttSend();
void logDiagnostics();
void mqttSendEvent(Event event);
void statusLog(String text);
void statusException(String text);
void queueStatus(bool exception, String text);
void sendStatusQueue();
void setupMHZ19();
unsigned int getAvg(unsigned int values[], int sizeOfArray);
void resetMinuteAverages();
void readSensors();
void checkCo2Abc();
void restartCo2Tracking();
void calibrateCO2(const char *from);
void checkCo2Reading();
void checkCo2Low();
void readCO2();
void readDHT();
void serialLog();
#line 232 "window-control.ino"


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

#line 1 "buttons.ino"
#define CLOSE_IN 35
#define CLOSE_IN_2 34
#define OPEN_IN 32
#define OPEN_IN_2 33

#define BTN_DOWN 18
#define BTN_MIDDLE 5
#define BTN_UP 19

void setupButtons() {
  pinDebouncer.addPin(CLOSE_IN, HIGH);
  pinDebouncer.addPin(CLOSE_IN_2, HIGH);
  pinDebouncer.addPin(OPEN_IN, HIGH);
  pinDebouncer.addPin(OPEN_IN_2, HIGH);
  
  pinDebouncer.addPin(BTN_DOWN, HIGH, INPUT_PULLUP);
  pinDebouncer.addPin(BTN_MIDDLE, HIGH, INPUT_PULLUP);
  pinDebouncer.addPin(BTN_UP, HIGH, INPUT_PULLUP);
  pinDebouncer.begin();
}

// Button pressed
void onPinActivated(int pinNumber) {
  lastActionTime = millis();
  Serial.print("buttonPress: ");
  Serial.println(pinNumber);

  switch (pinNumber) {
    case CLOSE_IN:
      windowClosePress(1);
      break;
    case CLOSE_IN_2:
      windowClosePress(2);
      break;
    case OPEN_IN:
      windowOpenPress(1);
      break;
    case OPEN_IN_2:
      windowOpenPress(2);
      break;
    case BTN_DOWN:
    case BTN_MIDDLE:
    case BTN_UP:
      // If screen is off, turn on and do nothing
      if (tftBrightness == 0) {
        tftBrightness = screenBrightness;
        setBacklight(tftBrightness);
        break;
      }
      switch(displayState) {
        case displayWindowOpen:
        case displayStats:
          preferencesDisplay();
          break;
        case displayPreferences:
          preferencesHandleButtons(pinNumber);
          break;
      }
      break;
  }
}

void windowClosePress(int hall) {
  Serial.print("Window close press, Hall ");
  Serial.println(hall);
  
  if (hall == 1) {
    stop = false;
    windowOpen = false;
    closeTime = millis();
    windowClosingDisplay(1);
    mqttSendEvent(RECEIVE_CLOSE);
  } else {
    stop2 = false;
    windowOpen2 = false;
    closeTime2 = millis();
    windowClosingDisplay(2);
    mqttSendEvent(RECEIVE_CLOSE_2);
  } 
}

void windowOpenPress(int hall) {
  Serial.print("Window open press, Hall ");
  Serial.println(hall);
  
  if (hall == 1) {
    stop = false;
    windowOpen = true;
    openTime = millis();
    windowOpeningDisplay(1);
    mqttSendEvent(RECEIVE_OPEN);
  } else {
    stop2 = false;
    windowOpen2 = true;
    openTime2 = millis();
    windowOpeningDisplay(2);
    mqttSendEvent(RECEIVE_OPEN_2);
  }
}

// Button released
void onPinDeactivated(int pinNumber) {
  Serial.print("buttonRelease: ");
  Serial.println(pinNumber);

  // If button released after both buttons pressed, treat windows as closed
  switch (pinNumber) {
    case CLOSE_IN:
    case OPEN_IN:
      if (stop) {
        windowOpen = false;
        closeTime = millis();
        showDefaultDisplay();
        mqttSendEvent(RECEIVE_STOP);
      }

      stop = true;
      break;
    case CLOSE_IN_2:
    case OPEN_IN_2:
      if (stop2) {
        windowOpen2 = false;
        closeTime2 = millis();
        showDefaultDisplay();
        mqttSendEvent(RECEIVE_STOP_2);
      }

      stop2 = true;
      break;
  }
}
#line 1 "display.ino"
char timeDisplay[12]; // "HH:MM:SS", or shorter text padded with spaces, plus terminator
char textDisplay[40];

void setupDisplay() {
  gfx->begin();
}

void displayStartupScreen() {
  gfx->fillScreen(BLACK);
  gfx->setCursor(20, 60);
  gfx->setTextColor(WHITE);
  gfx->setTextSize(16, 16, 2);
  gfx->println(":)");
}

void printHeader(const char *text, unsigned int x, unsigned int y) {
  gfx->setFont(&URW_Gothic_L_Book_16);
  gfx->setTextColor(PURPLE);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->println(text);
}

void printValue(unsigned int value, unsigned int x, unsigned int y) {
  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(LIGHTGREY);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->println(value);
}

void printValueText(const char *text, unsigned int x, unsigned int y) {
  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(LIGHTGREY);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->println(text);
}

void printTextLarge(const char *text, unsigned int x, unsigned int y) {
  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(LIGHTGREY, BLACK);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->println(text);
}

void printTextSmall(const char *text, unsigned int x, unsigned int y) {
  gfx->setFont(&URW_Gothic_L_Book_16);
  gfx->setTextColor(LIGHTGREY, BLACK);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->println(text);
}

void printSmallValueText(const char *text, unsigned int x, unsigned int y) {
  gfx->setFont(&URW_Gothic_L_Book_16);
  gfx->setTextColor(LIGHTGREY);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->println(text);
}

// Header above the CO2 value, with a note in orange when the value is in
// doubt: the reading never changes, is at the top of the measuring range, or
// is so low that the sensor needs calibration
void printCo2Header(unsigned int x, unsigned int y) {
  const char *text = "CO2";
  if (co2Stuck)
    text = "CO2 stuck";
  else if (co2AtTop)
    text = "CO2 max";
  else if (co2Low)
    text = "CO2 cal?";

  gfx->setFont(&URW_Gothic_L_Book_16);
  gfx->setTextColor(strlen(text) > 3 ? WARNING_COLOR : PURPLE);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->println(text);
}

// Temperature for the display, "--" while unknown. 0x7E is drawn as the
// degree sign in the custom font.
const char *temperatureText() {
  if (isnan(temperature))
    sprintf(textDisplay, "-- %cC", (char) 0x7E);
  else
    sprintf(textDisplay, "%.1f %cC", temperature, (char) 0x7E);
  return textDisplay;
}

// Most stats
void refreshDisplay() {
  displayState = displayStats;

  int x = 0;
  int y = 40;

  gfx->fillScreen(BLACK);

  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(LIGHTGREY);
  gfx->setCursor(x, y);
  gfx->print("Hall ");
  gfx->println(1);

  y += 30;
  
  // printHeader("CO2", x, y);

  // y += 20;

  // printHeader("1 min", x, y);
  // printHeader("5 min", x + 80, y);
  // printHeader("15 min", x + 160, y);

  // y += 30;

  // printValue(a1, x, y);
  // printValue(a5, x + 80, y);
  // printValue(a15, x + 160, y);

  printCo2Header(x, y);
  printHeader("Temp", x + 120, y);

  y += 30;

  if (co2Known())
    printValue(a1, x, y);
  else
    printValueText("--", x, y);

  printValueText(temperatureText(), x + 120, y);
  
  y += 20;
  printHeader("Humidity", x, y);

  y += 20;

  if (isnan(humidity))
    sprintf(textDisplay, "-- %%");
  else
    sprintf(textDisplay, "%.0f %%", humidity);
  printSmallValueText(textDisplay, x, y);

  y = 190;

  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(LIGHTGREY);
  gfx->setCursor(x, y);
  gfx->print("Hall ");
  gfx->println(2);

  y = 230;
  gfx->setFont(&URW_Gothic_L_Book_16);
  gfx->setTextColor(LIGHTGREY, BLACK);
  gfx->setTextSize(1);
  gfx->setCursor(x, y);
  gfx->print("Mode: ");

  if (mode == OFF) {
    gfx->setTextColor(RED);
    gfx->println("OFF");
  } else {
    gfx->setTextColor(GREEN);
    gfx->println("ON");
  }

  drawNetworkStatus();

  refreshTime();
}

// WiFi and MQTT in the bottom right corner: green when up, red when down
void drawNetworkStatus() {
  gfx->setFont(&URW_Gothic_L_Book_16);
  gfx->setTextSize(1);

  // While the configuration portal runs, show that instead
  if (wm.getConfigPortalActive()) {
    gfx->setCursor(140, 230);
    gfx->setTextColor(CYAN);
    gfx->print("Portal");
    return;
  }

  gfx->setCursor(140, 230);
  gfx->setTextColor(WiFi.status() == WL_CONNECTED ? GREEN : RED);
  gfx->print("WiFi");

  gfx->setCursor(185, 230);
  gfx->setTextColor(mqtt.connected() ? GREEN : RED);
  gfx->print("MQTT");
}

// Default view: the window open view while hall 1 is open and mode is on,
// otherwise the main view
void showDefaultDisplay() {
  if (mode != OFF && windowOpen)
    windowOpenDisplay();
  else
    refreshDisplay();
}

// Window open display
void windowOpenDisplay() {
  displayState = displayWindowOpen;

  int x = 0;
  int y = 30;

  gfx->fillScreen(BLACK);

  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(CYAN);
  gfx->setCursor(x, y);
  gfx->println("Window Open");

  y += 30;
  
  printHeader("Time", x, y);

  y += 30;

  displayTime((millis() - openTime) / 1000, x, y, 3, 4);

  y += 30;

  printCo2Header(x, y);

  y += 30;

  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setCursor(x, y);
  gfx->setTextColor(LIGHTGREY);
  if (co2Known())
    gfx->print(a1);
  else
    gfx->print("--");
  gfx->println(" ppm");

  y += 30;

  printHeader("Temperature", x, y);

  y += 30;

  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setCursor(x, y);
  gfx->setTextColor(LIGHTGREY);
  gfx->println(temperatureText());

  drawNetworkStatus();
}

void windowOpeningDisplay(int hall) {
  displayState = displayWindowOpening;
  toastStartTime = millis();

  int x = 0;
  int y = 40;

  gfx->fillScreen(BLACK);
  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(LIGHTGREY);

  gfx->setCursor(x, y);
  gfx->print("Hall ");
  gfx->println(hall);
  
  y = 120;
  gfx->setTextColor(CYAN);
  gfx->setCursor(x, y);
  gfx->println("Window");
  gfx->println("opening..");
}

void windowClosingDisplay(int hall) {
  displayState = displayWindowClosing;
  toastStartTime = millis();

  int x = 0;
  int y = 40;

  gfx->fillScreen(BLACK);
  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(LIGHTGREY);

  gfx->setCursor(x, y);
  gfx->print("Hall ");
  gfx->println(hall);

  y = 120;
  gfx->setTextColor(CYAN);
  gfx->setCursor(x, y);
  gfx->println("Window");
  gfx->println("closing..");
}

unsigned short pIndex = 0;
unsigned short pSelected = false;
bool pChanged = false;
char buf[12];

typedef enum {
	BACK,
	TEXT,
  ENUM,
	NUMBER,
  CO2CAL,
  PORTAL
} MenuItemType;

typedef struct {
  MenuItemType type;
	const char *name;
	int *value;
  const char *text;
} MenuItem;

MenuItem menuItems[] {
  {.type = BACK, .name = "Back", .value = NULL, .text = "Go Back"},
  {.type = ENUM, .name = "Mode", .value = &mode, .text = NULL},
  {.type = NUMBER, .name = "CO2 Warning", .value = &co2UpperThreshold, .text = NULL},
  {.type = NUMBER, .name = "CO2 Target", .value = &co2LowerThreshold, .text = NULL},
  {.type = NUMBER, .name = "Minimum Temperature", .value = &tempLowerThreshold, .text = NULL},
  {.type = NUMBER, .name = "Max Open Time (min)", .value = &openTimeUpperThreshold, .text = NULL},
  {.type = NUMBER, .name = "Min Open Time (min)", .value = &openTimeLowerThreshold, .text = NULL},
  {.type = NUMBER, .name = "Hall 2 Open Time (min)", .value = &openTime2Threshold, .text = NULL},
  {.type = CO2CAL, .name = "CO2 Calibration", .value = NULL, .text = "Set now"},
  {.type = PORTAL, .name = "Settings Portal", .value = NULL, .text = "Start"}
};

void enumToText(int value) {
  Serial.print("VALUE: ");
  Serial.println(value);
  if (value == 0)
    snprintf(buf, 12, "%s", "OFF");
  else if (value == 1)
    snprintf(buf, 12, "%s", "ON");
  else
    snprintf(buf, 12, "%s", "Unknown");
}

// Asked before the CO2 sensor is calibrated. Only Up calibrates, so that
// pressing the middle button twice does not.
void calibrationConfirmDisplay() {
  gfx->fillScreen(BLACK);

  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(CYAN);
  gfx->setCursor(0, 30);
  gfx->println("Calibrate?");

  printTextSmall("Sets the current", 0, 70);
  printTextSmall("level to 400 ppm.", 0, 90);
  printTextSmall("Only after 20 min", 0, 120);
  printTextSmall("in fresh air.", 0, 140);

  if (co2Known())
    snprintf(textDisplay, sizeof(textDisplay), "Now: %u ppm", a1);
  else
    snprintf(textDisplay, sizeof(textDisplay), "Now: -- ppm");
  printTextSmall(textDisplay, 0, 180);

  // Beside the buttons
  printTextSmall("Yes", 195, 60);
  printTextSmall("No", 200, 140);
  printTextSmall("No", 200, 220);
}

void preferencesDisplay() {
  displayState = displayPreferences;

  if (pSelected && menuItems[pIndex].type == CO2CAL) {
    calibrationConfirmDisplay();
    return;
  }

  int x = 0;
  int y = 30;

  gfx->fillScreen(BLACK);

  gfx->setFont(&URW_Gothic_L_Book_30);
  gfx->setTextColor(CYAN);
  gfx->setCursor(x, y);
  gfx->println("Preferences");

  int i = 0;  

  if (pIndex > 1) {
    i = pIndex-1;
  }

  for (i; i < sizeof(menuItems)/sizeof(MenuItem); i++) {
    y += 20;
    printHeader(menuItems[i].name, x, y);
    y += 30;
    if (menuItems[i].type == NUMBER)
      printValue(*menuItems[i].value, x, y);
    else if (menuItems[i].type == ENUM) {
      enumToText(*menuItems[i].value);
      printTextLarge(buf, x, y);
    } else
      printTextLarge(menuItems[i].text, x, y);

    if (i == pIndex) {
      if (pSelected) {
        printTextLarge("+", 200, 60);
        printTextLarge("!", 200, 140);
        printTextLarge("-", 200, 220);
      } else
        printTextLarge("<", 200, y);
    }
  }
}

void increaseValue() {
  int i = pIndex;
  
  if (menuItems[i].type != NUMBER && menuItems[i].type  != ENUM)
    return;
  
  int value = *menuItems[i].value;

  if (menuItems[i].type == ENUM) {
    *menuItems[i].value = value + 1;
    if (*menuItems[i].value > 1)
      *menuItems[i].value = 1;
  } else {
    if (value >= 100) {
      *menuItems[i].value = value + 100;    
    } else {
      *menuItems[i].value = value + 1;
    }
    limitNumberSetting(menuItems[i].value);
  }

  if (value != *menuItems[i].value)
    pChanged = true;
}

void decreaseValue() {
  int i = pIndex;

  if (menuItems[i].type != NUMBER && menuItems[i].type  != ENUM)
    return;

  int value = *menuItems[i].value;

  if (menuItems[i].type == ENUM) {
    *menuItems[i].value = value - 1;
    if (*menuItems[i].value < 0)
      *menuItems[i].value = 0;
  } else {
    if (value <= 0) {
      *menuItems[i].value = 0;
    } else if (value <= 100) {
      *menuItems[i].value = value - 1;    
    } else {
      *menuItems[i].value = value - 100;
    }
  }

  if (value != *menuItems[i].value)
    pChanged = true;
}

void preferencesSelectedButtons(int button) {
  // The calibration question: Up is yes, the other buttons are no
  if (menuItems[pIndex].type == CO2CAL) {
    pSelected = false;
    if (button == BTN_UP) {
      calibrateCO2("menyn");
      preferencesSave();
      showDefaultDisplay();
    } else {
      preferencesDisplay();
    }
    return;
  }

  switch (button) {
    case BTN_UP:
      // Increase
      increaseValue();
      break;
    case BTN_DOWN:
      // Decrease
      decreaseValue();
      break;
    case BTN_MIDDLE:
      // Confirm and save
      pSelected = false;
      preferencesSave();
      break;
  }

  preferencesDisplay();
}

void preferencesSave() {
  if (pChanged) {
    preferences.begin("settings", false);
    preferences.putInt("mode", mode);
    preferences.putInt("co2Max", co2UpperThreshold);
    preferences.putInt("co2Min", co2LowerThreshold);
    preferences.putInt("openMax", openTimeUpperThreshold);
    preferences.putInt("openMin", openTimeLowerThreshold);
    preferences.putInt("open2", openTime2Threshold);
    preferences.putInt("tempMin", tempLowerThreshold);
    // Changed in the portal only
    preferences.putInt("screenOff", screenTimeout);
    preferences.putInt("brightness", screenBrightness);
    preferences.putInt("led", ledWarning);
    preferences.end();
    pChanged = false;
    Serial.println("Preferences saved");

    // The portal shows the same settings
    updatePortalFields();
  }
}

// Leave edit mode and save when the menu is left some other way than Back,
// for example by a window button
void leavePreferences() {
  pSelected = false;
  preferencesSave();
}

void preferencesHandleButtons(int button) {
  if (pSelected)
    return preferencesSelectedButtons(button);

  switch (button) {
    case BTN_UP:
      if (pIndex > 0) {
        pIndex--;
        preferencesDisplay();
      }  
      break;
    case BTN_DOWN:
      if (pIndex < sizeof(menuItems)/sizeof(MenuItem) -1) {
        pIndex++;
        preferencesDisplay();
      }  
      break;
    case BTN_MIDDLE:
      if (pIndex == 0) {
        // Close preferences
        preferencesSave();
        showDefaultDisplay();
      } else if (menuItems[pIndex].type == PORTAL) {
        // Access point for changing settings and WiFi network (issue #6)
        preferencesSave();
        startPortal();
        showDefaultDisplay();
      } else {
        pSelected = !pSelected;
        preferencesDisplay();
      }
      break;
  }
}

void refreshTime() {
  displayTimeWithHeader(120, 20, 1);
  displayTimeWithHeader(120, 170, 2);
}


// Refresh that happens often
void displayTimeWithHeader(int x, int y, int hall) {
  long diff;

  if (displayState == displayStats) {      
    if (hall == 1) {
      if (windowOpen) {
        printHeader("Open  ", x, y);
        diff = (millis() - openTime) / 1000;
        displayTime(diff, x, y + 20, 2, 2);
      } else {
        printHeader("Closed", x, y);
        diff = (millis() - closeTime) / 1000;
        displayTime(diff, x, y + 20, 2, 2);
      }
    } else if (hall == 2) {
      if (windowOpen2) {
        printHeader("Open  ", x, y);
        diff = (millis() - openTime2) / 1000;
        displayTime(diff, x, y + 20, 2, 2);
      } else {
        printHeader("Closed", x, y);
        diff = (millis() - closeTime2) / 1000;
        displayTime(diff, x, y + 20, 2, 2);
      }
    }
    
  } else if (displayState == displayWindowOpen) {
    diff = (millis() - openTime) / 1000;
    displayTime(diff, 0, 90, 3, 4);
  }
}

void displayTime(unsigned long seconds, unsigned int x, unsigned int y, unsigned int width, unsigned int height) {
  if (seconds >= 3600) {
    sprintf(timeDisplay, "%02d:%02d:%02d\0", seconds / 3600, (seconds % 3600) / 60, seconds % 60);
  } else if (seconds >= 600) {
    sprintf(timeDisplay, "%02d:%02d   \0", seconds / 60, seconds % 60);
  } else {
    sprintf(timeDisplay, "%d:%02d    \0", seconds / 60, seconds % 60);
  }
  if (width > 2)
    printTextLarge(timeDisplay, x, y);
  else
    printTextSmall(timeDisplay, x, y);
}
#line 1 "network.ino"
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

// Calibration of the CO2 sensor, at the end of the Device section. Not a
// setting: the list always starts at No, and choosing the other line
// calibrates once when the page is saved.
const char *calibrationHtml =
  "<label for='co2cal'>CO2 calibration: sets the current level to 400 ppm. Only after 20 min in fresh air.</label><br/>"
  "<select id='co2cal' name='co2cal' autocomplete='off'><option value='0' selected>No</option>"
  "<option value='1'>Calibrate now</option></select>\n";

// The saved password is never put in the portal page, which anyone near the
// device can open: the access point has no password. The field starts empty.
WiFiManagerParameter paramMqttPassword("mqttpassword", "MQTT password (empty: keep the saved one)", "", 40, "autocomplete='off'");

bool portalFieldsReady = false;

// Status texts for status.log and status.exception, kept until MQTT is up
#define STATUS_QUEUE_SIZE 8
String statusQueue[STATUS_QUEUE_SIZE];
bool statusQueueException[STATUS_QUEUE_SIZE];
int statusQueueLength = 0;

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

// Keep a number changed in the menu within the limits it has in the portal
void limitNumberSetting(int *value) {
  for (auto &s : numberSettings) {
    if (s.value == value)
      *value = constrain(*value, s.min, s.max);
  }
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
    String value = s.param->getValue();
    value.trim();
    // Characters that would break the page when the value is shown in it
    for (const char *c = "'\"<>"; *c; c++)
      value.replace(String(*c), "");
    if (value.length() == 0 && !s.allowEmpty)
      value = s.fallback;
    *s.value = value;
  }
  cleanMqttPrefix();

  // A port that is not a number from 1 to 65535 becomes the default
  long port = mqttPort.toInt();
  mqttPort = (port >= 1 && port <= 65535) ? String(port) : String(MQTT_PORT);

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

  // Use new broker settings at the next connect
  if (brokerSignature() != brokerBefore) {
    mqtt.disconnect();
    mqtt.setHost(mqttServer.c_str(), mqttPort.toInt());
  }

  updatePortalFields();

  if (wm.server->hasArg("co2cal") && wm.server->arg("co2cal").toInt() == 1)
    calibrateCO2("portalen");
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
                mqttServer.c_str(), mqttPort.c_str(), mqttUser.c_str(), mqttPrefix.c_str(), mqttClientId.c_str());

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

    if (section == SECTION_DEVICE)
      wm.addParameter(new WiFiManagerParameter(calibrationHtml));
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

  // Status texts that could not be sent earlier
  sendStatusQueue();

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
    case SEND_CLOSE:
      feed = &feedHall1Autoclose;
      value = "1";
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
  }

  statusQueue[statusQueueLength] = text;
  statusQueueException[statusQueueLength] = exception;
  statusQueueLength++;

  sendStatusQueue();
}

void sendStatusQueue() {
  while (statusQueueLength > 0 && mqtt.connected()) {
    String payload = mqttClientId + ": " + statusQueue[0];
    if (!mqttPublish(statusQueueException[0] ? feedStatusException : feedStatusLog, payload.c_str()))
      return;

    for (int i = 1; i < statusQueueLength; i++) {
      statusQueue[i - 1] = statusQueue[i];
      statusQueueException[i - 1] = statusQueueException[i];
    }
    statusQueueLength--;
  }
}

#line 1 "sensor.ino"
void setupMHZ19() {
  mySerial.begin(BAUDRATE);
  myMHZ19.begin(mySerial);

  // Disable auto calibration
  myMHZ19.autoCalibration(false);

  char myVersion[4];
  myMHZ19.getVersion(myVersion);

  Serial.print("\nFirmware Version: ");
  for (byte i = 0; i < 4; i++)
  {
    Serial.print(myVersion[i]);
    if (i == 1)
      Serial.print(".");
  }
  Serial.println("");

  // Top of the measuring range, 0 when the sensor did not answer
  int range = myMHZ19.getRange();
  if (range >= 1000)
    co2Range = range;
  Serial.print("Range: ");
  Serial.println(range);
  Serial.print("Background CO2: ");
  Serial.println(myMHZ19.getBackgroundCO2());
  Serial.print("Temperature Cal: ");
  Serial.println(myMHZ19.getTempAdjustment());
  Serial.print("ABC Status: "); myMHZ19.getABC() ? Serial.println("ON") :  Serial.println("OFF");
}

unsigned int getAvg(unsigned int values[], int sizeOfArray) {
  if (counter == 0) {
    return values[0];
  }
  unsigned int sum = 0;
  int iMax = sizeOfArray;
  if (counter + 1 < sizeOfArray)
    iMax = counter + 1;
  
  for (int i = 0; i < iMax; i++) {
    sum += values[i];
  }
  
  return sum / iMax;
}

void resetMinuteAverages() {
  temperatureSum = 0;
  temperatureCount = 0;
  humiditySum = 0;
  humidityCount = 0;
}

void readSensors() {
  readCO2();
  checkCo2Abc();
  readDHT();
}

// The sensor's automatic calibration (ABC) takes the lowest level of each day
// for fresh air. That is wrong in a hall which is not aired that far every
// day, and makes the values drift downwards. It is turned off in
// setupMHZ19(), but the sensor starts at the same moment as the ESP32 and may
// not be listening yet, so it is checked once more a minute later. After that
// the library repeats the command every 12 hours.
void checkCo2Abc() {
  static bool checked = false;
  if (checked || millis() < CO2_ABC_CHECK_DELAY)
    return;
  checked = true;

  // getABC() also returns true when the sensor did not answer
  bool on = myMHZ19.getABC();
  if (myMHZ19.errorCode != RESULT_OK) {
    Serial.println("ABC status not read, turning ABC off again");
    myMHZ19.autoCalibration(false);
  } else if (on) {
    myMHZ19.autoCalibration(false);
    statusLog("CO2-sensorns automatiska kalibrering var på en minut efter start och har stängts av igen");
  }
}

// Start the averages and the health checks afresh, after a gap in the
// readings or a calibration
void restartCo2Tracking() {
  counter = 0;
  co2ChangeTime = millis();
  co2NotLowTime = millis();
}

// Zero point calibration: tells the sensor that the air around it holds
// 400 ppm right now. Only right after at least 20 minutes in fresh air:
// done in used air it makes every later value too low.
void calibrateCO2(const char *from) {
  if (co2Error) {
    statusException(String("CO2-kalibrering från ") + from + " gjordes inte: sensorn svarar inte");
    return;
  }

  String text = String("CO2-sensorn kalibrerad från ") + from + ": ";
  if (a1 > 0)
    text += String(a1) + " ppm sattes till 400 ppm";
  else
    text += "aktuell halt sattes till 400 ppm";

  myMHZ19.calibrate();
  Serial.printf("CO2 calibration sent, result %d\n", myMHZ19.errorCode);
  statusLog(text);

  co2Stuck = false;
  co2Low = false;
  restartCo2Tracking();
}

// Checks on a valid reading that show a sensor in trouble although it
// answers: a reading that never changes, and a reading at the top of the
// measuring range
void checkCo2Reading() {
  unsigned long now = millis();

  if (CO2 != co2LastReading) {
    co2LastReading = CO2;
    co2ChangeTime = now;
    if (co2Stuck) {
      co2Stuck = false;
      statusLog("CO2-sensorns värde ändras igen");
    }
  } else if (!co2Stuck && now - co2ChangeTime >= CO2_STUCK_TIME) {
    co2Stuck = true;
    statusException("CO2-sensorn har visat exakt " + String(CO2) + " ppm i " + String(CO2_STUCK_TIME / 60000) +
                    " min och räknas som okänd. Den kan ha hängt sig.");
  }

  co2AtTop = CO2 >= co2Range;
  if (!co2AtTop) {
    co2BelowTopTime = now;
    co2TopReported = false;
  } else if (!co2TopReported && now - co2BelowTopTime >= CO2_TOP_TIME) {
    co2TopReported = true;
    statusException("CO2 ligger i toppen av sensorns mätområde (" + String(co2Range) + " ppm) sedan " +
                    String(CO2_TOP_TIME / 60000) + " min. Den verkliga halten kan vara högre.");
  }
}

// A level below that of outdoor air does not exist: the sensor has drifted
// and needs calibration. Reported once a day while it lasts. The value is
// still used, since it follows the real level.
void checkCo2Low() {
  unsigned long now = millis();
  static bool reported = false;

  if (a1 >= CO2_LOW_LIMIT) {
    co2NotLowTime = now;
    co2Low = false;
    return;
  }

  if (now - co2NotLowTime < CO2_LOW_TIME)
    return;

  co2Low = true;
  if (!reported || now - co2LowReportTime >= CO2_LOW_REPORT_INTERVAL) {
    reported = true;
    co2LowReportTime = now;
    statusException("CO2-sensorn visar " + String(a1) + " ppm, lägre än utomhusluft (ca 420 ppm), sedan " +
                    String(CO2_LOW_TIME / 60000) + " min. Den har troligen drivit och behöver kalibreras.");
  }
}

void readCO2() {
  CO2 = myMHZ19.getCO2();

  // A failed reading is left out of the averages. After a few in a row the
  // CO2 level counts as unknown, see co2Known().
  if (myMHZ19.errorCode != RESULT_OK || CO2 == 0) {
    co2Failures++;
    if (co2Failures >= CO2_FAILURES && !co2Error) {
      co2Error = true;
      statusException("CO2-sensorn svarar inte");
    }
    return;
  }

  co2Failures = 0;
  if (co2Error) {
    co2Error = false;
    statusLog("CO2-sensorn svarar igen");
    // The averages hold readings from before the gap
    restartCo2Tracking();
  }

  checkCo2Reading();

  // Store min and max CO2
  if (CO2 < minCO)
    minCO = CO2;
  if (CO2 > maxCO)
    maxCO = CO2;

  // Store CO2 for last minute, 5 minutes and 15 minutes
  avg1[counter % 6] = CO2;
  avg5[counter % (30)] = CO2;
  avg15[counter % (90)] = CO2;

  // Calculate average
  a1 = getAvg(avg1, 6);
  a5 = getAvg(avg5, 30);
  a15 = getAvg(avg15, 90);

  counter++;

  checkCo2Low();
}

// Temperature and humidity keep their last value through single failed
// readings, and become unknown (NAN) when the sensor has been silent for
// DHT_TIMEOUT. They start unknown.
void readDHT() {
  float newT = dht.readTemperature();
  float newH = dht.readHumidity();
  
  if (!isnan(newT)) {
    temperature = (newT + temperatureOffset) / 100 * 100;
    temperatureSum += temperature;
    temperatureCount++;
  }
  
  if (!isnan(newH)) {
    humidity = newH + humidityOffset;
    humiditySum += newH + humidityOffset;
    humidityCount++;
  }

  if (!isnan(newT) || !isnan(newH)) {
    dhtValidTime = millis();
    if (dhtError) {
      dhtError = false;
      statusLog("Temperatursensorn svarar igen");
    }
  } else if (millis() - dhtValidTime >= DHT_TIMEOUT) {
    temperature = NAN;
    humidity = NAN;
    if (!dhtError) {
      dhtError = true;
      statusException("Temperatursensorn svarar inte");
    }
  }
}
#line 1 "serial.ino"
void serialLog() {
  Serial.print("CO2 Current/Min/Max: ");
  Serial.print(CO2);
  Serial.print("/");
  Serial.print(minCO);
  Serial.print("/");
  Serial.print(maxCO);

  Serial.print(" Avg 1/5/15 min: ");
  Serial.print(a1);
  Serial.print("/");
  Serial.print(a5);
  Serial.print("/");
  Serial.print(a15);

  Serial.print(" Temp: ");
  Serial.print(temperature);
  Serial.print(" °C");
  Serial.print(" Humidity: ");
  Serial.print(humidity, 0);
  Serial.println(" %");
}
