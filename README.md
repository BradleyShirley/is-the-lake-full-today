# Is the Lake Full Today?

A round, battery-powered ESP32 desk clock for anyone who keeps an eye on Lake Travis. The clock face gives you the time and the latest lake percentage at a glance. Tap it to see how the water level has changed, or swipe over to check the weather where the clock is sitting.

**First firmware draft.** The Arduino sketch targets the Waveshare ESP32-S3-Touch-LCD-1.28 Rev 3. Physical display, gesture direction, battery calibration, and live feed behavior still need a bench test. [Open the sketch](LakeClock/LakeClock.ino)

## On the round display

| Face | What you’ll see |
| --- | --- |
| **Clock** | Large Central Time digits, the date, and a small Lake Travis percent-full reading. The clock syncs over Wi-Fi using NTP and adjusts for daylight saving time. |
| **Weather** | The detected city and an illustrated hourly forecast. A sun, crescent moon, cloud, rain shower, snowflake, lightning bolt, or bank of fog sits above temperature, rain chance, and wind. |
| **Lake Travis** | Two layers of gently moving blue water sit above the percent-full reading. The water rises and falls with the reported level. Tap for the mean water elevation in feet, the rise or fall over the past week, and the date of the reading. |

The display cycles **Clock → Weather → Lake Travis** every 60 seconds. Swipe left or right to switch immediately. A swipe or navigation tap gives you a fresh minute on the selected face. Wi-Fi setup stays on screen until you leave it. A four-bar battery icon stays in the same spot on each one, leaving the big percentage on the lake face unambiguously about water.

## Where the readings come from

The ESP32 contacts each source directly over Wi-Fi. The project requires no companion server or hosted dashboard.

- **Lake level** — Check the Texas Water Development Board’s 30-day CSV every six hours. Use the newest dated row for the lake report and compare its elevation with the reading seven days earlier. The percentage describes how much of the lake’s conservation storage is full. [Lake Travis readings](https://waterdatafortexas.org/reservoirs/individual/travis) · [30-day CSV](https://waterdatafortexas.org/reservoirs/individual/travis-30day.csv)
- **Weather** — On startup and when joining a different Wi-Fi network, ask ipapi.co for the approximate city and coordinates of the connection. Use those coordinates with the National Weather Service points endpoint and refresh the hourly forecast for that location. A VPN or mobile hotspot can place the forecast in a nearby or distant city, so show the detected city on the weather face. If location lookup or forecast coverage is unavailable, show that status. [National Weather Service API](https://www.weather.gov/documentation/services-web-api)
- **Offline** — Keep the last successful lake report and its observation date on the device. If Wi-Fi drops, the clock keeps ticking while powered and the lake face shows when its reading was taken.

## Hardware and power

| Part | Role |
| --- | --- |
| Waveshare ESP32-S3-Touch-LCD-1.28 | Wi-Fi and a round 1.28-inch, 240 × 240 touchscreen for the three faces. |
| 1,100 mAh single-cell 3.7 V rechargeable pack | Powers the desk buddy away from the cable. Plug USB-C into the board to recharge through its onboard charger. |

The battery indicator estimates charge from the board’s voltage reading. Smoothing the readings will keep the bars steady during Wi-Fi updates, and a low-battery symbol will signal when to plug in. Calibration on the actual pack is part of the build. [Battery indicator issue](https://github.com/BradleyShirley/is-the-lake-full-today/issues/1) · [Waveshare board documentation](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.28)

## Build and first boot

1. In Arduino IDE 2, install **esp32 by Espressif Systems 3.2.1** in Boards Manager. Select **ESP32S3 Dev Module**, 16 MB flash, **QSPI PSRAM**, and **16M Flash (3MB APP/9.9MB FATFS)** (`app3M_fat9M_16MB`, two firmware slots).
2. In Library Manager, install **Adafruit GC9A01A** with its dependencies, **ArduinoJson 7.4.2**, and **WiFiManager 2.0.17** by tzapu.
3. Open [LakeClock.ino](LakeClock/LakeClock.ino), select the board’s USB port, verify, and upload. On first boot, join the setup network and enter the key shown on the round screen. Open `192.168.4.1` in your phone browser if the setup page does not open automatically. Select your 2.4 GHz Wi-Fi and save its password.
4. Once connected, allow time for the clock to sync before the first HTTPS requests. Swipe between faces, tap the clock to jump to Lake Travis, and tap the lake face to switch between the waterline and the reading details.

The Wi-Fi password stays on the ESP32. The location service sees the network’s public IP, and the weather request uses the resulting approximate coordinates. The clock always shows Central Time. A setup network appears after reboot if the saved Wi-Fi is unreachable.

### First hardware checks

- Compare the lake percentage, date, and weekly change with the linked TWDB report. Disconnect Wi-Fi and check that the last lake reading still has its date.
- Check the detected city on the weather face, then try another network. Confirm the interface responds to touch while requests are in progress.
- Compare reported battery bars at several charge levels against a meter on the 1,100 mAh pack. Charging can raise terminal voltage. The bars estimate charge and do not indicate charger status.


## Updating over Wi-Fi

Flash the complete `LakeClock` sketch folder over USB once using the partition setting above. For later firmware versions:

1. Open a successful [Compile LakeClock run](https://github.com/BradleyShirley/is-the-lake-full-today/actions/workflows/firmware.yml), download `LakeClock-WiFi-update` under **Artifacts**, and unzip it. You can send the enclosed `LakeClock.ino.bin` directly to the clock owner.
2. Keep the clock powered and connect a phone or computer to the same Wi-Fi. With the clock already running, hold **BOOT** for three seconds.
3. Open the HTTP address displayed on the clock. Sign in as `clock` with the temporary password shown, choose `LakeClock.ino.bin`, and select **Install and restart**. The update page stays open for five minutes.

## Lakeside lore

Watch the waterline. If something jumps, see if you can catch it. The lake has a name worth tapping, boaters who know when to celebrate, and someone who keeps the campfire going after midnight.
