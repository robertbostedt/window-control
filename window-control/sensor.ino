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