# Licence texts for the firmware images

The arcade images contain code from the projects below. Their licences ask
that these texts travel with every copy of a firmware image, so each release
links to this folder.

| File | Covers |
|---|---|
| `../LICENSE` | Pulse Arcade itself, ESPHome's GPLv3 parts and the doomgeneric engine (GNU GPL version 3) |
| `Apache-2.0.txt` | ESP-IDF 5.5.6, Espressif's precompiled Wi-Fi, PHY and Bluetooth libraries, Mbed TLS and the NimBLE Bluetooth LE host (Apache License 2.0), copied from ESP-IDF's `LICENSE` |
| `NOTICE-NimBLE.txt` | The Apache Mynewt NimBLE `NOTICE` file, from ESP-IDF's `components/bt/host/nimble/nimble/NOTICE` (controller build only) |
| `MIT-esp-hub75.txt` | The esp-hub75 panel driver 0.3.5 (MIT), as modified by Apollo Automation in `../third_party/esp-hub75/` (changes listed at the end of its `README.md`, same licence), and `engine/pd_picture.h`, which follows its code |
| `MIT-FreeRTOS.txt` | The FreeRTOS kernel (MIT), from ESP-IDF's `components/freertos/FreeRTOS-Kernel/LICENSE.md` |
| `BSD-lwIP.txt` | The lwIP network stack (BSD-3-Clause), from ESP-IDF's `components/lwip/lwip/COPYING` |
| `BSD-wpa_supplicant.txt` | wpa_supplicant (BSD), ESP-IDF's `components/wpa_supplicant/COPYING` followed by its `README`, which holds the licence terms |
| `newlib.txt` | The newlib C library (BSD-style and similar notices), from ESP-IDF's `components/newlib/COPYING.NEWLIB` |

The Freedoom game data notice (BSD-3-Clause) is in `../gamedata/COPYING.freedoom.txt`,
and the Apollo Automation Pulse MIT notice is in the main `README.md`.
