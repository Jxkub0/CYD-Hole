# CYD-Hole
Network-wide ad blocker (DNS sinkhole) for the ESP32-2432S028 "Cheap Yellow Display", with a Pi-hole style touch UI.
Not affiliated with Pi-hole.

![Screens](previews/sheet-1.png)

## Flash
`cyd-hole.bin` is a complete image (bootloader + app + blocklist). Write it at address **0x0**:

    pip install esptool
    esptool --chip esp32 --baud 460800 write-flash 0x0 cyd-hole.bin

Or use a browser flasher such as https://espressif.github.io/esptool-js/ (Chrome/Edge) with address `0x0`.
If it won't connect, hold BOOT while it says "Connecting". Flashing erases saved settings.

## Set up
1. Pick your 2.4 GHz Wi-Fi on the screen and type the password.
2. On each device you want ad-free, open its Wi-Fi settings and set the **DNS server** to the address shown on the dashboard.
   No router changes are needed. Remove any second DNS server, and turn off "Private DNS" on Android.
3. If the address ever changes, turn on **Settings > Keep this IP address**.

## Updates
The device checks this repository every 5 minutes and shortly after starting (the repository must be public). When there is a newer version it asks, and installs by itself
after 60 seconds without an answer. "Not now" waits a day. Downloads are checked before use, and a version that doesn't
stay running for 30 seconds is rolled back. Anyone who can push to this repository can update the device.
To publish: raise `FW_VERSION`, run `tools/make.sh`, then `tools/release.sh "What changed"`, and push `update/`.

Web admin: `http://<device ip>` or `http://cyd.hole`. The login is on the Settings screen.

## Rescue
If the picture is scrambled or colours are wrong, tap **BOOT**. Each tap tries the next mode and remembers it: three colour
variants, then the next display type. "Type A, old tone" is Type A with the greys as they were before 1.2.0. Hold **BOOT** for 3 seconds to calibrate touch.
Calibration shows at every start (it skips after 20 seconds once touch has been calibrated); turn that off under Settings.

## Screen
**Settings > Rotate screen** turns the picture a quarter turn per tap (landscape and portrait, both ways up). Touch follows, no new
calibration needed. **60 fps mode** doubles the speed of the display connection. It is offered once and switches itself back unless
you confirm the picture is clean. "Last scroll" at the bottom of Settings shows the measured frame rate.

![Portrait](previews/sheet-5.png)

**Settings > Theme and font** has eight colour themes and five fonts. A tap applies and saves the choice.

![Themes](previews/sheet-6.png)
![Theme and font](previews/sheet-7.png)

## Statistics
Statistics and the query log survive restarts, updates and power cuts. They are saved one minute after starting, then every 5 minutes
when there is something new, and before a restart from the menu or an update, so pulling the plug loses a few minutes at most.
"Last 24 hours" stays a moving window; the top lists keep counting until **Settings > Reset statistics**, which also wipes the saved copies.
This means recently visited domains are stored on the device, unencrypted.

## Limits
DNS blocking can't remove ads served from the same domain as the content (YouTube, Twitch, some in-app ads).
Devices using their own encrypted DNS bypass it. IPv4 only, roughly 110,000 domains.
The web admin is plain HTTP, so keep it on your own network.

## Source
`src/` firmware, `sim/` PC simulator and tests, `tools/make.sh` build (paths in `tools/build.py`).
Uses Arduino-ESP32 3.0.7 (LGPL), LovyanGFX 1.2.0 (FreeBSD), StevenBlack/hosts (MIT), Font Awesome Free, Roboto, Roboto Condensed, Nunito, Bitter and VT323 (OFL).
`tools/mkfont.py` bakes the fonts.
