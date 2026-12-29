
#include "USBHostGamepad.h"

#ifdef USE_USB_HOST_GAMEPAD

struct Gamepad_state_t {
  uint8_t valueUp = 0;
  uint8_t valueDown = 0;
  uint8_t valueLeft = 0;
  uint8_t valueRight = 0;
  uint8_t valueFire = 0;
  uint8_t value = 0xff;
};


#if defined DEBUG_USH_GAMEPAD
#include <USBHostHID.h>
#include <USBHostHIDReportMapDump.h>
inline USBHostHIDReportMapDumper dumper;
#endif


static Gamepad_state_t GamepadState1;
static Gamepad_state_t GamepadState2;

static Gamepad_state_t *GamepadState[2] = { &GamepadState1, &GamepadState2 };

static USBHostHIDGamepadClass Gamepad1;
static USBHostHIDGamepadClass Gamepad2;

static USBHostHIDGamepadClass *Gamepads[2] = { &Gamepad1, &Gamepad2 };


// ************************************************



USBHostHIDGamepadClass::USBHostHIDGamepadClass() {
  c64_joy_idx = counter % 2;
  c64_joy_mask = 1ull << c64_joy_idx;
  counter++;
}


USBHostHIDGamepadClass::~USBHostHIDGamepadClass() {
  counter--;
}


uint8_t USBHostHIDGamepadClass::idx() {
  return c64_joy_idx;
}


uint8_t USBHostHIDGamepadClass::mask() {
  return c64_joy_mask;
}


bool USBHostHIDGamepadClass::getLastReport(uint8_t report[8])
{
  if( _has_report ) {
    memcpy(report, _last_report8, 8);
    _has_report = false;
    return true;
  }
  return false;
}



void USBHostHIDGamepadClass::onReport(uint8_t dev_addr, uint8_t idx, uint8_t const* report, uint16_t len) {
  // Reject torn/fragmented packets
  if (len != 8 || report[0] != 0x01) {
    return;
  }
  // Ignore duplicate reports
  if (memcmp(report, _last_report8, 8) == 0) {
    return;
  }
  memcpy(_last_report8, report, 8);
  _has_report = true;
}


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
    extcmd.cmd = c64_joy_idx == 0 ? ExtCmd::JOYSTICKMODE1 : ExtCmd::KBJOYSTICKMODE2;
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
  extcmd.cmd = c64_joy_idx == 0 ? ExtCmd::JOYSTICKMODEOFF : ExtCmd::KBJOYSTICKMODEOFF;
  ExtCmdQueue::getInstance().push(extcmd);
  USBHostHIDGamepad::onUnmount(dev_addr, idx);
}



// ************************************************






USBHostHIDGamepadDriver::USBHostHIDGamepadDriver() {
  gamepadDriverPtr = this;
}


uint8_t USBHostHIDGamepadDriver::getGamepadValue(uint8_t gamepad_idx) {

  if( Gamepads[gamepad_idx]->mounted() && Gamepads[gamepad_idx]->available() )
    updateGamepad( gamepad_idx );

  return GamepadState[gamepad_idx % 2]->value;
}


void USBHostHIDGamepadDriver::init() {
  if (inited)
    return;

#if defined DEBUG_USH_GAMEPAD
  USBHostHID.addDevice(&dumper);
#endif

  Gamepad1.setNotifyOnChangeOnly(false);
  Gamepad2.setNotifyOnChangeOnly(false);

  USBHostHID.addDevice(&Gamepad1);
  USBHostHID.addDevice(&Gamepad2);

  // USBHost.setCore(0);

  if (!USBHost.begin()) {
    PlatformManager::getInstance().log(LOG_INFO, "m5gfx",
                                       "USBHost.begin() failed");
    return;
  }

  inited = true;
};



void USBHostHIDGamepadDriver::updateGamepad(uint8_t gamepad_idx)
{
  uint8_t report[8];
  // Each gamepad sends reports at 125Hz, duplicate entries are ignored.
  if( ! Gamepads[gamepad_idx]->getLastReport( report ) )
    return;

  // clang-format off: SNES gamepad clone capture sample
  //
  // neutral => 01 80 80 7f 7f 0f 00 00 |
  //   left  => 01 80 80 00 7f 0f 00 00 | report[3]==00
  //   right => 01 80 80 ff 7f 0f 00 00 | report[3]==ff
  //   up    => 01 80 80 7f 00 0f 00 00 | report[4]==00
  //   down  => 01 80 80 7f ff 0f 00 00 | report[4]==ff
  //   btnX  => 01 80 80 7f 7f 1f 00 00 | report[5]==1f
  //   btnA  => 01 80 80 7f 7f 2f 00 00 | report[5]==2f
  //   btnB  => 01 80 80 7f 7f 4f 00 00 | report[5]==4f
  //   btnY  => 01 80 80 7f 7f 8f 00 00 | report[5]==8f
  //
  // clang-format on

  auto statePtr = GamepadState[gamepad_idx];
  statePtr->valueLeft = (report[3] == 0x00) ? 0x00 : 0x01;
  statePtr->valueRight = (report[3] == 0xff) ? 0x00 : 0x01;
  statePtr->valueUp = (report[4] == 0x00) ? 0x00 : 0x01;
  statePtr->valueDown = (report[4] == 0xff) ? 0x00 : 0x01;
  // any of the X/A/B/Y buttons
  statePtr->valueFire = (report[5] != 0x0f) ? 0x00 : 0x01;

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


uint8_t USBHostHIDGamepadDriver::getValue() {
  if (Gamepad1.mounted()) {
    updateGamepad( Gamepad1.idx() );
  }
  return USBHostHIDGamepadDriver::getGamepadValue( Gamepad1.idx() );
}


bool USBHostHIDGamepadDriver::getFire2() {
  // TODO: implement one of the extra buttons
  return false;
}


bool USBHostHIDGamepadDriver::getJoyOnlyModeButton() {
  // TODO: implement one of the extra buttons
  return false;
}

#endif
