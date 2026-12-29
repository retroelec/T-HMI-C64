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
#ifndef CYDAUDIORING_H
#define CYDAUDIORING_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

/**
 * @brief Single producer / single consumer ring buffer for audio bytes.
 *
 * The CYD feeds its DAC with DMA buffers of a fixed size (the driver allows
 * 32..4092 bytes, so 512 is used) while the SID delivers one frame of
 * AUDIO_SAMPLE_RATE / 50 = 882 samples at a time. The two sizes cannot match,
 * so the samples are queued here: the emulation task is the only writer, the
 * DMA callback (ISR) the only reader.
 *
 * One writer and one reader make the buffer lock free: each side only writes
 * its own index and reads the other one with acquire/release ordering, so no
 * critical section and no spinlock is needed - which matters because the
 * callback runs in an ISR.
 *
 * The capacity has to be a power of two, so the indices are masked instead of
 * taking a modulo. They grow monotonically (a 32 bit wrap is fine, the
 * difference stays correct) so "filled = head - tail" needs no special case.
 */
class CYDAudioRing {
public:
  CYDAudioRing(uint8_t *storage, size_t capacity)
      : buf(storage), capacity(capacity), mask(capacity - 1), head(0), tail(0) {
  }

  size_t getCapacity() const { return capacity; }

  /// bytes that can be written right now
  size_t getFree() const {
    return capacity - (head.load(std::memory_order_acquire) -
                       tail.load(std::memory_order_acquire));
  }

  /// bytes that can be read right now
  size_t getFilled() const {
    return head.load(std::memory_order_acquire) -
           tail.load(std::memory_order_acquire);
  }

  /// writes as much as fits and returns the number of bytes written
  size_t write(const uint8_t *data, size_t len) {
    size_t h = head.load(std::memory_order_relaxed);
    size_t space = capacity - (h - tail.load(std::memory_order_acquire));
    if (len > space) {
      len = space;
    }
    size_t pos = h & mask;
    size_t first = capacity - pos;
    if (first > len) {
      first = len;
    }
    memcpy(buf + pos, data, first);
    if (len > first) {
      memcpy(buf, data + first, len - first);
    }
    head.store(h + len, std::memory_order_release);
    return len;
  }

  /// reads as much as available and returns the number of bytes read
  size_t read(uint8_t *data, size_t len) {
    size_t t = tail.load(std::memory_order_relaxed);
    size_t filled = head.load(std::memory_order_acquire) - t;
    if (len > filled) {
      len = filled;
    }
    size_t pos = t & mask;
    size_t first = capacity - pos;
    if (first > len) {
      first = len;
    }
    memcpy(data, buf + pos, first);
    if (len > first) {
      memcpy(data + first, buf, len - first);
    }
    tail.store(t + len, std::memory_order_release);
    return len;
  }

  /// empty the buffer; only safe while neither side is running
  void reset() {
    head.store(0, std::memory_order_relaxed);
    tail.store(0, std::memory_order_relaxed);
  }

private:
  uint8_t *buf;
  size_t capacity;
  size_t mask;
  std::atomic<size_t> head; // written by the producer only
  std::atomic<size_t> tail; // written by the consumer only
};

#endif // CYDAUDIORING_H
