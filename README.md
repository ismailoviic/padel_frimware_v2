# Padel RJ2 firmware

WT32-ETH01 V1.4, classic ESP32, 4 MB. [Live monitor](https://padel-rj2-monitor-ess.ismail-ess-2096.chatgpt.site) · [Dashboard repository](https://github.com/ismailoviic/padel_dashboard_v2) · [OTA manifest](https://raw.githubusercontent.com/ismailoviic/padel_frimware_v2/ota/manifest.txt)

## Arduino IDE on WT32-ETH01

The source supports the Arduino-ESP32 board packages 4.0.0, 3.3.13 and 2.0.17. Choose the package you already use. Build 4 and the refreshed OTA demo ZIP use `12345678` for the Padel-RJ2-XXXXXX setup network. The device keeps its individual viewing key and saved network credentials.

**Bench testing only.** This shared password is public. Anyone nearby who joins during setup can see the viewing key and change device settings. Configure the board in a trusted place and restore individual setup passwords before field deployment.

For an existing board, connect Ethernet with Internet access or use saved Wi-Fi, then press EN to trigger OTA. If the board is offline and you cannot join its old setup network, flash the Arduino ZIP over serial. Forget the previous Padel network on the phone if it remembers the old password.

- **Test the sensors and dashboard immediately** with [RJ2-Arduino.zip](https://raw.githubusercontent.com/ismailoviic/padel_frimware_v2/main/first-flash/RJ2-Arduino.zip). This is build 4 with the relay included.
- **Test an automatic update** with [RJ2-OTA-Test.zip](https://raw.githubusercontent.com/ismailoviic/padel_frimware_v2/main/first-flash/RJ2-OTA-Test.zip). This starts at build 1. It downloads the newer application from GitHub before it can stream to the dashboard.

### First cable flash

1. Extract the entire selected ZIP into a fresh directory and open Padel_RJ2/Padel_RJ2.ino. Keep the header files with it, including RJ2Crypto.h.
2. Install **MFRC522 1.4.12** and **PubSubClient 2.8** in Library Manager. Select **WT32-ETH01 Ethernet Module**, **Minimal SPIFFS (1.9 MB APP with OTA)** and 115200 upload speed. Leave full flash erase disabled to preserve stored settings. The OTA demo requires two application slots.
3. Use your working UART programmer with 3.3 V logic. BOOT on, pulse EN, upload. BOOT off, open Serial Monitor at 115200 and pulse EN again. Do not bridge C1.
4. Record the setup password and viewing key printed at boot. The device checks Ethernet first, then stored 2.4 GHz Wi-Fi. If neither reaches the Internet, join Padel-RJ2-XXXXXX with `12345678`. Stay connected despite the no-Internet warning. Visit http://192.168.4.1/ and save your Wi-Fi details. **Leave the dashboard host blank**, including on build 1. The board restarts.
5. Look for GitHub OTA HTTP 200. A board running build 3 should show `Running 3, GitHub 4`, then `Image verified. Restarting.` and finally `Running 4, GitHub 4`. The demo starts at build 1. Keep power stable. When versions match, expect Encrypted sample sent. Open the monitor and enter the viewing key. Use test badges.
6. Send S at 115200 baud for setup. The access point closes after five minutes and the board retries. A blank network name keeps stored credentials. Type off in the host field on build 4 for serial-only reporting. Credentials are stored in local NVS. Keep serial logs and viewing keys private.

### Legacy prebuilt images

These two original full images use the previous generated setup password until updated. Use the Arduino ZIP above for the fixed password immediately.

Use either first-flash/RJ2-build-1-full.bin for the OTA demonstration or first-flash/RJ2-build-2-full.bin to start the relay directly. These are full 4 MB board installation images written at address 0x0 with esptool, for example with esptool 4:

    python -m esptool --chip esp32 --port COM5 --baud 115200 write_flash 0x0 first-flash/RJ2-build-1-full.bin

Replace COM5 with the actual port. Full images overwrite the bootloader, NVS, partition table and app in the written range. Back up existing data first. Never use a full image for OTA. Bootloader and app from the local build may differ from GitHub Actions builds due to build metadata.

## Signals

Build 4 flashes one J3 blue LED for about 200 ms per successful send, in order GPIO17, 12, 5, 2. Both J5 white LEDs (GPIO33, active high) start on during sampling. They toggle together just after the fourth flash ends and stay in the new state for the next four sends. Failed sends and serial-only reports leave the cycle unchanged. Success means the MQTT client accepted the publish or the HTTPS endpoint returned 204. MQTT QoS 0 does not confirm dashboard receipt.

The monitor shows the blue LED assigned to the last received report. White shows the illumination during the LDR sample, so the change after send 4 first appears in report 5.

J4 is 3.3 V with W2 fitted. LDRs use ADC1 GPIO36, 35, 32. RC522 uses CS15, SCK14, MOSI4, MISO39 and R5 reset pull-up. A sensor task polls every 50 ms and holds the most recent UID for three seconds. LED indicators are commanded states. Brief scans or intermediate badges may be missed.

By default build 4 publishes every three seconds to the EMQX public test broker over TLS, with an additional AES-GCM encrypted payload and a random board-specific key. No retained messages. Anyone with the viewing key could also simulate frames. Use for bench testing only. Broker and network operators can see metadata. See the dashboard README for the format and optional self-hosted HTTPS mode. Never enter the Site URL into the device.

## Releasing updates

Edit Padel_RJ2/, increase RJ2_BUILD in Version.h and push to main. The Actions workflow compiles using the OTA partition scheme and publishes increasing builds only to the ota branch. Check the Actions result and manifest. The release workflow stays pinned to core 2.0.17 for existing devices. A separate workflow compiles the main sketch and OTA demo on 3.3.13 and 4.0.0. The ZIP files are snapshots, so refresh them with the matching checksums for each source release. The board checks on startup, every 15 minutes when current and every two minutes after an unavailable or failed check. HTTPS validates the server certificate. The firmware checks model, size, increasing version, image format and SHA-256 before selecting the new partition. The GitHub account and Actions workflow are trusted. These are not independently signed images. There is no automatic recovery from a bad build that boots but crashes. Keep a serial programmer available.

## Troubleshooting

- Ethernet uses LAN8720 address 1, power 16, MDC23, MDIO18 and clock input 0. A TCP reachability probe precedes NTP and certificate-verified HTTPS. Allow outbound DNS, NTP and HTTPS to raw.githubusercontent.com. Check network time before troubleshooting TLS.
- Allow broker.emqx.io TCP 8883 from the board and WSS 8084 from the browser. Check the computer clock if readings stay blank. The dashboard page is public. The viewing key is required to decrypt readings.
- OFFLINE means check J7, the 3.3 V supply and R5. No badge means a responding reader with no recent UID.
