# Window Control

Control electric windows based on sensor data or time.

Hardware hooks in parallel to existing buttons used to control windows.

![Devices](resources/devices.jpeg)

# Configuration

Preferences can be set from a menu. If device screen is off, press any keys to turn it on, then press any key again to open preferences. Navigate preferences with up and down buttons. Select for change with middle button. Change value with up and down. Confirm change with middle button, which also saves it. Changes are saved as well when the menu is left some other way. Go Back brings you to the main screen.

![Menu](resources/menu.jpeg)

WiFi and MQTT is configured using a computer or mobile device. If not connected before, an access point will be available. Connect to it and choose WiFi network the device should connect to.

A default WiFi network and an MQTT login can be built into the firmware: copy `window-control/secrets.example.h` to `secrets.h` and fill it in. The device switches to that network, and starts using that login, at its first start with the new firmware. What is saved later in the portal stays until the values in `secrets.h` change.

To change WiFi or MQTT settings later, choose WiFi Setup, Start portal in the menu. The access point "Window Control" then runs for 5 minutes, and the screen shows "Portal" in the bottom right corner. A hidden network is entered by name on the WiFi page.

Set MQTT details to have measurements and events logged. The defaults point to a Mosquitto broker on 10.0.0.75:1883 without TLS; they and the feed names are in `window-control/mqtt_config.h`. An empty user connects without login. The portal does not show the saved MQTT password: leave that field empty to keep it, and clear the user to remove the login. Every value is sent as one number per message (QoS 1, not retained) to `<prefix>/<feed>`, prefix `sobhanasensors/feeds` by default:

| Feed | Payload |
|---|---|
| `inomhusklimat-co2.dhammasal-co2` | CO2, 1 minute average (ppm) |
| `inomhusklimat-temp.dhammasal-temp` | Temperature, 1 minute average (°C) |
| `inomhusklimat-fukt.dhammasal-fukt` | Humidity, 1 minute average (%) |
| `fonster.dhammasal-sal1`, `fonster.dhammasal-sal2` | Window button: 1 open, 0 closed, 0.5 stopped |
| `fonster.dhammasal-sal1-autostangt`, `fonster.dhammasal-sal2-autostangt` | 1 when the device closes the window |
| `status.log` | Startup text |
| `status.exception` | Errors, such as a sensor not responding or a lost MQTT connection |

Versions up to 2022 sent to Adafruit IO.

![Adafruit](resources/adafruit.jpeg)

# Hardware

![Circuit bords](resources/circuit-boards.jpeg)

ESP32.

240x240px IPS screen.

MH-Z19B CO2 reader.

DHT temperature and humidity sensor.

LED for signaling high CO2 level.

Simple voltage divider for reading 24v signal from existing system.

MOSFET for allowing 24v signal to pass trough, emulating button press.

# Software

Written in Arduino IDE 2.0.

Coded in C.

**Extra Fonts**

http://oleddisplay.squix.ch/

**Modifying font**

https://tchapi.github.io/Adafruit-GFX-Font-Customiser/

# Enclosures

Boxes for installing the components are modelled in Fusion 360.

https://a360.co/3J9pDIU

![Model](resources/model.jpeg)

# Libraries

These libraries needs to be installed in Arduino IDE to be able to build.

**EspSoftwareSerial** by Dirk Kaar, Peter Lerup

https://github.com/plerup/espsoftwareserial/

**MH-Z19** by Jonathan Dempsey

https://github.com/WifWaf/MH-Z19/blob/master/examples/RetrieveDeviceInfo/RetrieveDeviceInfo.ino

**GFX Library for Arduino** by Moon On Our Nation

https://github.com/moononournation/Arduino_GFX/blob/master/examples/HelloWorld/HelloWorld.ino

**FTDebouncer** by Ubi de Feo

https://github.com/ubidefeo/FTDebouncer

**DHT sensor library** by Adafruit

https://github.com/adafruit/DHT-sensor-library

**WiFiManager** by tzapu

https://github.com/tzapu/WiFiManager

**MQTT** by Joel Gaehwiler

https://github.com/256dpi/arduino-mqtt

The exact versions are pinned in `window-control/sketch.yaml`, which arduino-cli uses:

```
arduino-cli compile --profile esp32dev window-control
arduino-cli upload --profile esp32dev -p <port> window-control
```
