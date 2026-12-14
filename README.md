# Maylo Quota Dial

A compact desk dashboard for the **DFRobot DFR1221** 1.85-inch round ESP32-S3 touch display. It shows Gemini, Claude, and OpenAI/Codex quota windows, plus a combined at-a-glance overview. The firmware rotates automatically; tap to advance, double-tap to hold or resume. A dual-framebuffer pipeline overlaps rendering and display transfer, measured at approximately 29–30 FPS during animations on tested DFR1221 hardware.

![The four 360×360 quota faces, all using illustrative demo values](docs/faces.png)

[Watch the mock-data animation](docs/rotation.gif) · [Türkçe kurulum](docs/README.tr.md)

Demo mode works offline. Live mode reads an optional private LAN relay, which publishes only quota percentages, window labels and reset countdowns. Missing provider data stays blank rather than defaulting to zero. Providers report different limits; for example, an OpenAI Codex subscription limit is not OpenAI API spend. Do not use this as a billing meter.

## Hardware build

Target: **DFR1221** with a 360×360 ST77916 QSPI panel, capacitive touch, 16 MB flash and 8 MB OPI PSRAM. Similar-looking boards can have different panel initialization and may go black if flashed with the wrong firmware.

1. Install Arduino CLI, Python 3 and libarchive `bsdtar` (on macOS the system tar also works).
2. From [DFRobot’s official hardware example](https://wiki.dfrobot.com/dfr1221/docs/22516), download **ST77916_LVGL_DEMO**. Build the required header locally; the download is checksum-pinned, and neither the archive nor its vendor code is distributed here.

   ```sh
   python3 tools/generate_panel_init.py /path/to/DFRobot-demo.rar
   ```

3. Install the tested dependencies and compile:

   ```sh
   arduino-cli core install esp32:esp32@3.3.12 \
     --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
   arduino-cli lib install 'GFX Library for Arduino@1.6.8' 'ArduinoJson@7.4.3'
   arduino-cli compile \
     --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc' \
     MayloQuotaDial
   ```

Upload only to a confirmed DFR1221 using the same board options. Do not flash preview files or another board. The build step above does not access USB.

## Live data (optional)

The display and relay can run without any remote model calls. The relay uses already authorized local tools for supported usage queries. Make sure those tools are on your shell's PATH.

1. On the relay host, initialize an isolated config with `python3 relay/setup_local.py --init`. It generates a random local access token in a private file. The example config is documentation only.
2. Run `python3 relay/quota_relay.py --check` to see which providers are available, then run `python3 relay/quota_relay.py` to start the relay.
3. Once the firmware is loaded, connect the confirmed DFR1221 via USB on macOS. Run `python3 relay/setup_local.py --provision CONFIRMED_USB_PORT`. It checks the device response and prompts for Wi-Fi without echoing passwords. To add a fallback 2.4 GHz network after primary setup, run the same tool with `--backup CONFIRMED_USB_PORT`.
4. Use only on a trusted private LAN, ideally allowing only the display’s reserved IP. The LAN HTTP link is not encrypted; do not expose it outside your LAN.

Optional environment setting: `MAYLO_OPENCLAW_AGENT` can select an installed local agent; otherwise the normal default agent is used. The relay reads Codex from OpenClaw and Claude from CodexBar. The Gemini face reads only the Google AI Ultra pilot monthly allowance returned by OpenClaw. The Gemini Apps and Antigravity meters are distinct and are not substituted. Provider sessions can expire or omit usage; missing values stay unavailable.

## Development

Run `python3 relay/test_relay.py` for the relay’s feed and authorization tests. Run `tools/render_preview.sh` to regenerate every visual from the same renderer used by the firmware. The preview inputs are fixed, fictional demo values. It never opens a network connection or accesses a configured account.

Original project code and documentation are under the [MIT License](LICENSE). Separately obtained dependencies are not covered by that grant; see [third-party notices](THIRD_PARTY_NOTICES.md). This is an independent project, not affiliated with DFRobot or the featured AI providers.
