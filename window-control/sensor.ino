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

  Serial.print("Range: ");
  Serial.println(myMHZ19.getRange());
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
  readDHT();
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
    // Start the averages over: the readings from before the outage say
    // nothing about the air now, and a low old average could close the
    // window while CO2 is still high
    counter = 0;
  }

  // Store min and max CO2
  if (CO2 > 0 && CO2 < minCO)
    minCO = CO2;
  else if (CO2 > maxCO)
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