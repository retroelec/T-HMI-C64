
#include "M5UnifiedBoard.h"

#ifdef ARDUINO_M5STACK_TAB5

#if defined USE_USB_HOST_GAMEPAD
#include "joystick/USBHostGamepad.h"
class USBHostHIDGamepadDriver;
extern USBHostHIDGamepadDriver *gamepadDriverPtr;
#endif

void M5UnifiedBoard::init() {
  M5.begin();
  boardPtr = this;
}

void M5UnifiedBoard::update() {

  static uint8_t cnt = 0;
  auto mod = cnt % 2;
#if defined USE_USBHID_KEYBOARD || defined USE_USB_HOST_GAMEPAD
  if (mod == 0) {
    USBHost.task();
    if (gamepadDriverPtr)
      gamepadDriverPtr->pollGamepads();
  } else
#endif
      if (mod == 1)
    M5.update();
  cnt++;
}

void M5UnifiedBoard::powerOff() { M5.Power.powerOff(); }

#endif
