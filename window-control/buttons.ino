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
        default:
          // No menu while a toast is shown
          break;
      }
      break;
  }
}

void windowClosePress(int hall) {
  Serial.print("Window close press, Hall ");
  Serial.println(hall);
  
  // The close contact also goes active when the device has closed the window
  // itself. That is not a press on the wall button, so it is not sent as one:
  // the reason for the closing has been sent already, see closeWindow().
  if (hall == 1) {
    bool own = ownClose && millis() - ownCloseTime < OWN_CLOSE_ECHO;
    ownClose = false;

    stop = false;
    windowOpen = false;
    closeTime = millis();
    windowClosingDisplay(1);
    if (own)
      Serial.println("Close contact follows the device's own closing, not sent as a button press");
    else
      mqttSendEvent(RECEIVE_CLOSE);
  } else {
    bool own = ownClose2 && millis() - ownCloseTime2 < OWN_CLOSE_ECHO;
    ownClose2 = false;

    stop2 = false;
    windowOpen2 = false;
    closeTime2 = millis();
    windowClosingDisplay(2);
    if (own)
      Serial.println("Close contact follows the device's own closing, not sent as a button press");
    else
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

  // If button released after both buttons pressed, treat windows as closed.
  // Pressing both stops the window where it is. Counting it as closed is on
  // purpose: it is the way to leave a window standing open, since the device
  // then does not close it.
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