/*
 Copyright (C) 2024-2026 retroelec <retroelec42@gmail.com>

 This program is free software; you can redistribute it and/or modify it
 under the terms of the GNU General Public License as published by the
 Free Software Foundation; either version 3 of the License, or (at your
 option) any later version.

 This program is distributed in the hope that it will be useful, but
 WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 for more details.

 For the complete text of the GNU General Public License see
 http://www.gnu.org/licenses/.
*/

/*
 Unit tests for the analog axis to direction mapping.

     make test

 JoyAxisDecoder turns the two axes of a joystick into the four C64
 directions. The values used here were measured on a real pad (a "Pro
 Controller" over Bluetooth, recorded with tools/sdljoydiag.c and
 tools/jsdiag.py): a diagonal push saturates the vertical axis long before
 the horizontal one, so it arrives at 10 to 25 degrees instead of 45.

 The former angle based mapping (normalized vector, threshold sin(22.5
 degrees) = 0.3826) took a direction only beyond 22.5 degrees, so with the
 vertical axis at full scale it needed x > 13569. The measured diagonal
 pushes stayed between 5700 and 15400, so most of them were reported as a
 single direction - that is the diagonal that got lost while playing
 (measured: 3.1 of 9.1 seconds of held diagonals). The cases below keep that
 range covered.
*/

#include <cstdint>
#include <cstdio>

#include "joystick/JoyAxisDecoder.h"
#include "joystick/JoystickMenuInput.h"

static int checks = 0;
static int failures = 0;

#define CHECK(cond, ...)                                                       \
  do {                                                                         \
    checks++;                                                                  \
    if (!(cond)) {                                                             \
      failures++;                                                              \
      printf("  FAIL %s:%d: ", __FILE__, __LINE__);                            \
      printf(__VA_ARGS__);                                                     \
      printf("\n");                                                            \
    }                                                                          \
  } while (0)

static const uint8_t UP = JoyAxisDecoder::UP;
static const uint8_t DOWN = JoyAxisDecoder::DOWN;
static const uint8_t LEFT = JoyAxisDecoder::LEFT;
static const uint8_t RIGHT = JoyAxisDecoder::RIGHT;

static void testRestIsNeutral() {
  JoyAxisDecoder axes;
  CHECK(axes.decode(0, 0) == 0, "rest position is not neutral");
  CHECK(axes.decode(-24, -249) == 0, "small offset at rest is not neutral");
  CHECK(axes.decode(9000, -9000) == 0,
        "values below the press threshold are a direction");
}

static void testDiagonalsOfTheMeasuredPad() {
  // diagonal pushes as recorded on the pad
  JoyAxisDecoder axes;
  CHECK(axes.decode(-15398, -32768) == (UP | LEFT),
        "measured upper left push is not a diagonal");
  axes.reset();
  CHECK(axes.decode(-11067, 32767) == (DOWN | LEFT),
        "measured lower left push is not a diagonal");
  axes.reset();
  CHECK(axes.decode(14838, 32767) == (DOWN | RIGHT),
        "measured lower right push is not a diagonal");
  axes.reset();
  // not recorded, mirrored from the upper left push
  CHECK(axes.decode(15398, -32768) == (UP | RIGHT),
        "mirrored upper right push is not a diagonal");
}

static void testBelowTheHorizontalThresholdStaysSingle() {
  // A horizontal push on the same pad crosstalks up to 25 % into the vertical
  // axis, so the threshold has to stay above that: a value like 8183 next to a
  // saturated vertical axis must remain a single direction, otherwise every
  // left/right press would turn into a diagonal.
  JoyAxisDecoder axes;
  CHECK(axes.decode(8183, -32768) == UP, "8183 next to up is not a single up");
  axes.reset();
  CHECK(axes.decode(-8183, -32768) == UP, "8183 next to up is not a single up");
  axes.reset();
  CHECK(axes.decode(19959, 300) == RIGHT, "horizontal push is not right");
  axes.reset();
  CHECK(axes.decode(300, 32767) == DOWN, "vertical push is not down");
  axes.reset();
  // measured crosstalk of a pure horizontal push
  CHECK(axes.decode(-32768, -8257) == LEFT, "left push is not a single left");
  axes.reset();
  CHECK(axes.decode(32767, -3897) == RIGHT, "right push is not a single right");
}

static void testShallowDiagonal() {
  // 25 % and 63 % of the range: shallow, but clearly meant as a diagonal
  JoyAxisDecoder axes;
  CHECK(axes.decode(10000, 25000) == (DOWN | RIGHT),
        "shallow diagonal is not detected");
}

static void testTheRangeThatTheAngleMappingLost() {
  // With the vertical axis at full scale the former angle mapping needed
  // x > 13569, so everything between the press threshold (9830) and 13569 was
  // reported as "up" only. The measured diagonal pushes sit in exactly that
  // range, so this is the band that got lost while playing.
  for (int x = 9830; x <= 13569; x += 400) {
    JoyAxisDecoder axes;
    CHECK(axes.decode(x, -32768) == (UP | RIGHT),
          "x=%d next to a saturated up axis is not a diagonal", x);
    axes.reset();
    CHECK(axes.decode(-x, 32767) == (DOWN | LEFT),
          "x=%d next to a saturated down axis is not a diagonal", x);
  }
}

static void testHysteresis() {
  JoyAxisDecoder axes;
  CHECK(axes.decode(-15398, -32768) == (UP | LEFT), "diagonal not detected");
  // between the release and the press threshold: keep the direction
  CHECK(axes.decode(-9000, -32768) == (UP | LEFT),
        "direction dropped inside the hysteresis band");
  // below the release threshold: let it go
  CHECK(axes.decode(-8000, -32768) == UP,
        "direction not released below the release threshold");
  // and back again
  CHECK(axes.decode(-10000, -32768) == (UP | LEFT),
        "direction not taken again above the press threshold");
}

static void testThresholdBoundaries() {
  JoyAxisDecoder axes;
  // exactly at the press threshold the direction is taken
  CHECK(axes.decode(0, -JoyAxisDecoder::AXIS_PRESS) == UP,
        "direction not taken at the press threshold");
  axes.reset();
  // one unit below it is not
  CHECK(axes.decode(0, -(JoyAxisDecoder::AXIS_PRESS - 1)) == 0,
        "direction taken below the press threshold");
  // once held, it survives down to the release threshold
  axes.reset();
  CHECK(axes.decode(0, -20000) == UP, "direction not taken above the press");
  CHECK(axes.decode(0, -(JoyAxisDecoder::AXIS_RELEASE + 1)) == UP,
        "direction dropped above the release threshold");
  CHECK(axes.decode(0, -JoyAxisDecoder::AXIS_RELEASE) == 0,
        "direction kept at the release threshold");
  // full deflection on both axes
  axes.reset();
  CHECK(axes.decode(-32768, -32768) == (UP | LEFT),
        "full deflection is not a diagonal");
}

static void testHatConversion() {
  // SDL numbers the hat bits as up, right, down, left (1, 2, 4, 8); the C64
  // byte uses up, down, left, right. Mixing the two up is easy, so every hat
  // value is checked here.
  CHECK(JoyAxisDecoder::hatToDirs(0) == 0, "centered hat is not neutral");
  CHECK(JoyAxisDecoder::hatToDirs(1) == UP, "hat up");
  CHECK(JoyAxisDecoder::hatToDirs(2) == RIGHT, "hat right");
  CHECK(JoyAxisDecoder::hatToDirs(4) == DOWN, "hat down");
  CHECK(JoyAxisDecoder::hatToDirs(8) == LEFT, "hat left");
  CHECK(JoyAxisDecoder::hatToDirs(3) == (UP | RIGHT), "hat up+right");
  CHECK(JoyAxisDecoder::hatToDirs(6) == (DOWN | RIGHT), "hat down+right");
  CHECK(JoyAxisDecoder::hatToDirs(12) == (DOWN | LEFT), "hat down+left");
  CHECK(JoyAxisDecoder::hatToDirs(9) == (UP | LEFT), "hat up+left");
}

// The joystick-only menu reacts to edges. The button that opened the menu is
// usually still held, so holding it must never count as a press - no matter
// how long it is held. The old code compared the whole byte against 0xef
// (fire only) and used a 25 frame timer, so releasing a direction while fire
// was held produced a fake fire edge and closed the menu.
static void feed(JoystickMenuInput &in, uint8_t value) {
  for (int frame = 0; frame < JoystickMenuInput::DEBOUNCE_FRAMES; frame++) {
    in.update(value);
  }
}

static void testMenuHeldFireNeverFires() {
  JoystickMenuInput in;
  in.reset(0xef); // menu opened while fire is held
  for (int frame = 0; frame < 200; frame++) {
    in.update(0xef);
    CHECK(!in.firePressed(), "held fire fired in frame %d", frame);
  }
}

// A held button can drop out for a single sample. That must not re-arm the
// latch, otherwise the next sample looks like a fresh press and closes the
// menu - the "it still closes sometimes" case.
static void testMenuFireDropoutDoesNotRearm() {
  JoystickMenuInput in;
  in.reset(0xef);
  feed(in, 0xef);

  in.update(0xff); // one frame of contact loss
  feed(in, 0xef);
  CHECK(!in.firePressed(), "a one frame dropout re-armed fire");

  // A release that lasts longer is a real release and arms fire again.
  feed(in, 0xff);
  feed(in, 0xef);
  CHECK(in.firePressed(), "a real release did not re-arm fire");
}

static void testMenuDirectionWhileFireHeld() {
  JoystickMenuInput in;
  in.reset(0xff);
  feed(in, 0xef); // fresh fire press
  CHECK(in.firePressed(), "a fresh fire press was not detected");

  feed(in, 0xed); // fire + down
  CHECK(in.downPressed(), "down next to fire was not detected");
  CHECK(!in.firePressed(), "fire fired again while still held");

  feed(in, 0xef); // down released, fire still held
  CHECK(!in.downPressed(), "down edge survived the release");
  CHECK(!in.firePressed(),
        "releasing a direction faked a fire edge while fire was held");
}

static void testMenuFireAfterRelease() {
  JoystickMenuInput in;
  in.reset(0xef);
  feed(in, 0xff); // release
  feed(in, 0xef); // press again
  CHECK(in.firePressed(), "fire after a release was not detected");
  in.update(0xef);
  CHECK(!in.firePressed(), "a held fire fired twice");
}

static void testMenuDirectionFlicker() {
  // A direction that flickers around its threshold must not fire.
  JoystickMenuInput in;
  in.reset(0xff);
  for (int frame = 0; frame < 20; frame++) {
    in.update(0xfd); // down
    CHECK(!in.downPressed(), "a flickering direction fired in frame %d", frame);
    in.update(0xff);
  }
}

static void testMenuOpenHold() {
  JoystickMenuInput in;
  in.reset(0xff); // right after the menu was opened/closed

  // The button is still held: it must not open the menu again.
  for (int frame = 0; frame < 300; frame++) {
    in.updateOpenButton(true);
    CHECK(!in.openRequested(), "a still held button reopened the menu");
  }

  // After a release the hold counter starts over.
  in.updateOpenButton(false);
  for (int frame = 0; frame < JoystickMenuInput::OPEN_HOLD_FRAMES - 1;
       frame++) {
    in.updateOpenButton(true);
    CHECK(!in.openRequested(), "the menu opened too early in frame %d", frame);
  }
  in.updateOpenButton(true);
  CHECK(in.openRequested(), "the menu did not open after the full hold");
}

int main() {
  printf("joystick axes\n");

  testRestIsNeutral();
  testDiagonalsOfTheMeasuredPad();
  testBelowTheHorizontalThresholdStaysSingle();
  testShallowDiagonal();
  testTheRangeThatTheAngleMappingLost();
  testHysteresis();
  testThresholdBoundaries();
  testHatConversion();

  printf("joystick menu input\n");
  testMenuHeldFireNeverFires();
  testMenuFireDropoutDoesNotRearm();
  testMenuDirectionWhileFireHeld();
  testMenuFireAfterRelease();
  testMenuDirectionFlicker();
  testMenuOpenHold();

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
