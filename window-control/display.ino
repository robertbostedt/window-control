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