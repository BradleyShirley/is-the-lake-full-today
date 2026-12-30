# Is the Lake Full Today?

A round, battery-powered ESP32 desk clock for anyone who keeps an eye on Lake Travis. The clock face gives you the time and the latest lake percentage at a glance. Tap it to see how the water level has changed, or swipe over to check the weather where the clock is sitting.

**Project status · Design stage.** The screens and update behavior below describe the planned firmware.

## On the round display

| Face | What you’ll see |
| --- | --- |
| **Clock** | Large Central Time digits, the date, and a small Lake Travis percent-full reading. The clock syncs over Wi-Fi using NTP and adjusts for daylight saving time. |
| **Weather** | The detected city and its hourly forecast, including temperature, rain chance, and wind. |
| **Lake Travis** | A blue waterline behind a large percent-full reading. Tap for the mean water elevation in feet, the rise or fall over the past week, and the date of the reading. |

Swipe between all three faces. A four-bar battery icon stays in the same spot on each one, leaving the big percentage on the lake face unambiguously about water.

## Where the readings come from

The ESP32 will contact each source directly over Wi-Fi. The project requires no companion server or hosted dashboard.

- **Lake level** — Check the Texas Water Development Board’s 30-day CSV every six hours. Use the newest dated row for the lake report and compare its elevation with the reading seven days earlier. The percentage describes how much of the lake’s conservation storage is full. [Lake Travis readings](https://waterdatafortexas.org/reservoirs/individual/travis) · [30-day CSV](https://waterdatafortexas.org/reservoirs/individual/travis-30day.csv)
- **Weather** — On startup and when joining a different Wi-Fi network, ask an IP geolocation service for the approximate city and coordinates of the connection. Use those coordinates with the National Weather Service points endpoint and refresh the hourly forecast for that location. A VPN or mobile hotspot can place the forecast in a nearby or distant city, so show the detected city on the weather face. If location lookup or forecast coverage is unavailable, show that status. [National Weather Service API](https://www.weather.gov/documentation/services-web-api)
- **Offline** — Keep the last successful lake report and its observation date on the device. If Wi-Fi drops, the clock keeps ticking while powered and the lake face shows when its reading was taken.

## Hardware and power

| Part | Role |
| --- | --- |
| Waveshare ESP32-S3-Touch-LCD-1.28 | Wi-Fi and a round 1.28-inch, 240 × 240 touchscreen for the three faces. |
| 1,100 mAh single-cell 3.7 V rechargeable pack | Powers the desk buddy away from the cable. Plug USB-C into the board to recharge through its onboard charger. |

The battery indicator will estimate charge from the board’s voltage reading. Smoothing the readings will keep the bars steady during Wi-Fi updates, and a low-battery symbol will signal when to plug in. Calibration on the actual pack is part of the build. [Battery indicator issue](https://github.com/BradleyShirley/is-the-lake-full-today/issues/1) · [Waveshare board documentation](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.28)
