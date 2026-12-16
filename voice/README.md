# Optional offline voice build (DFR1221)

The normal build has **no microphone runtime** and uses its existing partition layout. This optional build adds local Espressif ESP-SR command recognition for the DFR1221's onboard microphone. It is off on first boot and remains off until you enter Wi-Fi setup, open **Time on each face**, check **Offline voice / Ses**, and save. Previously saved voice preferences are honored only by voice-capable firmware.

With the engine ready, say **Gemini**, **Claude**, **Open A I**, or **Server health** to focus the corresponding enabled face for about 20 seconds. Short tested aliases include “Gem in eye,” “Clawed,” and “Open eye”; pronunciation and room acoustics affect recognition. A selected disabled provider never becomes visible. Voice pauses while the screen is locked, a touch gesture is in progress, or setup is open. The normal swipe/tap controls continue to work. The recognition pipeline runs on the device: audio is processed in RAM, not recorded, uploaded, or sent to any inference API.

Voice starts only after a stable dial is rendering. It checks available internal memory and PSRAM, requires a valid model partition, and uses a boot guard. After an initialization failure, low-memory refusal, timeout, or interrupted startup, an explicit portal opt-in is needed to retry. Avoid turning it back on repeatedly after a failure without identifying the cause.

## Before installing

- Use only a confirmed **DFRobot DFR1221 (ESP32-S3, 16 MB flash, 8 MB OPI PSRAM)**.
- Changing partition layouts can invalidate data, including existing settings or file systems. **Make and verify a private backup of the existing device/firmware and plan how to restore it before writing.** A raw flash backup can contain live Wi-Fi/relay secrets; do not share or commit it and protect it appropriately. Do not use `erase-flash` as an installation shortcut. This procedure makes no guarantee that stored data is preserved.
- The optional layout allows **3.5 MiB (3,670,016 bytes) for each app slot** and a separate ESP-SR model slot. Never add this CSV to a normal-build sketch directory.

## Build in a separate working directory

Install the same dependencies and run `tools/generate_panel_init.py` as in the [hardware build](../README.md#2a-build-for-dfr1221). That command produces the locally generated panel header that the sketch needs; do not distribute the header or vendor archive. Use Espressif Arduino core **3.3.12** and the ESP_SR bundled with that core. From the repository root:

```sh
VOICE_WORK="$(mktemp -d)"
cp -R MayloQuotaDial "$VOICE_WORK/MayloQuotaDial"
cp voice/partitions.csv "$VOICE_WORK/MayloQuotaDial/partitions.csv"
arduino-cli compile \
  --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=esp_sr_16,PSRAM=opi,CDCOnBoot=cdc' \
  --build-property 'upload.maximum_size=3670016' \
  --build-property 'compiler.cpp.extra_flags=-DMAYLO_ENABLE_VOICE=1' \
  --build-path "$VOICE_WORK/build" "$VOICE_WORK/MayloQuotaDial"
```

Espressif's build hook places `srmodels.bin` from its official ESP32-S3 dependency into this **local** build directory. An optional build must produce that file as well as the app and its matching partition table. This repository does not contain the speech model, metadata, or any firmware binaries. Do not substitute a randomly sourced model or flash it using the normal layout.

## Verify layouts and flash carefully

Check the locally produced files, the [custom partition layout](partitions.csv), the flash size, and the confirmed physical USB port. For an initial change to this layout, use a flash procedure that applies a matching bootloader/partition description and picks the intended app slot. Compare against the build's generated `flash_args`. Espressif's ESP_SR upload configuration adds the model explicitly; the base `flash_args` may not list it.

| Artifact from the same optional build | Offset |
| --- | --- |
| `MayloQuotaDial.ino.bootloader.bin` (if installing the matching bootloader) | `0x0` |
| `MayloQuotaDial.ino.partitions.bin` (custom table) | `0x8000` |
| `boot_app0.bin` (OTA selection initialization, changes boot metadata) | `0xE000` |
| `MayloQuotaDial.ino.bin` (first app slot) | `0x10000` |
| `srmodels.bin` (official build output) | `0xC10000` |

A routine app-only update is appropriate only when the expected partition layout, matching local model and active app slot are already verified. Do not assume the currently active slot is the first one. If you are not sure what is installed, stop and check before writing. See [Espressif's esptool basic commands](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html) and [ESP-SR model loading](https://docs.espressif.com/projects/esp-sr/en/latest/esp32s3/flash_model/README.html).

Recognition events were observed on a physical DFR1221 using the tuned voice engine. This verifies the device and feature path, not recognition accuracy for every voice or environment.
