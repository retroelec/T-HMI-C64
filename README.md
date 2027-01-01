# C64 Emulator for Embedded & Desktop (ESP32, Raspberry Pi, SDL)

A flexible Commodore 64 emulator optimized for ESP32 and Raspberry Pi (LED matrix wall), with Android BLE, web, USB and local keyboards.

A C64 emulator originally developed for the  [Lilygo T-HMI](https://lilygo.cc/products/t-hmi?srsltid=AfmBOorPecASXq7SyOqsX45fdQunicyf2Bg8MDc_GLFPwDzk0vfWwCg7) development board, featuring an ESP32-S3 chip, a 2.8-inch touch LCD, and an SD card slot.
The emulator was later expanded to support the
[Lilygo T-Display S3 AMOLED](https://lilygo.cc/products/t-display-s3-amoled?srsltid=AfmBOoq3R6k7Wx7UcW6C1HozzFvwgN2AkHtXgrbJKdD2U9mv75vTSvJI), the [ESP32-S3-LCD-2.8 from Waveshare](https://www.waveshare.com/product/esp32-s3-touch-lcd-2.8.htm)
and the [ESP32 CYD board](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display).
The [M5Stack Tab5](https://docs.m5stack.com/en/core/Tab5) with an ESP32-P4 and the
[M5Stack CoreS3 SE](https://docs.m5stack.com/en/core/M5CoreS3%20SE) are supported as well.
The emulator is also running on an ESP32-S3 with a 64x64 or a 128x64 LED matrix panel.

Keyboard input is implemented via a custom Android app and/or via a web interface.
The Android app communicates with the emulator via Bluetooth Low Energy (BLE).
A combined mode allows using both the Android app and the web interface simultaneously for keyboard input.  
Further a "joystick-only" operation is possible for most games.

[![C64 Emulator on development board Lilygo T-HMI](doc/donkey_kong.png)](https://youtu.be/OmPJlIjszpE)

The code should also be portable to other ESP32-S3 boards (and even other platforms).

The emulator is also available as a Linux, Mac and Windows application using SDL for graphics, input, and sound.
In addition, there is a Linux terminal version using the notcurses library for graphics and input, as well as a lightweight text-mode version that renders the C64 screen directly using ANSI escape codes.

The emulator also runs on a Raspberry Pi 3B+ with a display consisting of 15 64x64 LED matrix panels. This enables a resolution of 320x192 pixels.
The size of the arranged LED matrix panels is therefore 128cm x 76.8cm.
See [here](LEDMatrixWall.md) for details on the construction of the LED matrix wall and the Raspberry Pi setup.

[![C64 Emulator on a Raspberry Pi controlling an LED matrix wall](doc/westbank.png)](https://youtu.be/iq0egGeS0xY)

![Build Status](https://github.com/retroelec/T-HMI-C64/actions/workflows/build.yml/badge.svg)

Contact: retroelec42@gmail.com

## Development Note

The core of this emulator was written from scratch without AI assistance.
Newer features, optimizations and bug fixes were developed with the help of AI
coding tools; all changes are reviewed and tested manually.

## Hardware

<details>
<summary>Click to expand details</summary>

### ESP32-S3

The ESP32-S3 is dual core containing a protocol CPU (core 0) and an application CPU (core 1).
The two cores are identical in practice and share the same memory.
The tasks responsible for handling wireless networking (Wi-Fi or Bluetooth) are pinned to core 0 by default
(see [Espressif - Task Priorities](https://docs.espressif.com/projects/esp-idf/en/v5.0/esp32s3/api-guides/performance/speed.html)).

For this project core 0 is used to copy the graphic bitmap to LCD.
Emulation of the CPU and the custom chips (VIC, SID and CIAs) are done on core 1.

### Joystick

I use an "Arduino joystick shield".
The joystick is optional (as there exists also a virtual joystick on the Android device) but recommended.
It has an analog 2-axis thumb joystick and several buttons.
As there are several games which use the space bar as a second fire button, another button of the Arduino joystick
can be used to simulate the pressing of the space bar.

### Battery

You can also operate your board with a battery. The T-HMI and Waveshare development boards allow you to switch on the board by pressing
the On/Off switch (next to the SD card slot). Alternatively, the Android app allows the board to be switched off by pressing the Off switch
in the top right-hand corner.

"Off" behaves differently depending on the board: the T-HMI and the Waveshare board release their power latch (a real hard-off, only the
hard/Boot button powers them on again), whereas the T-Display S3 has no power latch and goes into deep sleep instead. It wakes up again
through the wakeup pin configured in Config.h (WAKEUP_PIN).

### Lilygo T-HMI

This board uses a 2.8-inch LCD with a resolution of 240x320 pixel.
The display can be rotated to support the resolution of a C64 (320x200).

<img src="doc/joystick.png" alt="joystick" width="800"/>

Joystick connections:

- connect T-HMI IO16 to Arduino joystick Y pin (yellow cable)
- connect T-HMI IO15 to Arduino joystick X pin (white cable)
- connect T-HMI VDD to Arduino joystick V pin (red cable)
- connect T-HMI GND to Arduino joystick G pin (black cable)
- connect T-HMI IO18 to Arduino joystick D pin (for D button, yellow cable)
- optional: connect T-HMI IO17 to Arduino joystick B pin to simulate pressing the space bar (for B button, white cable)

Switch voltage to 3.3V on the Arduino joystick module.

### T-Display S3 AMOLED

The board has no SD card but you can send a program from your Android device to the emulator (see below).

<img src="doc/tdisps3amoled.jpg" alt="T-Display S3 AMOLED" width="800"/>

### Waveshare ESP32-S3-LCD-2.8

This board has audio output.

<img src="doc/Waveshare.jpg" alt="ESP32-S3-LCD-2.8" width="800"/>

Joystick connections:

- connect Waveshare IO18 to Arduino joystick Y pin (violet cable)
- connect Waveshare IO15 to Arduino joystick X pin (gray cable)
- connect Waveshare 3V3 to Arduino joystick V pin (red cable)
- connect Waveshare GND to Arduino joystick G pin (black cable)
- connect Waveshare IO11 to Arduino joystick D pin (for D button, orange cable)
- optional: connect Waveshare IO10 to Arduino joystick B pin to simulate pressing the space bar (for B button, brown cable)

Switch voltage to 3.3V on the Arduino joystick module.

#### Enclosure for the Waveshare Board

uliuc@gmx.net has created a gamepad for the Waveshare board.

<img src="doc/C64Gamepad.png" alt="gamepad" width="800"/>

The files for this are located in the directory named "enclosure".
If you have any questions about the gamepad, please contact Uli directly.

### CYD

The "Cheap Yellow Display" (CYD) board (ESP32-2432S028) runs with an ESP32 (unlike the boards above, which use an ESP32-S3).  
The board has too little RAM to activate Bluetooth or Wi-Fi. Therefore, the emulator can only be operated in "joystick-only" mode
(see "Joystick-only" operation below).
The CYD board only has three free GPIO pins, so there is no pin for a second fire button.  
Furthermore, the LCD and the SD card share the same SPI bus, so the drivers have to reconfigure the bus when they switch between
display and file access.  
The sound goes through the internal 8 bit DAC (GPIO26) and the small built-in speaker, which sets a hard limit on the quality.

<img src="doc/CYD.png" alt="CYD" width="800"/>

Joystick connections:

- connect CN1, IO27 to Arduino joystick Y pin (yellow cable)
- connect P3, IO35 to Arduino joystick X pin (yellow/white cable)
- connect CN1, 3V3 to Arduino joystick V pin (red cable)
- connect CN1, GND to Arduino joystick G pin (black cable)
- connect CN1, IO22 to Arduino joystick D pin (for D button, blue cable)

Switch voltage to 3.3V on the Arduino joystick module.

### M5Stack Tab5

The [M5Stack Tab5](https://docs.m5stack.com/en/core/Tab5) is the only ESP32-P4 board supported by the emulator.
It has a 5-inch 1280x720 display, an SD card slot and a USB-A host port.
The C64 screen is drawn three times larger (960x600) and centered, the rest of the display is filled with the border colour.
The board has enough headroom to run at the full C64 frame rate of 50 fps.

The board has neither a BLE keyboard nor free GPIO pins for an Arduino joystick, so both come from the USB-A port:
a USB HID keyboard, a USB gamepad or both at the same time through a USB hub.

The board needs Arduino core 4.0.0 and the M5Unified/M5GFX libraries, which is what the `:4.0.0` build image provides:

    make podcompile BOARD=M5TAB5 KEYBOARD=USBHID_KEYBOARD

This port was contributed by [tobozo](https://github.com/tobozo) and he keeps working on it.
I don't own a Tab5 myself, so it is tested by him rather than by me.

### M5Stack CoreS3 SE

The [M5Stack CoreS3 SE](https://docs.m5stack.com/en/core/M5CoreS3%20SE) has a 2-inch 320x240 display.
Keyboard input is done with the web keyboard. The BLE keyboard is not supported, as it leaves too little RAM for the web server.
The SD card slot is not used, programs are sent over Wi-Fi.

These M5Stack units can be plugged in as a joystick:

- [Unit Joystick2](https://docs.m5stack.com/en/unit/Unit-JoyStick2) on Port A or C
- [Unit Dual Button](https://docs.m5stack.com/en/unit/dual_button) on Port B (fire)

### ESP32-S3-WROOM with a 64x64 or a 128x64 LED matrix panel

The 64x64 variant has no sound output, the 128x64 variant uses an I2S sound output.
Which board values belong to which panel is listed in the build notes in the Installation chapter.

The following pins of a standard ESP32-S3-WROOM module are connected to the panel (the wiring is identical for both panel sizes):

| Wroom pin | HUB75 pin |
| :-------- | :-------- |
| 4         | R1        |
| 5         | B1        |
| 6         | R2        |
| 7         | B2        |
| 15        | CH_A      |
| 16        | CH_C      |
| 41        | CLK       |
| 39        | OE        |
| 17        | G1        |
| GND       | GND       |
| 18        | G2        |
| 8         | CH_E      |
| 3         | CH_B      |
| 46        | CH_D      |
| 40        | LAT       |
| GND       | GND       |

Because the resolution of the LED matrix display is too small, either only a section is displayed or it is "scaled".
The following modes are available:

- pixel area follows sprite (slow)
- pixel area follows sprite (fast)
- scale mode "merge x pixels"
- scale mode "extract each x. pixel"

The modes can be changed using the BLE keyboard, DIV screen, SPECIAL1 button (the button cycles through the four modes).
For the "pixel area follows sprite" modes the sprite to be followed can be determined using the BLE keyboard, DIV screen, SPECIAL2 button
(it cycles through the sprites 0 to 7 and shows the number briefly on the display).

<img src="doc/ledmatrix_miner_area.png" alt="ledmatrix_miner_area" width="800"/>
<img src="doc/ledmatrix_loderun_area.png" alt="ledmatrix_loderun_area" width="800"/>
<img src="doc/ledmatrix_frogger_scaled.png" alt="ledmatrix_frogger_scaled" width="800"/>

### BLE joystick (hardware)

The emulator supports two different joystick interfaces: a "hardware joystick" (Arduino joystick shield connected directly to the ESP32-S3)
and a "BLE joystick" (or "virtual keyboard joystick").  
In addition to the Android app's "virtual joystick," joystick actions can also be sent to the C64 emulator via BLE using a second ESP32* microcontroller.
You can use an Arduino joystick or a C64 joystick for this, for example.

#### Quickshot II joystick

The following image shows a QuickShot II joystick connected to a (very inexpensive) ESP32-C3 SuperMini development board
that can transmit joystick actions via BLE to the C64 emulator.

<img src="doc/quickshotII.png" alt="Quickshot II joystick" width="800"/>

The pins of the ESP32-C3 SuperMini are connected to the C64 joystick port as follows:

| Joystick Pin | GPIO Pin | cable color |
| :--- | :--- | :--- |
| 1 | GPIO0 | black |
| 2 | GPIO1 | violet |
| 3 | GPIO2 | grey |
| 4 | GPIO3 | white |
| 6 | GPIO4 | yellow |
| 7 | 3V3 | green |
| 8 | GND | blue |

<table>
  <tr>
    <td><img src="doc/joystickport_c64.png" alt="C64 joystick port" width="400"/></td>
    <td><img src="doc/esp32c3supermini.png" alt="ESP32-C3 SuperMini" width="400"/></td>
  </tr>
  <tr>
    <td colspan="2"><img src="doc/joystickmodule.png" alt="Joystick module" width="800"/></td>
  </tr>
</table>

The fire button is on GPIO4. The BOOT button of the ESP32-C3 SuperMini (GPIO9) switches the joystick port when it is held for
two seconds (see "BLE joystick" below).

</details>

## Installation

<details>
<summary>Click to expand details</summary>

### Files

- THMIC64KB/thmic64kb.apk : Android APK file to be uploaded to your Android smartphone
- arduino/C64Emu/C64Emu.ino : Arduino .ino file of the C64 emulator
- arduino/BLEJoystick/BLEJoystick.ino : Arduino .ino file of the BLE joystick
- src/* : C64 emulator source code
- THMIC64KB/app/src/ : source code of Android app
- tests/ : host side unit tests, see [tests/README.md](tests/README.md)
- doc/REST-API.md : reference of the REST API and the debugger endpoints
- scripts/ : flash.sh and flash.bat contained in the binary zip files
- Makefile : used to install development environment and to compile + upload code
- enclosure/* : stl and scad files for the gamepad by uliuc@gmx.net

### C64 ROMs (required)

The ROMs of the C64 are still copyrighted and are not part of this project. The
emulator reads them as binary files from the directory `roms` at startup (see
[roms/README.md](roms/README.md)):

| file          | size  | contents                                          |
| ------------- | ----- | ------------------------------------------------- |
| `kernal.bin`  | 8192  | KERNAL, e.g. `kernal-901227-03.bin`               |
| `basic.bin`   | 8192  | BASIC V2, e.g. `basic-901226-01.bin`              |
| `chargen.bin` | 4096  | character generator, e.g. `chargen-901225-01.bin` |
| `1541.bin`    | 16384 | optional: 1541 drive ROM, `$c000`-`$ffff`         |

On the boards with an SD card that is `/roms` in the root of the card, on
Linux, macOS and Windows it is the subdirectory `roms` next to the executable
(the same place as the program directory `c64prgs`). The files are raw images
without a header. An existing VICE installation has them in `.../vice/C64/`
and `.../vice/DRIVES/dos1541`, under the names in the right column of the
table, so they only have to be renamed.

If a file is missing, the emulator uses a free replacement instead: the
[MEGA65 open-roms](src/roms/open/README.md), which are compiled into the binary.
That is enough to boot the C64 and to run machine code programs, but its BASIC
is incomplete and it cannot talk to a drive:

- `PRINT 2+2` or other BASIC expressions answer with `?NOT IMPLEMENTED ERROR`
- `LOAD"name",8` answers with `?DEVICE NOT PRESENT ERROR` (the emulator's own
  LOAD command, the REST API and the Wi-Fi upload still work)
- programs that upload code into the drive (fast loaders, copy protection) stop
  with `74,DRIVE NOT READY` as long as `1541.bin` is missing - on the CYD that
  ROM has to be compiled in, it never fits into its memory

The T-Display S3, the CoreS3 SE and the two LED matrix boards have no file system, and the CYD
has too little RAM for the ROM files. On these boards the files have to
be in `roms/` when the firmware is built: `make compile` runs
`scripts/embed_roms.py`, which compiles them into the firmware (a generated
header, not tracked in git), where they cost neither RAM nor heap. Embedding
works on the other boards as well, and files on an SD card still take
precedence there over the ones compiled in. The binaries from the releases and
from CI do not contain the ROMs.

The emulator logs for every ROM where it came from, e.g.
`roms: kernal.bin <- roms/kernal.bin (8192 bytes)`,
`roms: basic.bin <- build (compiled in, 8192 bytes)` or
`roms: basic.bin <- open-roms (not found)`.

### Install environment (optional)

- Download arduino-cli for your platform (e.g. https://downloads.arduino.cc/arduino-cli/arduino-cli_latest_Linux_64bit.tar.gz for linux),
  unpack the binary and place it in a directory included in the search path of executables (e.g. /usr/local/bin on linux).
- You may have to install python3 and python3-serial if not already installed. On my linux system I had to install python3-serial:  
  sudo apt install python3-serial
- You may have to install GNU make if not already installed.
- You may have to adapt the file Makefile and change the name of the serial port (adapt variable PORT).
- On a linux system you may have to add the group dialout to your user to be able to upload code as a normal user:  
  sudo usermod -a -G dialout your-username  
  (you have to logout and login again to get the group get active) *and* you may have to change the access rights:  
  sudo chmod 666 /dev/ttyACM0
- You must install the required Arduino core and libraries using the following command in the directory T-HMI-C64
  (however please be aware that you could overwrite an already installed specific Arduino core, see also next chapter):  
  make install

### Compile code (optional)

You first have to install the environment (see previous chapter).
You then adapt the Makefile and choose

- the board you want the code to be compiled for (adapt variable BOARD)
- the keyboard type: BLE_KEYBOARD, WEB_KEYBOARD or BLEWEB_KEYBOARD (adapt variable KEYBOARD); the CYD, the CoreS3 SE and the Tab5 need a
  different value, see "Build notes for individual boards" below

Every Wi-Fi build (all ESP32-S3 boards, independent of the selected keyboard type) requires AsyncTCP, ESPAsyncWebServer and
ESPAsyncDNSServer for the Wi-Fi provisioning, the captive portal and the Wi-Fi upload. The web keyboard additionally uses ArduinoJson.
These libraries need to be installed from their respective GitHub pages, as the versions available
in the standard Arduino Library Manager are outdated and incompatible with the current source code of this project.

If you installed the required Arduino core and libraries on your system (see also previous chapter),
you can compile the code using the following command:  
make  
(you may need to use ‘make clean’ beforehand if classes have been renamed or only the Makefile has been changed)

You may have installed already a specific Arduino core for other projects (e.g. Arduino core 2.0.x) and you don't want to change this setup.
For this situation you can use a prepared docker image to compile the code:

- install podman
- get prepared docker image: podman pull docker.io/retroelec42/arduinocli-thmic64:3.3.10
  (the CYD needs 3.2.0, the CoreS3 SE and the Tab5 need 4.0.0, see the build notes for individual boards below)
- compile using docker image: make podcompile

### Overview of the make targets

| Target | Description |
| :--- | :--- |
| `make` / `make compile` | compile for the selected BOARD and KEYBOARD |
| `make compileAll` | compile T_HMI, T_DISPLAY_S3 and WAVESHARE with BLE_KEYBOARD and WEB_KEYBOARD, the CYD (NO_KEYBOARD) and both LED matrix boards |
| `make upload` | flash the compiled binary |
| `make uploadOTA` | flash over the air (requires Wi-Fi) |
| `make podcompile` | compile inside the prepared podman image |
| `make compileBLEJoystick` / `make uploadBLEJoystick` | build / flash the BLE joystick (BOARD := ESP32_C3) |
| `make monitor` | open the serial monitor (minicom, 115200 baud) |
| `make test` | run the host side unit tests, see [tests/README.md](tests/README.md) |
| `make webkb` | write `src/keyboard/htmlcode.h` from `src/keyboard/HTMLCSSKB.html` (needed after changing the web keyboard) |
| `make format` | format the sources with clang-format |
| `make c64linux` / `make c64mac` / `make c64win.exe` | desktop builds (see below) |
| `make c64ncterm` / `make c64textterm` | Linux terminal builds (see below) |
| `make c64rpiled` | Raspberry Pi LED matrix wall build, see [LEDMatrixWall.md](LEDMatrixWall.md) |
| `make clean` / `make cleanlinux` | remove the build output |

### Build notes for individual boards

`make install` installs Arduino core 3.3.10 and the libraries mentioned above (including the HUB75 and Adafruit libraries for the
two LED matrix panels). The following boards need a different core, image or BOARD value:

| Board | KEYBOARD | Build |
| :--- | :--- | :--- |
| CYD | `NO_KEYBOARD` (the Makefile enforces this) | Arduino core 3.3.10 has performance issues on the ESP32, so the CYD is built with the prepared 3.2.0 image: `make podcompile BOARD=CYD KEYBOARD=NO_KEYBOARD` |
| M5TAB5 | `USBHID_KEYBOARD` | Needs Arduino core 4.0.0 and M5Unified/M5GFX, which is what the `:4.0.0` image provides: `make podcompile BOARD=M5TAB5 KEYBOARD=USBHID_KEYBOARD` |
| CORES3SE | `WEB_KEYBOARD` (the Makefile enforces this) | Needs M5Unified/M5GFX, which is what the `:4.0.0` image provides: `make podcompile BOARD=CORES3SE KEYBOARD=WEB_KEYBOARD` |
| LEDMATRIX1 | `BLE_KEYBOARD` | 64x64 panel on an N8R2 module (2 MB PSRAM, no sound): `make compile BOARD=LEDMATRIX1 KEYBOARD=BLE_KEYBOARD` |
| LEDMATRIX2 | `BLE_KEYBOARD` | 128x64 panel on an N16R8 module (8 MB PSRAM, I2S sound): `make compile BOARD=LEDMATRIX2 KEYBOARD=BLE_KEYBOARD` |

### Upload C64 Emulator to the development board

If you installed the environment and compiled the code yourself:
To upload the compiled code to a board, you first adapt the file Makefile and choose the board and the keyboard type
you want the binary files to be uploaded for (adapt variables BOARD and KEYBOARD).
Furthermore, you may need to adjust the PORT variable.
Afterwards you can upload the binary files:  
make upload

In repeated cases, the upload can also take place via OTA. In this case, the following command can be issued:  
make uploadOTA

Note: OTA requires the board to be connected to a Wi-Fi network.
On first boot, the board starts a Captive Portal at http://192.168.4.1 for Wi-Fi provisioning
(see "Wi-Fi Provisioning" below for details).

Binary files for the development boards can also be downloaded from https://github.com/retroelec/T-HMI-C64/actions
(select the latest run to see the artifacts, you must be logged in to download the binary files).
Alternatively, you can also download the files from https://github.com/retroelec/T-HMI-C64/releases
(you do not need to be logged in for this, however, the latest binaries may not be available here).
So you don't have to compile the binary files yourself if you don't want to.
The provided binary files support the combined input mode, allowing you to use both the Android app and the web interface simultaneously.
The available zip files also contain scripts (flash.sh and flash.bat) to upload the binary file (see also README.md in the zip file).

### Wi-Fi Provisioning

To ensure flexibility and security, the ESP32-S3 development board utilizes a dynamic Wi-Fi provisioning system.
This avoids the need to hardcode sensitive credentials during compilation.
It is required for OTA updates, the web keyboard and Wi-Fi based C64 program uploads.
The process follows a structured fallback logic:

- Credential Retrieval: Upon startup, the system attempts to retrieve the SSID and password from the non-volatile memory (NVRAM) using the Arduino Preferences library.
- Connection Attempt: The board attempts to establish a connection to the stored local network in Station (STA) mode.
- Fallback to Access Point (AP): If the connection fails or no credentials are found, the board automatically initializes as an Access Point (AP).
To configure the device, you must manually disconnect your smartphone or computer from your current Wi-Fi and connect it to the ESP32's broadcasted
network "T-HMI-C64" (WPA2 password "c64setup"). Once connected, use the default IP address to access the configuration interface: http://192.168.4.1.
- Provisioning & Persistence: The web interface provides a list of available networks for the user to select and enter credentials. Once submitted, these values are securely stored in the NVRAM.
- Reboot & Initialization: After saving the new credentials, the ESP32-S3 performs a software reset. On the subsequent boot, it uses the newly stored data to connect to your normal Wi-Fi network.

As soon as Wi-Fi is connected, the IP address of your development board is displayed on the C64 screen at startup (for every
Wi-Fi build, no matter which keyboard type is selected).

### Compile and upload code for the BLE joystick

A dedicated Arduino program (BLEJoystick.ino) is provided for the "joystick microcontroller".
However, there is no binary available for the BLE joystick application.
This means the code must be compiled and uploaded manually.
A Makefile target for the ESP32-C3 SuperMini board (BOARD := ESP32_C3) already exists.
The code can be compiled using `make compileBLEJoystick` and uploaded using `make uploadBLEJoystick`.
Note that the default PORT (/dev/ttyACM0) may not match the C3 SuperMini, which usually shows up as /dev/ttyUSB0 -
in that case pass `PORT=/dev/ttyUSB0` to the upload command.

### Install Android App

I wrote an Android app which provides a BLE keyboard for the emulator.

<img src="doc/THMIC64KB.png" alt="THMIC64KB" width="800"/>

However, this app is not available in the Google Play Store - you have to download the APK file
and install it "manually".
You may follow these steps to install the app on your Android device (there may be slight variations depending on your smartphone).

1. Allow installation of APK files from unknown sources:
   - Go to "Settings" on your Android device.
   - Navigate to "Security and Privacy".
   - Navigate to "Additional Security Settings".
   - Navigate to "Install Unknown Apps". A list of installed apps appears. Allow Chrome to install unknown apps.
2. Download the APK file to your Android device: Click [here](https://github.com/retroelec/T-HMI-C64/raw/main/THMIC64KB/thmic64kb.apk)
   (the link starts the download directly, without the GitHub file page in between)
3. After the app has been downloaded, a message appears which allows you to open the file.
   Click on open and follow the on-screen instructions to complete the installation.

### Build emulator for Linux / Mac / Windows

To build the Linux / Mac version, you need to have the GNU C++ compiler and GNU Make installed.
You also need the SDL2 development libraries, which can be installed with:  
Linux: sudo apt install libsdl2-dev  
Mac: brew install sdl2

Once the dependencies are installed, you can compile the emulator using:  
Linux: make c64linux  
Mac: make c64mac

The Mac build has been tested on Apple Silicon; the Makefile expects SDL2 in /opt/homebrew. On an Intel Mac, adapt CXXFLAGS_MAC
and LDFLAGS_MAC first.

The emulator can be started using ./c64linux / ./c64mac in a shell.

Follow these steps to build the emulator for Windows:  

- Install podman (or alternatively docker)
- Get docker image: podman pull docker.io/retroelec42/sdl2-cross:latest
- Create executable: make c64win.exe

The windows exe can also be downloaded from https://github.com/retroelec/T-HMI-C64/actions
or https://github.com/retroelec/T-HMI-C64/releases.

### Build terminal version for Linux

The terminal version is available in two variants:

1. **c64ncterm** — uses the notcurses library for pixel-precise rendering and keyboard input.  
   You need the notcurses development library, which can be installed with:  
   sudo apt install libnotcurses-dev

   Once the dependency is installed, you can compile the emulator using:  
   make c64ncterm

   You should use the kitty terminal to run the C64 emulator; notcurses needs a terminal with a graphics protocol
   (kitty or sixel) for the pixel-precise output.  
   A helper script `c64ncterm.sh` is provided to launch the terminal version with kitty:  
   ./c64ncterm.sh

2. **c64textterm** — renders the C64 text screen directly in any Linux terminal without external dependencies:  
   make c64textterm

   This variant reads the C64 screen memory and displays characters using ANSI escape codes.  
   It does not require notcurses and works in any terminal emulator that supports truecolor.  
   Run it directly:  
   ./c64textterm
</details>

## Usage

<details>
<summary>Click to expand details</summary>

### Android keyboard

If you chose the BLE or BLEWEB keyboard, the emulator starts a BLE server to receive
keystrokes from the Android client.

Once the app is installed and launched, you must accept the requested permissions once
(access to the precise location (*not* coarse location), permission to search for BLE devices).
If you start the emulator (i.e. power on the board) before starting the app, the app will automatically connect to the BLE server.
Otherwise you can move the "BLE connection" switch to the right to connect to the BLE server. You also have to do this manually
after "hardware reseting" the development board.

As it is not possible to press two keys together on the Android keyboard, the keys Shift, Ctrl and Commodore are special keys
which usually are pressed first, followed by another key to simulate the corresponding key combination.

If it is necessary to send the raw key code of these special keys, you have to
set the corresponding switch in the Android app ("Send raw keycodes", DIV screen).

The key combination Run/Stop + Restore has been replaced by first pressing the Commodore key and then pressing the Restore key.

Besides the normal C64 keys this virtual keyboard also provides some extra buttons:

- DIV: opens an extra screen with some settings / extra functionality
- KBINP: opens an extra screen with further input options ("virtual joysticks" and "pinball flippers")
- JOY1: connected joystick can be used as a joystick in port 1
- JOY2: connected joystick can be used as a joystick in port 2
- LOAD: load a C64 program from SD card
- RESET: reset C64 emulator
- PAUSE: pause emulation
- OFF: switch off development board

#### DIV screen

<img src="doc/THMIC64KB_Div.png" alt="DIV Screen" width="800"/>

Extra functionality and some settings are available in the DIV screen.

#### Virtual Joystick

The virtual joystick has some drawbacks in terms of responsiveness.
To play games, a hardware joystick is recommended.

#### Pinball flippers

Because it is difficult to keep an eye on the screen and press the right keys on the virtual keyboard at the same time for pinball games,
the flippers of “David's Midnight Magic” have been outsourced to a separate screen.
When you open this screen, the options "Send raw keycodes" and "Detect key release" are automatically enabled.
When you close this screen again, both options are reset to the previous values.

### Web keyboard

The web keyboard was provided by uliuc@gmx.net.
If you chose the web keyboard (Makefile: KEYBOARD := WEB_KEYBOARD), the emulator starts a web server to allow
keyboard input using a web interface.

Besides the C64 keys the web interface also offers further external commands as
buttons: LOAD, SAVE, LIST, RESET, volume +/-, joystick port (port 1, port 2,
off), PAUSE, PERF LOG (performance values in the log), DISP MODE (only effective
on the LED matrix builds) and POWER OFF.

To attach a d64 file, type its name (without the extension ".d64") into the
input field and press ATTACH. An empty input field detaches the attached disk.

With Wi-Fi connected (see "Wi-Fi Provisioning" in the installation chapter for the
first setup) the keyboard is accessed via the URL http://"ip-address-of-your-esp32s3"
on standard port 80. The GUI itself is self explaining.

<img src="doc/webkeyboard.png" alt="Web Keyboard" width="800"/>

### BLEWeb keyboard

The emulator supports a combined BLE and web keyboard (Makefile: KEYBOARD := BLEWEB_KEYBOARD).

### "Joystick-only" operation

The joystick can also be used to load and launch single filed games, eliminating the need for a keyboard:

- Open OSD Menu: Press and hold fire button 2 (fire button 1 for the CYD board) for 2 seconds.
- Close OSD Menu: Press fire button 1.

Menu navigation (post-reset):

- Browse games: Move down to scroll through your library.
- Launch game: Move left to load and auto-run the selected game (supports .prg files only, closes menu automatically).
- Select joystick port: Move right to toggle between port 1 and port 2.
- Power off: Move up to shut down the development board.

While a game is running, the OSD allows you to trigger essential commands:

- Scroll through "important" keys: Move left to scroll through a fixed set of keys.
- Send chosen key: Move down to emulate pressing the chosen key.
- Swap ports: Move right to switch joystick ports on the fly.
- System reset: Move up to perform a hard reset of the emulator (closes menu automatically).

Hint: Pressing the spacebar can usually also be simulated by pressing the joystick's fire button
(button 1 for joystick in port 1, button 2 for joystick in port 2).

The button above is the respective JoyOnlyMode button of the joystick driver. On the SDL builds it is the third button of the
gamepad (there, the second one already is fire button 2); the BLE joystick has its own button, see below.

### BLE joystick

The BLE joystick only works if the BLE (or BLEWeb) keyboard has been selected.
Once the "BLE joystick" has connected to the C64 emulator, it is automatically configured as a port 2 joystick.
Pressing the "JoyOnlyMode button" for at least 2 seconds will change the joystick port. On the ESP32-C3 SuperMini this button
is the BOOT button (GPIO9).
If both a "hardware joystick" and a "BLE joystick" are available, then games for two players can also be played.

### Programs on the SD card

You first have to copy C64 games in prg or d64 format to an SD card
(game names must be in lower case letters, max. 16 characters, no spaces in file names allowed, extension must be ".prg" or .d64, e.g. dkong.prg).
You have to insert the SD card before you power on the development board.

The C64 ROMs belong in the subdirectory `roms` of the same card (see
[C64 ROMs](#c64-roms-required)). Without them the emulator falls back to the
free replacement ROMs, where `LOAD"DKONG",8,1` does not work - use the LOAD
command (option 1 below) in that case.

The LOAD, SAVE and LIST commands only work while the emulator is at the BASIC prompt (they check the interrupt vector and the
screen configuration). While a game is running, these buttons do nothing. Attaching a d64 file from the DIV screen or the web
interface works at any time.

#### Load a program

You have the following options to load a program:

<img src="doc/loadgame.png" alt="load game" width="800"/>

1.  You can load a prg file into memory using an "external command":
    First type in the name of the program (with or without extension ".prg") so it shows up on the C64 text screen (e.g. dkong).
    You then press the LOAD button (cursor must be on the same line and behind or in the middle of the game title).
    If the file is found the text "LOADED" appears on screen, otherwise the text "FILE NOT FOUND" appears.
    Afterwards, as usual, you can start the game by typing "RUN" followed by pressing the button RETURN.
2.  You can also load a prg file into memory using the C64 Load command:  
    LOAD"DKONG",8,1  
    This will load the file dkong.prg. It needs the KERNAL ROM and the floppy hooks (see
    [C64 ROMs](#c64-roms-required)); with the replacement ROMs the C64 answers
    `?DEVICE NOT PRESENT ERROR`.
3.  If you are using the BLE (or BLEWeb) keyboard, you also can attach a ".d64" file using the ATTACH button on the DIV screen.
    You can then use LOAD"$",8 to load the directory and subsequently load a specific program or
    you can load the first file from disk using LOAD"*",8,1.

#### Save a program

Type in the name of the program so that it appears on the screen. Then press the SAVE button to save the program.

#### List programs

The LIST button shows the programs on the SD card in a paginated list.

### Send a program by BLE

You can also send a program from your Android device to the emulator (DIV screen, SENDPRG Button).

### Send a program by Wi-Fi

You can also send a program to the emulator via Wi-Fi by using the Python script wifi_upload.py (it needs the "requests" module):

    python3 wifi_upload.py <ip-of-the-board> [<start-address-hex>] <program.prg>

If no start address is given, the load address from the PRG header is used. wifi_upload_gui.py offers the same functionality
with a small graphical interface.

### Config file

Optionally, a .config.json file can be copied to the SD card (resp. to the c64prgs directory for the Linux/Mac/Windows version).
The following example shows the configuration options:

- automatically load and start game "dkong"
- attach the d64 file "disk.d64"
- set keyboard layout for the SDL version of the emulator (possible values: "ch", "de", "us")
- select the joystick port (1 or 2; 0 leaves the default)
- set the sound volume (0-99)
- enable "send raw keycodes" in the Android app
- show performance values (fps, cycles, ...) in the log
- deactivate the joystick-only mode menu
- add additional keycodes to send to the emulator in joystick-only mode

All entries are optional. The volume is only set if the value is between 0 and 99,
the joystick port is only set if the value is 1 or 2 and the d64 file name may be
given with or without the extension ".d64".

```json
{
  "version": 1,

  "autostart": "dkong",

  "attachD64": "disk",

  "sdlkeyboardlayout": "ch",

  "joyport": 2,

  "volume": 50,

  "rawkeys": false,

  "showPerf": false,

  "deactivateJoyonly": false,

  "joystickOnly": {
    "keycodes": [
      {
        "text":    [32, 6, 53],
        "c64keycode": "C64_KEYCODE_F5"
      },
      {
        "text":    [32, 6, 55],
        "c64keycode": "C64_KEYCODE_F7"
      }
    ]
  }
}
```

### Linux / Mac / Windows

- Create a subdirectory c64prgs in the directory containing the executable
- Copy the .prg and .d64 files you want to run to this directory
- Create a subdirectory `roms` in the same directory and copy the C64 ROMs into it (see [C64 ROMs](#c64-roms-required))
- Configure the keyboard layout in a file .config.json (see previous chapter) and copy it also to this directory
- Start the emulator with `./c64linux` (Linux), `./c64mac` (Mac) or `c64win.exe` (Windows)
- Use the `-scale` parameter to change the size of the emulator window (1 to 8), `-scale full` starts the emulator in fullscreen mode (the image is scaled to the screen and keeps its aspect ratio)
- Use the `-port` parameter to change the port of the REST API (Linux/macOS only, default 8080; the server listens on localhost only)
- Press rctrl + h in the emulator window to display a simple help page on the emulated C64 screen (it lists all shortcuts)
- You can use rctrl-a to attach a .d64 file
- You can use rctrl-k and rctrl-j to configure a keyboard joystick and a "real" joystick offering the possibility to play two player games
- Press rctrl-i to toggle the sprite numbers (shown at the top right of each active sprite)
- rctrl-l, rctrl-s and rctrl-t load, save and list programs, rctrl-r resets the emulator, rctrl-p pauses it,
  rctrl-v pastes text, rctrl-q quits, and rctrl-comma / rctrl-period change the volume

</details>

## Software

<details>
<summary>Click to expand details</summary>

### Class diagram of the emulator

<img src="doc/classdiagram.png" alt="class diagram" width="800"/>

component details:
[Platform Board](doc/classdiagram_001.png)
[Keyboard Joystick](doc/classdiagram_002.png)
[Display Sound File](doc/classdiagram_003.png)

### Keyboard

A key press reaches the emulator as a keyboard matrix value. For the BLE and web keyboards this value is sent over the air,
three bytes per key press (the USB and local keyboards fill in the same values directly):

- Value for the $DC00 register
- Value for the $DC01 register
- Control code:
  - Bit 0 is set when a shift key is pressed
  - Bit 1 is set when the ctrl key is pressed
  - Bit 2 is set when the commodore key is pressed
  - Bit 7 is set when an "external command" is sent

### Porting to other ESP32-S3 development boards

To support a different ESP32-S3 based development board, follow these steps:

- Add a new configuration entry in Config.h to identify the new board.
- Implement any missing drivers: If your board requires custom implementations of the provided driver interfaces (e.g. board, display, sound),
  create new driver classes accordingly.
- Extend the corresponding driver factory to return the appropriate driver implementations for your new board.

### REST API (desktop builds only)

The Linux and the macOS build include a REST API and a debugger; the ESP32
boards and the Windows build have neither. The API can load programs, press
keys, move the joystick, read the screen and save/load snapshots. The debugger
adds the instruction trace with disassembly, single step, breakpoints and write
watchpoints, and memory access across the whole memory map.
The server listens on localhost:8080 by default, use `-port <n>` to change it.
See [doc/REST-API.md](doc/REST-API.md) for the full endpoint reference.

### Limits and known bugs

The list is not exhaustive.

**Overall**

- synchronization is rasterline-based, not cycle-exact
- VSP/DMA delay is derived from the `$d011` write cycle and shifts the screen,
  colour and bitmap fetch. The rasteriser works a rasterline at a time, so
  effects that change the fetch inside one line are approximated.
- a play area's 4 bit vertical scroll position written mid-frame with the
  display off (1942-style) is latched for the rest of the frame; this models
  the coarse RSEL/YSCROLL step, not full FLD/linecrunch.
- no "FLI border removal" / "sideborder removal"
- rarely the C64 CPU is blocked after a game was loaded with the LOAD
  button (the external command); the BASIC LOAD command worked so far
- CYD: sound limited by the 8 bit DAC and the built-in speaker, rarely display freezes after loading a game

**SID**

- simplified 6581-style model: oscillators, envelope, volume/digi clicks
- no filter, no 8580 variant
- combined waveforms are a simple average of the selected waveforms, not the
  non-linear mixing of a real 6581

**1541**

- DOS/KERNAL level only: .d64 images, or .prg files without an image
- no VIA1/VIA2 and no GCR, so fast loaders and drive-side copy
  protection fail (uploaded code stops with `74,DRIVE NOT READY`)
- the serial bus is only emulated at the KERNAL level, so a program that
  drives $dd00 itself waits forever instead of getting an error and looks
  frozen (doc/REST-API.md, "Diagnosing a hang")
- REL files and a few DOS commands are missing

</details>

## Legal

This is an unofficial hobby project. "Commodore", "C64" and the C= logo are
trademarks of their respective owners; this project is not affiliated with them
and not endorsed by them.

The C64 ROMs are not part of this project - they have to be provided by the
user, see [C64 ROMs](#c64-roms-required). Without them the emulator runs with
the free replacement, the [MEGA65 open-roms](src/roms/open/README.md)
(LGPL-3.0+).
