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
 Unit tests for the two 6526 CIAs.

     make test

 The CIA needs no hardware and no wall clock: the timers are advanced by
 handing them a delta (checkTimerA(deltaT), checkTimerB(deltaT)) and the
 time-of-day clock by calling updateTOD() once per tenth of a second. That
 makes every behaviour here deterministic and quick.

 The expectations come from the 6526 datasheet, not from the implementation:
 timers count down and reload from their latch, an underflow sets the matching
 interrupt latch bit and only raises IRQ when that bit is enabled, and the
 time-of-day clock is BCD with a PM flag.
*/

#include <cstdint>
#include <cstdio>

#include "CIA.h"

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

// Interrupt control register bits.
static const uint8_t ICR_TIMER_A = 0x01;
static const uint8_t ICR_TIMER_B = 0x02;
static const uint8_t ICR_ALARM = 0x04;
static const uint8_t ICR_SERIAL = 0x08;
static const uint8_t ICR_IRQ = 0x80;

// Control register bits.
static const uint8_t CRA_START = 0x01;
static const uint8_t CRA_PBON = 0x02;
static const uint8_t CRA_ONESHOT = 0x08;
static const uint8_t CRA_FORCELOAD = 0x10;
static const uint8_t CRA_CNT = 0x20;
static const uint8_t CRA_SERIAL = 0x40;

// Loads the latch and starts timer A in continuous (or one-shot) mode.
static void startTimerA(CIA &cia, uint16_t value, bool oneShot) {
  cia.setCommonCIAReg(0x04, value & 0xff);
  cia.setCommonCIAReg(0x05, value >> 8);
  cia.setCommonCIAReg(0x0e, CRA_START | (oneShot ? CRA_ONESHOT : 0));
}

static void testTimerACountsAndReloads() {
  printf("cia: timer A counts down and reloads from its latch\n");
  CIA cia(false);
  cia.init(false);

  startTimerA(cia, 3, false);
  CHECK(cia.timerA == 3, "timer A starts at %u, want 3", cia.timerA);

  cia.checkTimerA(1);
  CHECK(cia.timerA == 2, "after one tick timer A is %u, want 2", cia.timerA);
  cia.checkTimerA(1);
  CHECK(cia.timerA == 1, "after two ticks timer A is %u, want 1", cia.timerA);
  cia.checkTimerA(1);
  CHECK(cia.timerA == 3, "at the underflow timer A reloads to %u, want 3",
        cia.timerA);
  CHECK((cia.latchdc0d & ICR_TIMER_A) != 0,
        "the underflow did not set the timer A interrupt latch");
  CHECK((cia.latchdc0d & ICR_IRQ) == 0,
        "the IRQ bit was set although the mask was clear");

  // Reading the interrupt latch clears every bit.
  uint8_t icr = cia.getCommonCIAReg(0x0d);
  CHECK(icr == ICR_TIMER_A, "the latch read $%02x, want $%02x", icr,
        ICR_TIMER_A);
  CHECK(cia.getCommonCIAReg(0x0d) == 0, "the latch read twice was not cleared");
}

static void testTimerALatchWhileRunning() {
  printf("cia: writing the latch while running does not disturb the counter\n");
  CIA cia(false);
  cia.init(false);

  startTimerA(cia, 6, false);
  cia.setCommonCIAReg(0x04, 2);
  CHECK(cia.timerA == 6, "a latch write changed the counter to %u", cia.timerA);
  CHECK(cia.latchdc04 == 2, "the latch holds %u, want 2", cia.latchdc04);

  cia.checkTimerA(6);
  CHECK(cia.timerA == 2, "the underflow reloaded %u, want the new latch 2",
        cia.timerA);
}

static void testTimerAOneShot() {
  printf("cia: timer A in one-shot mode stops at the underflow\n");
  CIA cia(false);
  cia.init(false);

  startTimerA(cia, 2, true);
  cia.checkTimerA(1);
  CHECK(cia.timerA == 1, "timer A is %u after one tick, want 1", cia.timerA);
  cia.checkTimerA(1);
  CHECK(cia.timerA == 0, "timer A is %u after the underflow, want 0",
        cia.timerA);
  CHECK((cia.ciareg[0x0e] & CRA_START) == 0,
        "one-shot mode left the timer running");
  cia.checkTimerA(1);
  CHECK(cia.timerA == 0, "a stopped one-shot timer kept counting");
}

static void testTimerAForceLoad() {
  printf("cia: the force load strobe reloads the counter immediately\n");
  CIA cia(false);
  cia.init(false);

  startTimerA(cia, 0x1234, false);
  CHECK(cia.timerA == 0x1234, "timer A starts at $%04x", cia.timerA);
  cia.checkTimerA(0x10);
  CHECK(cia.timerA == 0x1224, "timer A is $%04x after 16 ticks, want $1224",
        cia.timerA);

  // Start again with the force load bit set.
  cia.setCommonCIAReg(0x0e, CRA_START | CRA_FORCELOAD);
  CHECK(cia.timerA == 0x1234, "the force load left $%04x, want $1234",
        cia.timerA);
}

static void testControlRegisterLoadStrobe() {
  printf("cia: the load strobe reads as zero and freezing keeps the count\n");
  CIA cia(false);
  cia.init(false);

  startTimerA(cia, 0x1234, false);
  // Writing the load bit reloads the counter, but the bit itself is a strobe
  // and reads back as 0 - that is what programs count on when they freeze a
  // timer to use its current value as a random seed.
  cia.setCommonCIAReg(0x0e, CRA_START | CRA_FORCELOAD);
  CHECK(cia.timerA == 0x1234, "timer A is $%04x, want $1234 loaded",
        cia.timerA);
  CHECK((cia.ciareg[0x0e] & CRA_FORCELOAD) == 0,
        "the load bit reads back as $%02x", cia.ciareg[0x0e]);
  CHECK((cia.getCommonCIAReg(0x0e) & CRA_FORCELOAD) == 0,
        "the read register returned the load bit");

  // Read the control register, clear START, write it back: the timer must
  // stop at its current count instead of reloading from the latch.
  cia.checkTimerA(0x10);
  uint8_t cra = cia.getCommonCIAReg(0x0e);
  cia.setCommonCIAReg(0x0e, cra & ~CRA_START);
  CHECK(cia.timerA == 0x1224, "freezing the timer left $%04x, want $1224",
        cia.timerA);

  // A snapshot saved by an older version may still hold the load bit in the
  // stored register; it must not leak through a read either.
  cia.ciareg[0x0e] |= CRA_FORCELOAD;
  CHECK((cia.getCommonCIAReg(0x0e) & CRA_FORCELOAD) == 0,
        "a stale load bit in storage was readable");

  // The same for timer B.
  cia.setCommonCIAReg(0x06, 0x03);
  cia.setCommonCIAReg(0x07, 0x20);
  cia.setCommonCIAReg(0x0f, CRA_START | CRA_FORCELOAD);
  CHECK(cia.timerB == 0x2003, "timer B is $%04x, want $2003", cia.timerB);
  CHECK((cia.ciareg[0x0f] & CRA_FORCELOAD) == 0,
        "the load bit of timer B reads back as $%02x", cia.ciareg[0x0f]);
  CHECK((cia.getCommonCIAReg(0x0f) & CRA_FORCELOAD) == 0,
        "the timer B read register returned the load bit");
}

static void testTimerACntPin() {
  printf("cia: timer A does not count the system clock in CNT mode\n");
  CIA cia(false);
  cia.init(false);

  cia.setCommonCIAReg(0x04, 5);
  cia.setCommonCIAReg(0x05, 0);
  cia.setCommonCIAReg(0x0e, CRA_START | CRA_CNT);
  cia.checkTimerA(3);
  CHECK(cia.timerA == 5, "timer A counted the system clock, it is %u",
        cia.timerA);
}

static void testInterruptMask() {
  printf("cia: an underflow raises IRQ only when its bit is enabled\n");
  CIA cia(false);
  cia.init(false);

  cia.setCommonCIAReg(0x0d, ICR_IRQ | ICR_TIMER_A);
  startTimerA(cia, 1, false);
  cia.checkTimerA(1);
  CHECK(cia.latchdc0d == (ICR_IRQ | ICR_TIMER_A),
        "the latch is $%02x, want $%02x", cia.latchdc0d, ICR_IRQ | ICR_TIMER_A);

  // Clearing the mask bit again must not clear the pending flag.
  cia.setCommonCIAReg(0x0d, ICR_TIMER_A);
  cia.setCommonCIAReg(0x0d, 0x00);
  CHECK((cia.ciareg[0x0d] & ICR_TIMER_A) == 0, "the mask bit was not cleared");
}

static void testTimerB() {
  printf("cia: timer B counts system clocks\n");
  CIA cia(false);
  cia.init(false);

  cia.setCommonCIAReg(0x06, 5);
  cia.setCommonCIAReg(0x07, 0);
  cia.setCommonCIAReg(0x0f, CRA_START);
  CHECK(cia.timerB == 5, "timer B starts at %u, want 5", cia.timerB);

  cia.checkTimerB(2);
  CHECK(cia.timerB == 3, "timer B is %u after two ticks, want 3", cia.timerB);
  cia.checkTimerB(3);
  CHECK(cia.timerB == 5, "timer B reloaded to %u, want 5", cia.timerB);
  CHECK((cia.latchdc0d & ICR_TIMER_B) != 0,
        "the timer B underflow did not set its interrupt latch");
}

static void testTimerBFromTimerA() {
  printf("cia: timer B can count timer A underflows\n");
  CIA cia(false);
  cia.init(false);

  cia.setCommonCIAReg(0x06, 2);
  cia.setCommonCIAReg(0x07, 0);
  cia.setCommonCIAReg(0x0f, CRA_START | 0x40); // count timer A underflows

  cia.checkTimerB(100);
  CHECK(cia.timerB == 2,
        "timer B counted without a timer A underflow, it is %u", cia.timerB);

  startTimerA(cia, 1, false);
  cia.checkTimerA(1);
  cia.checkTimerB(100);
  CHECK(cia.timerB == 1, "timer B is %u after one timer A underflow, want 1",
        cia.timerB);

  cia.checkTimerA(1);
  cia.checkTimerB(100);
  CHECK(cia.timerB == 2, "timer B is %u after the underflow reload, want 2",
        cia.timerB);
  CHECK((cia.latchdc0d & ICR_TIMER_B) != 0,
        "the timer B underflow did not set its interrupt latch");
}

// Writes the time-of-day registers. The hours go first and the tenths last,
// because writing the tenths register starts the clock.
static void setTod(CIA &cia, uint8_t hours, uint8_t minutes, uint8_t seconds,
                   uint8_t tenths) {
  cia.setCommonCIAReg(0x0b, hours);
  cia.setCommonCIAReg(0x0a, minutes);
  cia.setCommonCIAReg(0x09, seconds);
  cia.setCommonCIAReg(0x08, tenths);
}

static uint8_t todTenths(CIA &cia) { return cia.latchrundc08.load(); }
static uint8_t todSeconds(CIA &cia) { return cia.latchrundc09.load(); }
static uint8_t todMinutes(CIA &cia) { return cia.latchrundc0a.load(); }
static uint8_t todHours(CIA &cia) { return cia.latchrundc0b.load(); }

static void testTodCounts() {
  printf("cia: the time-of-day clock counts in BCD\n");
  CIA cia(false);
  cia.init(false);

  setTod(cia, 0x09, 0x59, 0x59, 0x09);
  CHECK(cia.isTODRunning.load(), "writing the tenths register did not start "
                                 "the clock");

  cia.updateTOD();
  CHECK(todTenths(cia) == 0, "tenths are $%02x, want $00", todTenths(cia));
  CHECK(todSeconds(cia) == 0x00, "seconds are $%02x, want $00 after the carry",
        todSeconds(cia));
  CHECK(todMinutes(cia) == 0x00, "minutes are $%02x, want $00 after the carry",
        todMinutes(cia));
  CHECK(todHours(cia) == 0x10, "hours are $%02x, want $10 after the carry",
        todHours(cia));

  // Nine more ticks bring it to 10:00:00.9, then the next one to .0 again.
  for (int i = 0; i < 9; i++) {
    cia.updateTOD();
  }
  CHECK(todTenths(cia) == 0x09, "tenths are $%02x, want $09", todTenths(cia));
  CHECK(todSeconds(cia) == 0x00, "seconds are $%02x, want $00",
        todSeconds(cia));
}

static void testTodFreeze() {
  printf("cia: reading the hours latches the clock until tenths is read\n");
  CIA cia(false);
  cia.init(false);

  setTod(cia, 0x03, 0x04, 0x05, 0x06);
  uint8_t hours = cia.getCommonCIAReg(0x0b);
  CHECK(hours == 0x03, "the hours read as $%02x, want $03", hours);

  // The clock keeps running while the four registers are latched.
  cia.updateTOD();
  CHECK(todTenths(cia) == 0x07, "the clock stopped at tenths $%02x",
        todTenths(cia));

  CHECK(cia.getCommonCIAReg(0x0a) == 0x04, "the latched minutes changed");
  CHECK(cia.getCommonCIAReg(0x09) == 0x05, "the latched seconds changed");
  CHECK(cia.getCommonCIAReg(0x08) == 0x06, "the latched tenths changed");

  // Reading tenths released the latch, so the next read is live again.
  CHECK(cia.getCommonCIAReg(0x08) == 0x07,
        "the latch was not released by reading the tenths register");
}

static void testTodHourWrap() {
  printf("cia: the hours run 01-12 with the AM/PM flag in bit 7\n");

  // 11:59:59.9 AM becomes 12:00:00.0 PM: the flag flips, the hour is BCD 12.
  {
    CIA cia(false);
    cia.init(false);
    setTod(cia, 0x11, 0x59, 0x59, 0x09);
    cia.updateTOD();
    CHECK(todHours(cia) == 0x92, "11:59:59 AM became hour $%02x, want $92",
          todHours(cia));
  }

  // 12:59:59.9 PM becomes 01:00:00.0 PM: the flag stays set.
  {
    CIA cia(false);
    cia.init(false);
    setTod(cia, 0x92, 0x59, 0x59, 0x09);
    cia.updateTOD();
    CHECK(todHours(cia) == 0x81, "12:59:59 PM became hour $%02x, want $81",
          todHours(cia));
  }

  // 12:59:59.9 AM becomes 01:00:00.0 AM: the flag stays clear.
  {
    CIA cia(false);
    cia.init(false);
    setTod(cia, 0x12, 0x59, 0x59, 0x09);
    cia.updateTOD();
    CHECK(todHours(cia) == 0x01, "12:59:59 AM became hour $%02x, want $01",
          todHours(cia));
  }

  // 09:59:59.9 becomes 10:00:00.0, the other BCD carry in the hour register.
  {
    CIA cia(false);
    cia.init(false);
    setTod(cia, 0x09, 0x59, 0x59, 0x09);
    cia.updateTOD();
    CHECK(todHours(cia) == 0x10, "09:59:59 became hour $%02x, want $10",
          todHours(cia));
  }
}

static void testTodAlarm() {
  printf("cia: the alarm fires on the matching time\n");
  CIA cia(false);
  cia.init(false);

  setTod(cia, 0x00, 0x00, 0x00, 0x00);

  // Bit 7 of the control register B selects the alarm registers.
  cia.ciareg[0x0f] = 0x80;
  cia.setCommonCIAReg(0x08, 0x01);
  cia.setCommonCIAReg(0x09, 0x00);
  cia.setCommonCIAReg(0x0a, 0x00);
  cia.setCommonCIAReg(0x0b, 0x00);
  cia.ciareg[0x0f] = 0x00;

  cia.setCommonCIAReg(0x0d, ICR_IRQ | ICR_ALARM);

  cia.updateTOD(); // 00:00:00.1, which is the alarm time
  CHECK(cia.isAlarm.load(), "the alarm did not fire at its own time");
  cia.checkAlarm();
  CHECK((cia.latchdc0d & ICR_ALARM) != 0,
        "the alarm did not set its interrupt latch");
  CHECK((cia.latchdc0d & ICR_IRQ) != 0,
        "the alarm did not raise IRQ with its bit enabled");

  cia.updateTOD();
  CHECK(!cia.isAlarm.load(), "the alarm stayed pending after being checked");
}

static void testSerialShift() {
  printf("cia: eight timer A underflows shift a serial byte\n");
  CIA cia(false);
  cia.init(false);

  cia.setCommonCIAReg(0x0c, 0xa5); // writing the data register starts a byte
  startTimerA(cia, 1, false);
  cia.ciareg[0x0e] |= CRA_SERIAL;
  cia.setCommonCIAReg(0x0d, ICR_IRQ | ICR_SERIAL);

  for (int i = 0; i < 7; i++) {
    cia.checkTimerA(1);
  }
  CHECK((cia.latchdc0d & ICR_SERIAL) == 0,
        "the serial interrupt fired after seven bits");

  cia.checkTimerA(1);
  CHECK((cia.latchdc0d & ICR_SERIAL) != 0,
        "the serial interrupt did not fire after eight bits");
  CHECK((cia.latchdc0d & ICR_IRQ) != 0,
        "the serial interrupt did not raise IRQ with its bit enabled");
}

int main() {
  printf("6526 CIA\n");

  testTimerACountsAndReloads();
  testTimerALatchWhileRunning();
  testTimerAOneShot();
  testTimerAForceLoad();
  testControlRegisterLoadStrobe();
  testTimerACntPin();
  testInterruptMask();
  testTimerB();
  testTimerBFromTimerA();
  testTodCounts();
  testTodFreeze();
  testTodHourWrap();
  testTodAlarm();
  testSerialShift();

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
