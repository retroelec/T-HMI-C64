
#include "USBHostGamepad.h"

#ifdef USE_USB_HOST_GAMEPAD

#if defined DEBUG_USH_GAMEPAD
#include <USBHostHID.h>
#include <USBHostHIDReportMapDump.h>
inline USBHostHIDReportMapDumper dumper;
#endif

uint8_t USBHostHIDGamepadClass::counter = 0;

USBHostHIDGamepadClass::USBHostHIDGamepadClass() {
  c64_joy_idx = counter % 2;
  counter++;
}

USBHostHIDGamepadClass::~USBHostHIDGamepadClass() { counter--; }

uint8_t USBHostHIDGamepadClass::getJoyIdx() { return c64_joy_idx; }

bool USBHostHIDGamepadClass::claim(uint8_t dev_addr, uint8_t idx,
                                   uint8_t protocol, const uint8_t *report_desc,
                                   uint16_t desc_len) {

  bool claimable =
      USBHostHIDGamepad::claim(dev_addr, idx, protocol, report_desc, desc_len);

  if (claimable) { // is gamepad
#if defined DEBUG_USH_GAMEPAD
    printf("gamepad #%d was plugged in\n", c64_joy_idx);
#endif
    // TODO: trigger a joystick setup or load existing config
    ExtCmdQueue::ExternalCmd extcmd;

    if (c64_joy_idx == 0) // this gamepad is on port 1
      extcmd.cmd = ExtCmd::KBJOYSTICKMODE1;
    else // this gamepad is on port 2
      extcmd.cmd = ExtCmd::JOYSTICKMODE2;
    ExtCmdQueue::getInstance().push(extcmd);
    return true;
  }
  return false;
}

// Fires on detach (TinyUSB worker context)
void USBHostHIDGamepadClass::onUnmount(uint8_t dev_addr, uint8_t idx) {
#if defined DEBUG_USH_GAMEPAD
  printf("gamepad #%d was unplugged\n", c64_joy_idx);
#endif

  ExtCmdQueue::ExternalCmd extcmd;
  if (c64_joy_idx == 0) // this gamepad is on port 1
    extcmd.cmd = ExtCmd::KBJOYSTICKMODEOFF;
  else // this gamepad is on port 2
    extcmd.cmd = ExtCmd::JOYSTICKMODEOFF;
  ExtCmdQueue::getInstance().push(extcmd);
  USBHostHIDGamepad::onUnmount(dev_addr, idx);
}

USBHostHIDGamepadDriver::USBHostHIDGamepadDriver() { gamepadDriverPtr = this; }

void USBHostHIDGamepadDriver::init() {
  if (inited)
    return;

#if defined DEBUG_USH_GAMEPAD
  USBHostHID.addDevice(&dumper);
#endif

  Gamepad1.setNotifyOnChangeOnly(true);
  Gamepad2.setNotifyOnChangeOnly(true);

  USBHostHID.addDevice(&Gamepad1);
  USBHostHID.addDevice(&Gamepad2);

  if (!USBHost.begin()) {
    PlatformManager::getInstance().log(LOG_INFO, "m5gfx",
                                       "USBHost.begin() failed");
    return;
  }

  inited = true;
};

void USBHostHIDGamepadDriver::pollGamepads() {
  if (Gamepad1.mounted() && Gamepad1.available()) {
    updateGamepad(&Gamepad1, &GamepadState1);
  }
  if (Gamepad2.mounted() && Gamepad2.available()) {
    updateGamepad(&Gamepad2, &GamepadState2);
  }
}

void USBHostHIDGamepadDriver::updateGamepad(USBHostHIDGamepadClass *GamepadPtr,
                                            Gamepad_state_t *statePtr) {

  uint16_t n = GamepadPtr->reportLength();
  printf("[poll] len=%u hex:", (unsigned)n);
  for (uint16_t i = 0; i < n && i < 24; i++) {
    printf(" %02x", (unsigned)GamepadPtr->reportData()[i]);
  }
  printf(" | btn16=0x%04x", (unsigned)GamepadPtr->getButtons16());

  int8_t lx, ly, rx, ry;
  GamepadPtr->getSticks8(&lx, &ly, &rx, &ry, false);
  printf(" | L(%d,%d) R(%d,%d)", (int)lx, (int)ly, (int)rx, (int)ry);

  printf("\n");

  {
    // clang-format off
    // Profile: SNES gamepad clone
    // neutral => 01 80 80 7f 7f 0f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)
    //   left  => 01 80 80 00 7f 0f 00 00 | btn16=0x8001 | L(0,0) R(-128,-1)  GamepadPtr->reportData()[3]==00
    //   right => 01 80 80 ff 7f 0f 00 00 | btn16=0x8001 | L(0,0) R(127,-1)   GamepadPtr->reportData()[3]==ff
    //   up    => 01 80 80 7f 00 0f 00 00 | btn16=0x8001 | L(0,0) R(-1,-128)  GamepadPtr->reportData()[4]==00
    //   down  => 01 80 80 7f ff 0f 00 00 | btn16=0x8001 | L(0,0) R(-1,127)   GamepadPtr->reportData()[4]==ff
    //   btnX  => 01 80 80 7f 7f 1f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    GamepadPtr->reportData()[5]==1f
    //   btnA  => 01 80 80 7f 7f 2f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    GamepadPtr->reportData()[5]==2f
    //   btnB  => 01 80 80 7f 7f 4f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    GamepadPtr->reportData()[5]==4f
    //   btnY  => 01 80 80 7f 7f 8f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    GamepadPtr->reportData()[5]==8f
    // clang-format on

    statePtr->valueUp = (GamepadPtr->reportData()[4] == 0x00) ? 0x00 : 0x01;
    statePtr->valueDown = (GamepadPtr->reportData()[4] == 0xff) ? 0x00 : 0x01;
    statePtr->valueLeft = (GamepadPtr->reportData()[3] == 0x00) ? 0x00 : 0x01;
    statePtr->valueRight = (GamepadPtr->reportData()[3] == 0xff) ? 0x00 : 0x01;
    statePtr->valueFire = (GamepadPtr->reportData()[5] != 0x0f)
                              ? 0x00
                              : 0x01; // any of the X/A/B/Y buttons
  }

  GamepadPtr->clear(); // mark this as read in the HID report queue

  statePtr->value = 0xff;
  if (statePtr->valueUp == 0) {
    statePtr->value &= ~(1 << C64JOYUP);
  }
  if (statePtr->valueDown == 0) {
    statePtr->value &= ~(1 << C64JOYDOWN);
  }
  if (statePtr->valueLeft == 0) {
    statePtr->value &= ~(1 << C64JOYLEFT);
  }
  if (statePtr->valueRight == 0) {
    statePtr->value &= ~(1 << C64JOYRIGHT);
  }
  if (statePtr->valueFire == 0) {
    statePtr->value &= ~(1 << C64JOYFIRE);
  }
}

uint8_t USBHostHIDGamepadDriver::getValue() { return GamepadState1.value; }

bool USBHostHIDGamepadDriver::getFire2() {
  // TODO: implement one of the extra buttons
  return false;
}

bool USBHostHIDGamepadDriver::getJoyOnlyModeButton() {
  // TODO: implement one of the extra buttons
  return false;
}

#endif
