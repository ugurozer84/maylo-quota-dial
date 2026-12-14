# Maylo Quota Dial

A compact desk dashboard for the **DFRobot DFR1221** 1.85-inch round ESP32-S3 touch display. It shows Gemini, Claude, and OpenAI/Codex quota windows, plus a combined at-a-glance overview. The firmware rotates among the providers you choose. A dual-framebuffer pipeline overlaps drawing and display transfers.

![The four 360×360 quota faces, all using illustrative demo values](docs/faces.png)

[Watch the mock-data animation](docs/rotation.gif) · [Provider selection preview](docs/provider-selection.png) · [Türkçe kurulum](docs/README.tr.md)

Demo mode works offline. Live mode reads an optional private LAN relay, which publishes only quota percentages, window labels and reset countdowns. Missing provider data stays blank rather than defaulting to zero. Providers report different limits; for example, an OpenAI Codex subscription limit is not OpenAI API spend. Do not use this as a billing meter.

## Touch controls

| Gesture | Behavior |
| --- | --- |
| Quick tap or swipe left | Next enabled face |
| Swipe right | Previous enabled face |
| Hold for about 3 seconds, then release | Pause or resume automatic rotation; manual navigation remains available |
| Hold continuously for 10 seconds | Open Wi-Fi setup |
| Hold for about 3 seconds while setup is open | Close setup without saving |

After **10 minutes without touch**, only the backlight turns off. The next tap wakes the screen without changing faces. The local connection and quota polling continue while the backlight is off. When automatic rotation is locked, tapping or swiping still changes faces and the lock remains active.

The dial refreshes readings from the local relay every 30 seconds when connected. Upstream provider sampling is cached separately; displaying the same reading does not consume model quota. Enable any combination of Gemini, Claude, and OpenAI in setup. With one provider, it stays on that face; with two or more, the overview joins the rotation. Each face's wait can be set independently to 3–60 seconds, defaulting to 5 / 5 / 5 / 8 seconds in Gemini / Claude / OpenAI / Overview order. Hidden faces keep their saved timings.

## Wi-Fi setup on the dial

1. Hold the display for 10 seconds. It shows a temporary Wi-Fi name, WPA2 password and local address.
2. Join the displayed network from your phone or computer, then open the address shown on the dial in your browser.
3. Enter a 2.4 GHz Wi-Fi network and optional backup, the local relay address/token (if needed), provider selection, and timings. Blank fields keep existing Wi-Fi or relay settings; when replacing a Wi-Fi network, supply its password or explicitly mark it open.
4. Save and reconnect the phone to its usual network. The portal closes automatically after five minutes; cancel or holding the display for three seconds also closes it.

![Mock of the on-device setup portal; no actual device data](docs/setup-preview.svg)

**Verification:** The prior autosleep build booted on DFR1221 hardware, connected to Wi-Fi, and received live quota data. Tap/swipe navigation was verified on-device. Host tests cover portal security/save/cancel, the 10-minute idle boundary and wake state, and the default and optional-label splash. Waiting a full 10 minutes and then waking a physical unit, seeing the new splash on the panel, and joining the setup AP from a phone to save settings have not yet been verified end-to-end. The setup image above is a mock.

The temporary AP is separate from your home network. It takes only Wi-Fi settings and a private local relay token, never a provider password or API key. Provider links open official sites on an internet-connected device.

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

## Optional local boot label

The splash displays the project name by default and no personal label. To add a short local label, create `MayloQuotaDial/LocalBrand.h` with a definition like this, then rebuild:

```cpp
#define MAYLO_BOOT_LABEL "YOUR LABEL"
```

Keep it short and use plain ASCII for the small display. The file is ignored by Git. Do not commit your personal label; omit the file or set an empty label to remove it.

## Live data (optional)

The display and relay can run without any remote model calls. The relay uses already authorized local tools for supported usage queries. Make sure those tools are on your shell's PATH.

1. On the relay host, initialize an isolated config with `python3 relay/setup_local.py --init`. It generates a random local access token in a private file. The example config is documentation only.
2. Run `python3 relay/quota_relay.py --check` to see which providers are available, then run `python3 relay/quota_relay.py` to start the relay.
3. Use [Wi-Fi setup on the dial](#wi-fi-setup-on-the-dial). For USB fallback on macOS, run `python3 relay/setup_local.py --provision CONFIRMED_USB_PORT`; use `--backup` separately for a fallback network. The tool confirms it is talking to a DFR1221 and does not echo passwords.
4. Use only on a trusted private LAN, ideally allowing only the display’s reserved IP. The LAN HTTP link is not encrypted; do not expose it outside your LAN.

Optional environment setting: `MAYLO_OPENCLAW_AGENT` can select an installed local agent; otherwise the normal default agent is used. The relay reads Codex from OpenClaw and Claude from CodexBar. The Gemini face renders one ring/bar for the [Google AI Ultra pilot monthly allowance](https://docs.openclaw.ai/providers/google-ai-ultra-plan#check-your-allowance) returned by OpenClaw. The installed OpenClaw needs the Google monthly usage hook; the official [2026.12.12-beta.3 release](https://github.com/openclaw/openclaw/releases/tag/v2026.12.12-beta.3) includes it. The relay first reads standard OpenClaw status. If that omits Google, its optional `google_usage_command` local config entry can name an installed read-only adapter (empty by default). Use an argv array with an absolute executable path; the relay does not pass it through a shell. The adapter should query the official source with its own authorized local session and print only JSON of the form `{"present":true,"available":true,"remainingPercent":40,"resetAt":"2030-01-01T08:00:00Z"}` (illustrative values). Do not put OAuth tokens in an argument or print them. No machine-specific helper or data is bundled. The Gemini Apps and Antigravity meters are distinct and are not substituted. Provider sessions can expire or omit usage; missing values stay unavailable.

## Optional offline voice

The normal build does not run a microphone engine. The [separate DFR1221 voice build](voice/README.md) adds local spoken provider selection and starts with the option off. Enable **Offline voice / Ses** under **Time on each face** in the setup portal to try it. A recognized provider name focuses that enabled face for about 20 seconds. Recognition runs on the device without recording or uploading audio, and without paid model calls. The optional firmware uses a different partition layout; follow its backup and build instructions before writing to a device.

## Development

Run `python3 relay/test_relay.py` for feed and authorization tests, and `tools/test_ui.sh` for host-side gesture, idle power, boot splash, selection and setup portal tests. Run `tools/render_preview.sh` to regenerate the face images and animation from the firmware renderer. The preview inputs are fixed, fictional demo values. It never opens a network connection or accesses a configured account.

Original project code and documentation are under the [MIT License](LICENSE). Separately obtained dependencies are not covered by that grant; see [third-party notices](THIRD_PARTY_NOTICES.md). This is an independent project, not affiliated with DFRobot or the featured AI providers.
