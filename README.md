# Maylo Quota Dial

**Know how much AI capacity you have left, at a glance.**

A free, open-source, read-only dashboard for Gemini, Claude, OpenAI and optional server health. Make an ESP32 your personal AI quota display, or use a password-protected dashboard on your local network.

[Try the interactive demo](https://ugurozer84.github.io/maylo-quota-dial/) · [Türkçe](docs/README.tr.md) · [JSON feed specification](docs/protocol.md) · [Offline voice](voice/README.md)

![Simulated round-display preview rendered from the project](docs/faces.png)

*Project-rendered mock preview, not a photograph of connected hardware.*

### Try it without a device

Open the [interactive browser demo](https://ugurozer84.github.io/maylo-quota-dial/) or open `docs/index.html` from a local clone. Switch between provider views, explore sample quota windows and simulate unavailable data. Everything is synthetic and runs entirely in the browser: **no login, account, API key, backend requests or paid model calls**.

### What it offers

- At-a-glance provider quotas, reset countdowns and optional server health.
- Native round touch UI, saved Wi-Fi profiles and animations on DFRobot DFR1221.
- Portable ESP32 browser dashboard without a screen.
- Provider-neutral JSON, read-only LAN relay, optional on-device voice.
- MIT-licensed source. Real quotas require a separate authorized exporter; this project does not retrieve provider entitlements or bypass limits.

## Pick a board profile

- **DFRobot DFR1221, ESP32-S3:** native 360×360 touch, animations and saved Wi-Fi picker. This sketch matches this board's panel and touch wiring. Optional DFR1221 offline voice is a separate build. Not for other round displays just because their dimensions match.
- **Generic Wi-Fi-capable ESP32, no screen needed:** the [portable sketch](examples/MayloQuotaPortable/MayloQuotaPortable.ino) serves a password-protected LAN browser dashboard. Select your actual Arduino ESP32 board. No PSRAM or board-specific display driver is required in this mode.
- **Classic ESP32 + external SPI ILI9341:** the same portable sketch can also draw locally using an explicit example wiring profile. Compile-tested, not hardware-tested on an external LCD. Other screens require a driver and a known-good pin map. This is not a universal binary; ESP8266 is not supported here.

## 1. Start on a trusted LAN

On the relay computer (Python 3.10+), run:

```sh
python3 relay/setup_local.py --init
python3 relay/quota_relay.py --demo
```

The setup tool generates a dedicated relay token, keeps it in a mode-0600 file, and asks for a private bind IP and a device allowlist. Prefer a fixed DHCP lease and a /32 allowlist. Once ready, stop the demo and run the relay without `--demo`. Write normalized provider/health data to its configured private readings file using a separate authorized exporter. Missing or stale data remains unknown. See [the JSON contract](docs/protocol.md) and [synthetic sample](relay/readings.example.json).

The included relay is HTTP on a trusted private LAN. Do not expose its port or the portable browser to the internet or an untrusted Wi-Fi network. No release assets contain saved network names, credentials, binaries, display-vendor firmware, or speech-model assets.

For an **optional DFR1221 remote relay**, put your authenticated feed behind an HTTPS gateway you control. Copy [the example](MayloQuotaDial/LocalRemote.example.h) to the Git-ignored `MayloQuotaDial/LocalRemote.h`; set your own full HTTPS feed URL, separate relay token and PEM trust anchor, then enable it. The default build has no remote destination. The device validates the TLS certificate and hostname and never follows redirects. Do not put upstream provider credentials in the sketch. Anyone with access to a compiled custom binary may be able to recover its relay token; do not redistribute that binary.

## 2A. Build for DFR1221

Download the official DFR1221 demo archive from [DFRobot's device documentation](https://wiki.dfrobot.com/dfr1221/docs/22516) and generate the panel initialization locally:

```sh
python3 tools/generate_panel_init.py /path/to/dfrobot-demo.rar
arduino-cli core install esp32:esp32@3.3.12
arduino-cli lib install 'GFX Library for Arduino@1.6.8' 'ArduinoJson@7.4.3'
arduino-cli compile --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,CDCOnBoot=cdc' MayloQuotaDial
```

Use a confirmed USB port and the matching board profile in Arduino IDE to upload. These are source files, not pre-flashed binaries. On first boot, hold 10 seconds to open the temporary password-protected setup Wi-Fi; join it and open `http://192.168.4.1`. Enter your trusted WPA2/WPA3 2.4 GHz Wi-Fi and local relay details. You can also provision with `python3 relay/setup_local.py --provision PORT`. Use a fresh or explicitly backed-up board; preserve its original partition layout when upgrading an existing customized device.

- Swipe down → **Wi-Fi** lists up to five saved networks. Tap a network to attempt it without entering setup; unavailable profiles fall back automatically. **Search** lists nearby networks; use the touch keyboard to join and save a backup profile without a second device. Use **Phone setup** to set the trusted primary network and relay details. The temporary portal retains an independently generated per-device password; read it on the display and do not share it. Only the protected primary network can send the LAN relay token.
- Swipe left/right between enabled pages; hold 3 seconds to pause or resume auto-rotation. Locked manual navigation remains available. The screen idles after ten minutes and wakes on touch.
- Enable optional health in the portal. The page follows the enabled provider faces and precedes the AI-only overview, which is shown when at least two providers are enabled. Tap the health face to slide open its details. Refresh is read-only; management tiles are illustrative only. **Refresh Stats** is also available from quick settings, with connection diagnostics.
- [Offline voice](voice/README.md) needs the separate DFR1221 speech build and explicit opt-in. No audio uploads or inference charges.

## 2B. Build for generic ESP32

```sh
arduino-cli lib install 'ArduinoJson@7.4.3'
arduino-cli compile --fqbn esp32:esp32:esp32 examples/MayloQuotaPortable
```

Select your actual board when compiling/uploading. Once flashed, provision through its confirmed serial port:

```sh
python3 relay/setup_local.py --portable PORT
```

On Windows, use a verified `COMn` port and install pyserial (`py -m pip install pyserial`). The helper prompts for the Wi-Fi password and an independent browser password without echoing them. Open the IP address the device prints on serial (`status`, 115200 baud) on the same LAN. Browser user: `maylo`. This profile uses one saved Wi-Fi network and shows the two feed windows per provider. It does not provide the DFR1221's touch, five-profile picker, speech, or animated round interface.

For the external ILI9341 example also install Arduino_GFX 1.6.8 and pass `--build-property 'compiler.cpp.extra_flags=-DMAYLO_SPI_LCD=1'`. Example ESP32 wiring: DC=27, CS=5, SCK=18, MOSI=23, RESET=26; common GND and the documented 3.3 V logic and power for your breakout. MISO is not used. Review supply and boot-strap constraints on your own board before wiring.

## Validation and licensing

The release keeps DFR1221 native hardware support separate from portable targets. Desktop tests: `bash tools/test_ui.sh` and `python3 -m unittest discover -s relay -v`. Live provider entitlements and third-party server tools are outside this project. Repository code is MIT; see [third-party notices](THIRD_PARTY_NOTICES.md).
