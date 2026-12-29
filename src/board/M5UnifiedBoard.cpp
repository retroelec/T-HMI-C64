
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
  auto mod4 = cnt % 4;
  cnt++;
#if defined USE_USBHID_KEYBOARD || defined USE_USB_HOST_GAMEPAD
    USBHost.task();
    // if (gamepadDriverPtr)
    //   gamepadDriverPtr->pollGamepads();
#endif
#if defined USE_M5_UPDATE
  if (mod4 == 0) // every 4 frames
    M5.update();
#endif
}

void M5UnifiedBoard::powerOff() { M5.Power.powerOff(); }

#endif
