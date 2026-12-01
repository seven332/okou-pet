# Okou Pet

A local desktop virtual pet for the Waveshare ESP32-S3-Touch-AMOLED-1.75C.

- Tap the avatar or use the care menu to feed, play, use the toilet, and sleep. Tap the sleeping screen or say “叫醒” to wake.
- Hunger and toilet need rise with real elapsed time, including during sleep. Energy recovers gradually while asleep. Okou wakes after eight hours or when toilet need becomes urgent.
- A saved UTC checkpoint lets the app settle elapsed time after a restart once the system clock is available. With no trustworthy clock, the app initially shows the saved state. A care action taken before synchronization starts a new baseline using known uptime.
- The status page shows hunger, happiness, toilet need, and energy. When a need emoji is visible, petting and any recognized voice command only shake the emoji for 420 ms. Use the touchscreen care menu to address the need.
- Pick one of four 20-second games in Together or Solo mode. Catch stars, remember the covered cookie, match Okou's expression, or clap on the third beat. Solo shows Okou play the same game automatically. The Catch Stars player high score and care values are saved in a dedicated NVS namespace.
- Use Chinese button labels such as “状态”, “照顾”, “喂食”, and “返回” as offline voice commands. Voice can select either game mode and return home from the result. During a round, microphone capture pauses and the touchscreen handles play and exit. Recognition and matched commands stay on the device.
- A chosen expression persists through care actions. Say “随机” to return to automatic expressions.
- Avatar clips play forward and backward at their stored cadence. For a three-frame clip the sequence is A, B, C, B, A, B. Each turning frame is presented once.

## Build

Use ESP-IDF v5.5.4 and set the ESP32-S3 target. The app uses the existing 32 MiB EspHub layout and 5.5 MiB application slot.

    python3 tools/pack_voice_model.py main/voice_model.bin
    IDF_TARGET=esp32s3 idf.py -B build-pet app

The app can reuse the compatible avatar pack already installed in the device's LittleFS data partition. It shows bundled emoji faces on a fresh device. To build an installer for an avatar pack you have permission to use, place the pack at main/avatar.pack and build with -DAVATAR_STAGE_ASSETS=ON. Build the pet app with the same file present so both builds verify the same pack. The installer checks every frame before writing the avatar pack to LittleFS. It preserves other files on a compatible filesystem and initializes the partition when empty.

## Verification

    c++ -std=c++17 -Wall -Wextra -Werror -Imain main/pet.cpp tests/pet_test.cpp -o /tmp/okou-pet-test
    /tmp/okou-pet-test
    python3 tools/sample_pack.py /tmp/okou-pet-sample.pack
    c++ -std=c++17 -Wall -Wextra -Werror -Itests/host -Imain main/pet.cpp main/avatar_clip.cpp tests/avatar_clip_test.cpp -lz -o /tmp/okou-pet-avatar-test
    /tmp/okou-pet-avatar-test /tmp/okou-pet-sample.pack

The decoder test uses the host zlib library. CI checks the partition fit of both images and publishes the main application artifact. The asset installer built from the test fixture is for build validation. Real-board acceptance covers touch alignment, display and audio timing, and wake behavior.

## Art and libraries

Bundled emoji graphics come from [Twemoji v14.0.2](https://github.com/twitter/twemoji/tree/v14.0.2). Copyright Twitter, Inc. and other contributors. Graphics are provided under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The firmware draws them at the size each scene needs.

Rendering uses LovyanGFX's bundled efont Chinese font. The original avatar pack is supplied separately. EspHub and ESP-SR retain their upstream terms. Touch report handling and coordinate orientation follow the [Waveshare board example](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C/blob/main/examples/arduino/examples/05_LVGL_Widgets/13_LVGL_Widgets.ino).
