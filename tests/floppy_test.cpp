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
 Checks the 1541 emulation: attaching a disk image, the directory, reading a
 file through the serial protocol, and the host side LOAD/SAVE of .prg files.

     make test

 The disk images are built in the test, so the expected directory and file
 contents are known byte for byte. Everything is written into c64prgs/ next to
 the test, which is the directory Config::PATH points at, and removed again at
 the end.
*/

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "Config.h"
#include "Floppy.h"
#include "TestPlatform.h"
#include "platform/PlatformManager.h"
#include "roms/RomSet.h"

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

// The drive logs a lot; the test platform swallows it.

// The 1541 sector layout: 256 bytes per sector, and a different number of
// sectors per track.
static const uint8_t TRACK_SECTORS[41] = {
    0,  21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21,
    21, 21, 21, 21, 19, 19, 19, 19, 19, 19, 19, 18, 18, 18,
    18, 18, 18, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17};

static long d64Offset(int track, int sector) {
  long offset = 0;
  for (int t = 1; t < track; t++) {
    offset += TRACK_SECTORS[t] * 256;
  }
  return offset + sector * 256;
}

static long d64Size(int tracks) {
  long sectors = 0;
  for (int t = 1; t <= tracks; t++) {
    sectors += TRACK_SECTORS[t];
  }
  return sectors * 256;
}

struct DirectoryEntry {
  std::string name;
  int track;
  int sector;
  int blocks;
};

// Builds a disk image with a BAM, a disk name and one directory entry per
// file. Every track starts out with all of its sectors marked free.
static std::vector<uint8_t>
makeImage(int tracks, const std::string &diskName,
          const std::vector<DirectoryEntry> &files) {
  std::vector<uint8_t> image(d64Size(tracks), 0);

  // Sector 18/0 is the BAM. Bytes 0 and 1 point at the first directory
  // sector, the free sector bits follow one track at a time.
  long bam = d64Offset(18, 0);
  image[bam + 0] = 18;
  image[bam + 1] = 1;
  image[bam + 2] = 'A';
  std::memset(&image[bam + 0x90], 0xa0, 16); // shifted spaces
  std::memcpy(&image[bam + 0x90], diskName.data(), diskName.size());
  std::memset(&image[bam + 0xa2], 0x30, 5); // disk id
  // Only the 35 standard tracks get BAM entries; the extra tracks of a 40
  // track image would sit where the disk name is.
  for (int t = 1; (t <= tracks) && (t <= 35); t++) {
    int base = (t - 1) * 4;
    image[bam + base + 4] = TRACK_SECTORS[t];
    // The emulator reads three bitmap bytes, enough for 21 sectors.
    image[bam + base + 5] = 0xff;
    image[bam + base + 6] = 0xff;
    image[bam + base + 7] = 0x1f;
  }

  // Sector 18/1 is the first and only directory sector.
  long dir = d64Offset(18, 1);
  image[dir + 0] = 0; // no next directory sector
  image[dir + 1] = 0xff;
  for (size_t e = 0; e < files.size() && e < 8; e++) {
    int base = dir + static_cast<int>(e) * 32;
    image[base + 2] = 0x82; // PRG, closed
    image[base + 3] = static_cast<uint8_t>(files[e].track);
    image[base + 4] = static_cast<uint8_t>(files[e].sector);
    std::memset(&image[base + 5], 0xa0, 16);
    std::memcpy(&image[base + 5], files[e].name.data(), files[e].name.size());
    image[base + 30] = files[e].blocks & 0xff;
    image[base + 31] = (files[e].blocks >> 8) & 0xff;
  }
  return image;
}

// Writes a payload as a sector chain starting at the given sector. Each sector
// starts with the link to the next one; the last one stores the number of used
// bytes plus one in its second byte.
static void writeFilePayload(std::vector<uint8_t> &image, int track, int sector,
                             const std::vector<uint8_t> &payload) {
  size_t position = 0;
  while (true) {
    long offset = d64Offset(track, sector);
    size_t chunk = std::min<size_t>(254, payload.size() - position);
    bool last = position + chunk >= payload.size();
    image[offset + 0] = static_cast<uint8_t>(last ? 0 : track);
    image[offset + 1] = static_cast<uint8_t>(last ? chunk + 1 : sector + 1);
    std::memcpy(&image[offset + 2], payload.data() + position, chunk);
    position += chunk;
    if (last) {
      break;
    }
    sector++;
  }
}

static bool writeFile(const std::string &path,
                      const std::vector<uint8_t> &data) {
  FILE *f = fopen(path.c_str(), "wb");
  if (f == nullptr) {
    return false;
  }
  size_t written = fwrite(data.data(), 1, data.size(), f);
  fclose(f);
  return written == data.size();
}

// One Floppy is enough for the whole run: the file driver setup is guarded by
// a static flag inside init().
static Floppy floppy;

static bool attachImage(const std::string &name,
                        const std::vector<uint8_t> &image) {
  if (!writeFile(Config::PATH + name, image)) {
    return false;
  }
  return floppy.attach(name);
}

// Sends a command and the filename over the serial bus, the way the KERNAL
// does: LISTEN, SECOND with $f0 or the channel number, the name, end of name.
// The addressing bytes carry ATN, the name itself does not.
static void openByName(const std::string &name, uint8_t secondary) {
  floppy.setAtn(true);
  floppy.iecout(0x20 | 8); // LISTEN
  floppy.iecout(secondary);
  floppy.setAtn(false);
  for (char c : name) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f); // end of name
}

static void talkOn(uint8_t secondary) {
  floppy.iecout(0x40 | 8); // TALK
  floppy.iecout(0x60 | (secondary & 0x0f));
}

// Reads until the drive reports end of data.
static std::string readAll() {
  std::string data;
  for (int guard = 0; guard < 100000; guard++) {
    uint8_t byte = floppy.iecin();
    if ((floppy.lastStatus & 0x40) != 0) {
      break;
    }
    data.push_back(static_cast<char>(byte));
  }
  return data;
}

static void testMemoryMap() {
  printf("floppy: the 1541 memory map\n");

  floppy.setMem(0x0000, 0xaa);
  floppy.setMem(0x07ff, 0x55);
  CHECK(floppy.getMem(0x0000) == 0xaa, "RAM at $0000 did not hold $aa");
  CHECK(floppy.getMem(0x07ff) == 0x55, "RAM at $07ff did not hold $55");

  CHECK(floppy.getMem(0x0800) == 0, "the hole at $0800 read %u, want 0",
        floppy.getMem(0x0800));
  CHECK(floppy.getMem(0xbfff) == 0, "the hole at $bfff read %u, want 0",
        floppy.getMem(0xbfff));

  // Without a provided drive ROM the area above $c000 reads 0.
  const uint8_t *dosrom = RomSet::get().dos1541(*Floppy::sysfile);
  if (dosrom == nullptr) {
    printf("  (no roms/1541.bin, the drive ROM checks are skipped)\n");
    CHECK(floppy.getMem(0xc000) == 0,
          "the missing ROM at $c000 reads %u, want 0", floppy.getMem(0xc000));
    return;
  }

  CHECK(floppy.getMem(0xc000) == dosrom[0x0000],
        "the ROM at $c000 does not match");
  CHECK(floppy.getMem(0xe000) == dosrom[0x2000],
        "the ROM at $e000 does not match");
  CHECK(floppy.getMem(0xffff) == dosrom[0x3fff],
        "the last ROM byte does not match");

  floppy.setMem(0xc000, 0x00); // writes to the ROM area are ignored
  CHECK(floppy.getMem(0xc000) == dosrom[0x0000], "a write changed the ROM");
}

static void testRmPrgFromFilename() {
  printf("floppy: the .prg suffix is removed from a filename\n");

  std::string name = "game.prg";
  floppy.rmPrgFromFilename(name);
  CHECK(name == "game", "the name became %s, want game", name.c_str());

  name = "game.PRG";
  floppy.rmPrgFromFilename(name);
  CHECK(name == "game.PRG", "the uppercase suffix was removed: %s",
        name.c_str());

  name = ".prg";
  floppy.rmPrgFromFilename(name);
  CHECK(name == ".prg", "a bare suffix was removed: %s", name.c_str());

  name = "a.prg";
  floppy.rmPrgFromFilename(name);
  CHECK(name == "a", "the short name became %s, want a", name.c_str());
}

static void testLoadAndSave() {
  printf("floppy: PRG files load and save with their load address\n");

  uint8_t ram[65536];
  std::memset(ram, 0, sizeof(ram));
  for (int i = 0; i < 10; i++) {
    ram[0x0801 + i] = static_cast<uint8_t>(0x10 + i);
  }

  CHECK(floppy.save("roundtrip.prg", ram, 0x0801, 0x080b),
        "saving the PRG failed");

  uint8_t target[65536];
  std::memset(target, 0, sizeof(target));
  uint16_t end = floppy.load("roundtrip.prg", target);
  CHECK(end == 0x080b, "loading returned $%04x, want $080b", end);
  bool same = true;
  for (int i = 0; i < 10; i++) {
    if (target[0x0801 + i] != static_cast<uint8_t>(0x10 + i)) {
      same = false;
    }
  }
  CHECK(same, "the loaded bytes differ from the saved ones");

  // The KERNAL leaves the start and the end of the loaded file in $ac-$af,
  // and loaders that relocate themselves read them. Loading from the host has
  // to do the same, otherwise such a loader copies from $0000.
  CHECK((target[0xac] | (target[0xad] << 8)) == 0x0801,
        "the load start is $%04x, want $0801",
        target[0xac] | (target[0xad] << 8));
  CHECK((target[0xae] | (target[0xaf] << 8)) == 0x080b,
        "the load end is $%04x, want $080b",
        target[0xae] | (target[0xaf] << 8));

  CHECK(floppy.load("does-not-exist.prg", target) == 0,
        "loading a missing file did not return 0");

  std::vector<uint8_t> shortFile = {0x01};
  writeFile(Config::PATH + std::string("short.prg"), shortFile);
  CHECK(floppy.load("short.prg", target) == 0,
        "loading a one byte file did not return 0");
}

static void testAttachDetach() {
  printf("floppy: attaching images\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("plain.d64", image), "attaching a 35 track image failed");
  CHECK(floppy.d64attached, "the image is not marked as attached");
  floppy.detach();
  CHECK(!floppy.d64attached, "detach left the image attached");

  std::vector<uint8_t> big = makeImage(40, "BIGDISK", {});
  CHECK(big.size() == 196608, "the 40 track image is %zu bytes, want 196608",
        big.size());
  CHECK(attachImage("big.d64", big), "attaching a 40 track image failed");
  floppy.detach();

  CHECK(!floppy.attach("missing.d64"), "attaching a missing file succeeded");
  CHECK(!floppy.d64attached, "a failed attach left the image attached");

  std::vector<uint8_t> tiny(100, 0);
  CHECK(!attachImage("tiny.d64", tiny), "attaching a tiny file succeeded");

  // A BAM without a directory pointer is rejected.
  std::vector<uint8_t> empty = makeImage(35, "EMPTY", {});
  empty[d64Offset(18, 0) + 0] = 0;
  CHECK(!attachImage("nodir.d64", empty),
        "attaching an image without a directory succeeded");
}

static void testDirectoryListing() {
  printf("floppy: the directory lists name, type and free blocks\n");

  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("listing.d64", image), "attaching the test image failed");

  openByName("$", 0xf0); // LOAD"$",8 on channel 0
  talkOn(0);
  std::string listing = readAll();

  CHECK(listing.find("TESTDISK") != std::string::npos,
        "the disk name is missing from the listing");
  CHECK(listing.find("\"HELLO\"") != std::string::npos,
        "the file name is missing from the listing");
  CHECK(listing.find("PRG") != std::string::npos,
        "the file type is missing from the listing");

  size_t blocks = listing.find("BLOCKS FREE.");
  CHECK(blocks != std::string::npos, "the free block line is missing");
  if (blocks >= 2) {
    int free = static_cast<uint8_t>(listing[blocks - 2]) |
               (static_cast<uint8_t>(listing[blocks - 1]) << 8);
    // 35 tracks, 683 sectors, minus the 19 on track 18.
    CHECK(free == 664, "the listing reports %d free blocks, want 664", free);
  }

  // With track 1 marked full the count drops by its 21 sectors.
  std::vector<uint8_t> full = makeImage(35, "TESTDISK", {hello});
  long bam = d64Offset(18, 0);
  full[bam + 4] = 0;
  full[bam + 5] = 0;
  full[bam + 6] = 0;
  full[bam + 7] = 0;
  writeFilePayload(full, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("full.d64", full), "attaching the second image failed");
  openByName("$", 0xf0);
  talkOn(0);
  listing = readAll();
  blocks = listing.find("BLOCKS FREE.");
  if (blocks >= 2) {
    int free = static_cast<uint8_t>(listing[blocks - 2]) |
               (static_cast<uint8_t>(listing[blocks - 1]) << 8);
    CHECK(free == 643, "the listing reports %d free blocks, want 643", free);
  } else {
    CHECK(false, "the free block line is missing from the second listing");
  }

  floppy.detach();
}

static void testFileRead() {
  printf("floppy: files are read sector by sector\n");

  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("read.d64", image), "attaching the image failed");

  openByName("HELLO", 0xf2);
  talkOn(2);
  std::string data = readAll();
  CHECK(data.size() == 4, "the file read %zu bytes, want 4", data.size());
  if (data.size() == 4) {
    CHECK(static_cast<uint8_t>(data[0]) == 0x01 &&
              static_cast<uint8_t>(data[1]) == 0x08 &&
              static_cast<uint8_t>(data[2]) == 'H' &&
              static_cast<uint8_t>(data[3]) == 'I',
          "the file content is wrong");
  }

  // A longer file spans two sectors and ends with the byte count.
  DirectoryEntry big = {"BIG", 2, 0, 2};
  std::vector<uint8_t> chained = makeImage(35, "TESTDISK", {big});
  std::vector<uint8_t> payload(300);
  for (size_t i = 0; i < payload.size(); i++) {
    payload[i] = static_cast<uint8_t>(i & 0xff);
  }
  writeFilePayload(chained, 2, 0, payload);
  CHECK(attachImage("bigfile.d64", chained), "attaching the chained image "
                                             "failed");

  openByName("BIG", 0xf2);
  talkOn(2);
  std::string whole = readAll();
  CHECK(whole.size() == 300, "the chained file read %zu bytes, want 300",
        whole.size());
  bool same = whole.size() == payload.size();
  for (size_t i = 0; same && i < payload.size(); i++) {
    same = static_cast<uint8_t>(whole[i]) == payload[i];
  }
  CHECK(same, "the chained file content is wrong");

  // A failed OPEN is reported on the error channel, which is where the KERNAL
  // looks right afterwards, before it reads any data.
  openByName("NOPE", 0xf2);
  talkOn(15);
  std::string error;
  // The error buffer is 48 bytes; one more read lets the drive report EOI.
  for (int i = 0; i < 49; i++) {
    error.push_back(static_cast<char>(floppy.iecin()));
  }
  size_t end = error.find('\0');
  if (end != std::string::npos) {
    error.resize(end);
  }
  if (!error.empty() && (error.back() == '\r')) {
    error.pop_back();
  }
  CHECK(error == "62,FILE NOT FOUND,00,00",
        "the error channel reported \"%s\", want \"62,FILE NOT FOUND,00,00\"",
        error.c_str());

  // The data channel reports the failure as status too.
  talkOn(2);
  floppy.iecin();
  CHECK(floppy.lastStatus == 0x42,
        "the status for a missing file is $%02x, want $42", floppy.lastStatus);

  floppy.detach();
}

// Reads the error channel: 49 bytes, the buffer is 48 plus the final EOI read.
static std::string readErrorChannel() {
  std::string message;
  for (int i = 0; i < 49; i++) {
    message.push_back(static_cast<char>(floppy.iecin()));
  }
  size_t end = message.find('\0');
  if (end != std::string::npos) {
    message.resize(end);
  }
  if (!message.empty() && (message.back() == '\r')) {
    message.pop_back();
  }
  return message;
}

static void testErrorChannelPerCommand() {
  printf("floppy: the error message belongs to the last command\n");

  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("errchan.d64", image), "attaching the image failed");

  // A failed OPEN reports FILE NOT FOUND.
  openByName("NOPE", 0xf2);
  talkOn(15);
  std::string message = readErrorChannel();
  CHECK(message == "62,FILE NOT FOUND,00,00",
        "the failed OPEN reported \"%s\", want \"62,FILE NOT FOUND,00,00\"",
        message.c_str());

  // A command that follows must not bring the old error back. The game this
  // test was written for reads a sector with "U1: 8 0 1 0" on the command
  // channel and then reads the error channel, so that is the sequence here.
  openByName("U1: 8 0 1 0", 0x6f);
  talkOn(15);
  message = readErrorChannel();
  CHECK(message == "00,OK,00,00",
        "after a successful command the error channel reported \"%s\", want "
        "\"00,OK,00,00\"",
        message.c_str());

  floppy.detach();
}

// Reads exactly the given number of bytes from the talking channel.
static std::string readBytes(int count) {
  std::string data;
  for (int i = 0; i < count; i++) {
    data.push_back(static_cast<char>(floppy.iecin()));
  }
  return data;
}

// Reads a whole file from the host side, for checking what a command wrote.
static std::vector<uint8_t> readImageFile(const std::string &name) {
  std::vector<uint8_t> data;
  FILE *f = fopen((Config::PATH + name).c_str(), "rb");
  if (f == nullptr) {
    return data;
  }
  uint8_t buf[4096];
  size_t got;
  while ((got = fread(buf, 1, sizeof(buf), f)) > 0) {
    data.insert(data.end(), buf, buf + got);
  }
  fclose(f);
  return data;
}

// Sends one command and returns what the error channel says afterwards.
static std::string runCommand(const std::string &command) {
  openByName(command, 0x6f);
  talkOn(15);
  return readErrorChannel();
}

// The status on the command channel ends with a carriage return (INPUT# needs
// it), and closing a channel clears the end-of-data flag.
static void testStatusAndClose() {
  printf("floppy: the status text ends with CR and a close clears EOI\n");

  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("status.d64", image), "attaching the image failed");

  openByName("HELLO", 0xf2);
  talkOn(2);
  readAll();
  CHECK(floppy.lastStatus == 0x40, "the file read left status $%02x",
        floppy.lastStatus);

  // CLOSE of channel 2.
  floppy.iecout(0x28);
  floppy.iecout(0xe2);
  floppy.iecout(0x3f);
  CHECK(floppy.lastStatus == 0,
        "the close left the end-of-data flag set: $%02x", floppy.lastStatus);

  // The status message itself ends with a CR and EOI on the CR.
  openByName("NOPE", 0xf2);
  talkOn(15);
  std::string message;
  for (int i = 0; i < 40; i++) {
    message.push_back(static_cast<char>(floppy.iecin()));
    if ((floppy.lastStatus & 0x40) != 0) {
      break;
    }
  }
  CHECK(message == "62,FILE NOT FOUND,00,00\r", "the status was \"%s\"",
        message.c_str());

  floppy.detach();
}

static void testHashChannel() {
  printf("floppy: a # channel is a block buffer\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("hash.d64", image), "attaching the image failed");

  // Opening "#" gives channel 3 a buffer whose pointer starts at 1.
  openByName("#", 0xf3);
  talkOn(3);
  std::string data = readAll();
  CHECK(data.size() == 255, "reading a fresh buffer gave %zu bytes, want 255",
        data.size());

  // A buffer number that cannot be used is a NO CHANNEL error.
  std::string status = runCommand("#9");
  CHECK(status == "31,SYNTAX ERROR,00,00" || status == "70,NO CHANNEL,00,00",
        "opening buffer 9 reported \"%s\"", status.c_str());

  floppy.detach();
}

static void testBufferPool() {
  printf("floppy: all five buffers are available to the channels\n");

  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("pool.d64", image), "attaching the image failed");

  // "#4" is buffer 4, which lives at $0700 like on a real drive.
  openByName("#4", 0xf4);
  std::string status = runCommand("U1: 4 0 1 0");
  CHECK(status == "00,OK,00,00", "U1 on buffer 4 reported \"%s\"",
        status.c_str());
  CHECK(floppy.getMem(0x0702) == 0x01 && floppy.getMem(0x0704) == 'H',
        "buffer 4 does not hold the sector: $0702 = $%02x, $0704 = $%02x",
        floppy.getMem(0x0702), floppy.getMem(0x0704));
  talkOn(4);
  std::string block = readAll();
  CHECK(block.size() == 256, "channel 4 delivered %zu bytes, want 256",
        block.size());

  // The command channel holds one buffer, so three are left for the
  // channels 2, 3 and 5. After that a sixth channel finds none.
  const uint8_t extras[] = {2, 3, 5};
  for (uint8_t channel : extras) {
    openByName("#", static_cast<uint8_t>(0xf0 | channel));
  }
  talkOn(5);
  block = readAll();
  CHECK(block.size() == 255,
        "the fourth data channel delivered %zu bytes, want 255", block.size());

  openByName("#", 0xf6);
  talkOn(6);
  floppy.iecin();
  CHECK(floppy.lastStatus == 0x42,
        "a sixth buffer channel was opened, status $%02x", floppy.lastStatus);

  floppy.detach();
}

static void testCommandChannelLeavesLowBuffers() {
  printf("floppy: the command channel leaves the low buffers free\n");

  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("lowbuf.d64", image), "attaching the image failed");

  // A memory read makes the command channel take a buffer, and leaves it
  // there unless the program closes channel 15.
  std::string memoryRead = "M-R";
  memoryRead += static_cast<char>(0x00);
  memoryRead += static_cast<char>(0x03);
  memoryRead += static_cast<char>(0x01);
  openByName(memoryRead, 0x6f);
  talkOn(15);
  readBytes(1);

  // "The Dallas Quest" opens "#0" right afterwards and reads a sector with
  // U1. That has to work even though channel 15 still holds a buffer.
  openByName("#0", 0xf8);
  std::string status = runCommand("U1: 8 0 1 0");
  CHECK(status == "00,OK,00,00",
        "U1 after the command channel took a buffer "
        "reported \"%s\"",
        status.c_str());

  talkOn(8);
  std::string block = readAll();
  CHECK(block.size() == 256, "channel 8 delivered %zu bytes, want 256",
        block.size());
  if (block.size() == 256) {
    CHECK(static_cast<uint8_t>(block[2]) == 0x01 &&
              static_cast<uint8_t>(block[4]) == 'H',
          "the block read after the command channel is wrong");
  }

  floppy.detach();
}

// Runs one command over the serial bus exactly the way the KERNAL does it:
// the addressing bytes (LISTEN, SECOND, UNLISTEN) with ATN asserted, the
// command text with ATN released.
static void commandWithAtn(const std::string &command, uint8_t secondary) {
  floppy.setAtn(true);
  floppy.iecout(0x20 | 8); // LISTEN
  floppy.iecout(secondary);
  floppy.setAtn(false);
  for (char c : command) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f); // end of the command
}

// "The Dallas Quest" opens "#0" and then sends U1 on channel 15 while that
// buffer channel is still open. The SECOND byte of the U1 command is an ATN
// byte, not data: if the drive takes it for a data byte it returns before it
// has even seen the channel number, the command never runs and the drive
// hands back the previous buffer contents instead of the sector.
static void testCommandWithOpenBlockChannel() {
  printf("floppy: a command may follow while a buffer channel is open\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  long sector = d64Offset(1, 0);
  for (int i = 0; i < 256; i++) {
    image[sector + i] = static_cast<uint8_t>(0x9d + i);
  }
  CHECK(attachImage("dallas.d64", image), "attaching the image failed");

  // OPEN 8,8,8,"#0": LISTEN/SECOND and the name, then UNLISTEN.
  floppy.setAtn(true);
  floppy.iecout(0x28);
  floppy.iecout(0xf8);
  floppy.setAtn(false);
  for (char c : std::string("#0")) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);
  CHECK(floppy.lastStatus == 0, "opening #0 reported status $%02x",
        floppy.lastStatus);

  // PRINT#15,"U1:8 0 1 0": the command channel is addressed while channel 8
  // still owns buffer 0.
  commandWithAtn("U1: 8 0 1 0", 0x6f);
  CHECK(floppy.lastStatus == 0, "U1 reported status $%02x", floppy.lastStatus);
  CHECK(floppy.getMem(0x0300) == 0x9d && floppy.getMem(0x0301) == 0x9e,
        "buffer 0 does not hold the sector: $0300 = $%02x, $0301 = $%02x",
        floppy.getMem(0x0300), floppy.getMem(0x0301));

  // The program reads the status channel without closing channel 15, then
  // asks for the sector with M-R $0300 and a count of zero (256 bytes).
  talkOn(15);
  readErrorChannel();
  std::string memoryRead = "M-R";
  memoryRead += static_cast<char>(0x00);
  memoryRead += static_cast<char>(0x03);
  memoryRead += static_cast<char>(0x00);
  commandWithAtn(memoryRead, 0x6f);
  talkOn(15);
  std::string data = readBytes(256);
  bool same = true;
  for (int i = 0; i < 256; i++) {
    if (static_cast<uint8_t>(data[i]) != static_cast<uint8_t>(0x9d + i)) {
      same = false;
    }
  }
  CHECK(same, "M-R $0300 did not return the sector, first byte $%02x",
        static_cast<uint8_t>(data[0]));
  uint8_t extra = floppy.iecin();
  CHECK(floppy.lastStatus == 0x40,
        "the read after the block returned $%02x with status $%02x, want EOI",
        extra, floppy.lastStatus);

  floppy.detach();
}

// CBM DOS treats '?' in a name as a wildcard for any character. The Role
// cracks use this: their level files are called "01STG" followed by five DEL
// characters and "-ROLE-", and the game asks for "01STG" plus eleven '?'
// characters. The drive has to collect the whole name; only the UNLISTEN
// command, which carries ATN, ends it.
static void testQuestionMarkInFilename() {
  printf("floppy: '?' in a filename is a wildcard, not the end of the name\n");

  std::string roleName = "01STG";
  roleName.append(5, '\x14');
  roleName += "-ROLE-";
  DirectoryEntry level = {roleName, 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TGGS", {level});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("role.d64", image), "attaching the image failed");

  openByName("01STG???????????", 0xf2); // 16 characters: 5 + 11 wildcards
  CHECK(floppy.lastStatus == 0, "the wildcard name reported status $%02x",
        floppy.lastStatus);
  talkOn(2);
  std::string data = readAll();
  CHECK(data == std::string("\x01\x08HI", 4),
        "the wildcard name loaded %zu bytes, first is $%02x", data.size(),
        data.empty() ? 0 : static_cast<uint8_t>(data[0]));

  floppy.detach();
}

// Writes a file the way the KERNAL does: the name on the SAVE channel (second
// address 1), the data on the same channel in the listening direction, and
// CLOSE. ATN is asserted for the addressing bytes and released for the data.
static void saveWithKernel(const std::string &name, const std::string &data) {
  floppy.setAtn(true);
  floppy.iecout(0x28);
  floppy.iecout(0xf1);
  floppy.setAtn(false);
  for (char c : name) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);

  floppy.iecout(0x28);
  floppy.iecout(0x61);
  floppy.setAtn(false);
  for (char c : data) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);

  floppy.iecout(0x28);
  floppy.iecout(0xe1);
  floppy.iecout(0x3f);
}

// Writes a file on any channel: the open name with its "type,mode" suffix, the
// data in the listening direction, then CLOSE.
static void writeFileOverBus(const std::string &openName, uint8_t channel,
                             const std::string &data) {
  floppy.setAtn(true);
  floppy.iecout(0x28);
  floppy.iecout(static_cast<uint8_t>(0xf0 | channel));
  floppy.setAtn(false);
  for (char c : openName) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);

  floppy.iecout(0x28);
  floppy.iecout(static_cast<uint8_t>(0x60 | channel));
  floppy.setAtn(false);
  for (char c : data) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);

  floppy.iecout(0x28);
  floppy.iecout(static_cast<uint8_t>(0xe0 | channel));
  floppy.iecout(0x3f);
}

// Finds one name in the raw image and returns its directory entry.
static const uint8_t *findImageEntry(const std::vector<uint8_t> &image,
                                     const std::string &name) {
  long dir = d64Offset(18, 1);
  for (int e = 0; e < 8; e++) {
    const uint8_t *entry = &image[dir + e * 32];
    if ((entry[2] & 0x0f) == 0) {
      continue;
    }
    std::string entryName;
    for (int i = 0; i < 16; i++) {
      uint8_t b = entry[5 + i];
      if (b == 160) {
        break;
      }
      entryName.push_back(static_cast<char>(b));
    }
    if (entryName == name) {
      return entry;
    }
  }
  return nullptr;
}

// Follows the chain of a directory entry inside the raw image.
static std::string imageFileData(const std::vector<uint8_t> &image,
                                 const uint8_t *entry) {
  std::string data;
  uint8_t t = entry[3];
  uint8_t s = entry[4];
  for (int guard = 0; (guard < 700) && (t != 0); guard++) {
    long offset = d64Offset(t, s);
    const uint8_t *block = &image[offset];
    uint8_t nextTrack = block[0];
    uint8_t nextSector = block[1];
    int count = (nextTrack == 0) ? (block[1] - 1) : 254;
    if (count > 0) {
      data.append(reinterpret_cast<const char *>(&block[2]), count);
    }
    t = nextTrack;
    s = nextSector;
  }
  return data;
}

// Two files open at the same time keep their own position in the chain.
static void testMultipleOpenFiles() {
  printf("floppy: two files can be read at the same time\n");

  std::vector<uint8_t> payloadA(300);
  std::vector<uint8_t> payloadB(300);
  for (int i = 0; i < 300; i++) {
    payloadA[i] = static_cast<uint8_t>(i);
    payloadB[i] = static_cast<uint8_t>(0x80 + i);
  }
  DirectoryEntry a = {"A", 2, 0, 2};
  DirectoryEntry b = {"B", 4, 0, 2};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {a, b});
  writeFilePayload(image, 2, 0, payloadA);
  writeFilePayload(image, 4, 0, payloadB);
  CHECK(attachImage("multi.d64", image), "attaching the image failed");

  openByName("A", 0xf2);
  openByName("B", 0xf3);
  talkOn(2);
  std::string a1 = readBytes(100);
  talkOn(3);
  std::string b1 = readBytes(200);
  talkOn(2);
  std::string a2 = readBytes(200); // crosses the block boundary
  talkOn(3);
  std::string b2 = readBytes(100); // crosses the block boundary
  CHECK(a1 + a2 == std::string(payloadA.begin(), payloadA.end()),
        "file A read wrong: %zu bytes", a1.size() + a2.size());
  CHECK(b1 + b2 == std::string(payloadB.begin(), payloadB.end()),
        "file B read wrong: %zu bytes", b1.size() + b2.size());

  floppy.detach();
}

// The same file on two channels has two independent read positions.
static void testSameFileTwice() {
  printf("floppy: the same file on two channels reads independently\n");

  std::vector<uint8_t> payload(300);
  for (int i = 0; i < 300; i++) {
    payload[i] = static_cast<uint8_t>(i);
  }
  DirectoryEntry c = {"C", 2, 0, 2};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {c});
  writeFilePayload(image, 2, 0, payload);
  CHECK(attachImage("twice.d64", image), "attaching the image failed");

  openByName("C", 0xf2);
  openByName("C", 0xf3);
  talkOn(2);
  std::string first = readBytes(10);
  talkOn(3);
  std::string other = readBytes(50);
  talkOn(2);
  std::string rest = readAll();
  CHECK(first + rest == std::string(payload.begin(), payload.end()),
        "the first channel read %zu bytes", first.size() + rest.size());
  talkOn(3);
  std::string otherRest = readAll();
  CHECK(other + otherRest == std::string(payload.begin(), payload.end()),
        "the second channel read %zu bytes", other.size() + otherRest.size());

  floppy.detach();
}

// A directory listing stays usable while other files are opened.
static void testDirectoryWhileFileOpen() {
  printf("floppy: a listing stays open while files are opened\n");

  std::vector<uint8_t> payload(300);
  for (int i = 0; i < 300; i++) {
    payload[i] = static_cast<uint8_t>(i);
  }
  DirectoryEntry a = {"A", 2, 0, 2};
  DirectoryEntry b = {"B", 4, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {a, b});
  writeFilePayload(image, 2, 0, payload);
  writeFilePayload(image, 4, 0, {'H', 'I'});
  CHECK(attachImage("diropen.d64", image), "attaching the image failed");

  openByName("A", 0xf2);
  talkOn(2);
  std::string first = readBytes(100);

  // Start the listing, then open two more files, then read it to the end.
  openByName("$", 0xf0);
  talkOn(0);
  std::string listingStart = readBytes(16);
  openByName("B", 0xf3);
  talkOn(0);
  std::string listingRest = readAll();
  std::string listing = listingStart + listingRest;
  CHECK(listing.find("BLOCKS FREE.") != std::string::npos,
        "the listing was cut short by the opens");

  // The file that was being read is still at its own position.
  talkOn(2);
  std::string rest = readAll();
  CHECK(first + rest == std::string(payload.begin(), payload.end()),
        "the open listing disturbed the file read");

  floppy.detach();
}

static void testHostSave() {
  printf("floppy: SAVE without an image writes a .prg\n");

  floppy.detach();
  std::string program("\x01\x08\x0b\x08\x0a\x00\x99\x22\x48\x49\x22\x00\x00",
                      13);
  saveWithKernel("HOST", program);
  talkOn(15);
  CHECK(readErrorChannel() == "00,OK,00,00", "the host save reported an error");

  std::vector<uint8_t> written = readImageFile("host.prg");
  CHECK(std::string(written.begin(), written.end()) == program,
        "host.prg has %zu bytes, want %zu", written.size(), program.size());

  // The direct load reads the file back, including the load address.
  openByName("HOST", 0xf0);
  talkOn(0);
  CHECK(readAll() == program, "the saved .prg does not load back");

  // Saving the same name again replaces the file.
  std::string second("\x01\x08\x00\x00", 4);
  saveWithKernel("HOST", second);
  written = readImageFile("host.prg");
  CHECK(std::string(written.begin(), written.end()) == second,
        "the second host save did not replace the file");

  // A name that cannot become a file and an empty name are errors.
  saveWithKernel("BAD/NAME", "X");
  talkOn(15);
  CHECK(readErrorChannel() == "25,WRITE ERROR,00,00",
        "a host save with a bad name did not report WRITE ERROR");
  saveWithKernel("", "X");
  talkOn(15);
  CHECK(readErrorChannel() == "31,SYNTAX ERROR,00,00",
        "an empty host name did not report SYNTAX ERROR");
}

static void testSave() {
  printf("floppy: a file written by the C64 lands on the image\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("save.d64", image), "attaching the image failed");

  // The four bytes of an empty BASIC program: load address and end marker.
  std::string program("\x01\x08\x00\x00", 4);
  saveWithKernel("SAVED", program);
  talkOn(15);
  CHECK(readErrorChannel() == "00,OK,00,00",
        "the drive reported an error after SAVE");

  // The same file read back through the drive has to match.
  openByName("SAVED", 0xf2);
  talkOn(2);
  std::string readBack = readAll();
  CHECK(readBack == program, "the saved file read back as %zu bytes",
        readBack.size());

  floppy.detach();
  std::vector<uint8_t> written = readImageFile("save.d64");
  const uint8_t *entry = findImageEntry(written, "SAVED");
  CHECK(entry != nullptr, "the directory has no SAVED entry");
  if (entry != nullptr) {
    CHECK((entry[2] & 0x0f) == 2, "the entry is not a PRG: type $%02x",
          entry[2]);
    CHECK(entry[30] == 1, "the entry says %u blocks, want 1", entry[30]);
    CHECK(imageFileData(written, entry) == program,
          "the file chain does not hold the program");
    uint8_t t = entry[3];
    uint8_t s = entry[4];
    uint16_t bamBase = static_cast<uint16_t>(4 + (t - 1) * 4);
    long bam = d64Offset(18, 0);
    bool free = ((written[bam + bamBase + 1 + (s >> 3)] >> (s & 7)) & 1) != 0;
    CHECK(!free, "the block $%02x/$%02x of the file is still marked free", t,
          s);
  }

  // A plain save over an existing name is refused with FILE EXISTS, like a
  // real drive; the old file stays untouched.
  std::vector<uint8_t> big(300);
  for (size_t i = 0; i < big.size(); i++) {
    big[i] = static_cast<uint8_t>(i);
  }
  std::string bigData(big.begin(), big.end());
  CHECK(attachImage("save.d64", written), "re-attaching the image failed");
  saveWithKernel("SAVED", bigData);
  talkOn(15);
  std::string message = readErrorChannel();
  CHECK(message == "63,FILE EXISTS,00,00",
        "saving over an existing file reported \"%s\"", message.c_str());
  openByName("SAVED", 0xf2);
  talkOn(2);
  readBack = readAll();
  CHECK(readBack == program, "the old file was touched: %zu bytes",
        readBack.size());

  // With the "@" prefix the old file is replaced.
  saveWithKernel("@0:SAVED", bigData);
  openByName("SAVED", 0xf2);
  talkOn(2);
  readBack = readAll();
  CHECK(readBack == bigData, "the replaced file has %zu bytes, want 300",
        readBack.size());
  floppy.detach();

  written = readImageFile("save.d64");
  int count = 0;
  long dir = d64Offset(18, 1);
  for (int e = 0; e < 8; e++) {
    const uint8_t *candidate = &written[dir + e * 32];
    if ((candidate[2] & 0x0f) == 0) {
      continue;
    }
    std::string entryName;
    for (int i = 0; i < 16; i++) {
      uint8_t b = candidate[5 + i];
      if (b == 160) {
        break;
      }
      entryName.push_back(static_cast<char>(b));
    }
    if (entryName == "SAVED") {
      count++;
    }
  }
  CHECK(count == 1, "the image has %d SAVED entries, want 1", count);
  entry = findImageEntry(written, "SAVED");
  if (entry != nullptr) {
    CHECK(entry[30] == 2, "300 bytes take %u blocks, want 2", entry[30]);
    CHECK(imageFileData(written, entry) == bigData,
          "the replaced file chain is wrong");
  }
}

static void testOpenWriteModes() {
  printf("floppy: OPEN with a type and mode suffix\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("modes.d64", image), "attaching the image failed");

  // OPEN 2,8,2,"DATA,P,W": writing on a data channel.
  writeFileOverBus("DATA,P,W", 2, "HI");
  CHECK(floppy.lastStatus == 0, "the write open reported $%02x",
        floppy.lastStatus);
  openByName("DATA,P,R", 0xf2); // the suffix must not be part of the name
  talkOn(2);
  CHECK(readAll() == "HI", "the file written with ,P,W reads back wrong");

  // A plain write open over an existing file is refused; with "@" it
  // replaces. The old content must survive the refused open.
  writeFileOverBus("DATA,P,W", 2, "NO");
  talkOn(15);
  std::string message = readErrorChannel();
  CHECK(message == "63,FILE EXISTS,00,00",
        "the second write open reported \"%s\"", message.c_str());
  openByName("DATA,P,R", 0xf2);
  talkOn(2);
  CHECK(readAll() == "HI", "the refused write open touched the file");
  writeFileOverBus("@0:DATA,P,W", 2, "YES");
  openByName("DATA,P,R", 0xf2);
  talkOn(2);
  CHECK(readAll() == "YES", "the write open with @ did not replace the file");

  // OPEN 3,8,3,"SEQ,S,W": a sequential file keeps its type.
  writeFileOverBus("SEQ,S,W", 3, "AB");
  openByName("SEQ,S,R", 0xf3);
  talkOn(3);
  CHECK(readAll() == "AB", "the sequential file reads back wrong");

  // Appending continues the chain, also over a block boundary.
  writeFileOverBus("APP,P,W", 2, std::string(254, 'A'));
  writeFileOverBus("APP,P,A", 2, std::string(10, 'B'));
  openByName("APP", 0xf2);
  talkOn(2);
  std::string appended = readAll();
  CHECK(appended.size() == 264, "the appended file has %zu bytes, want 264",
        appended.size());
  CHECK((appended.substr(0, 254) == std::string(254, 'A')) &&
            (appended.substr(254) == std::string(10, 'B')),
        "the appended file content is wrong");

  floppy.detach();
  std::vector<uint8_t> written = readImageFile("modes.d64");
  const uint8_t *entry = findImageEntry(written, "SEQ");
  CHECK(entry != nullptr, "the directory has no SEQ entry");
  if (entry != nullptr) {
    CHECK(entry[2] == 0x81, "the sequential file has type $%02x, want $81",
          entry[2]);
    CHECK(imageFileData(written, entry) == "AB",
          "the sequential file chain is wrong");
  }
  entry = findImageEntry(written, "APP");
  CHECK(entry != nullptr, "the directory has no APP entry");
  if (entry != nullptr) {
    CHECK(entry[30] == 2, "the appended file takes %u blocks, want 2",
          entry[30]);
    CHECK(imageFileData(written, entry) ==
              (std::string(254, 'A') + std::string(10, 'B')),
          "the appended file chain is wrong");
  }
  int count = 0;
  long dir = d64Offset(18, 1);
  for (int e = 0; e < 8; e++) {
    const uint8_t *candidate = &written[dir + e * 32];
    if ((candidate[2] & 0x0f) == 0) {
      continue;
    }
    std::string entryName;
    for (int i = 0; i < 16; i++) {
      uint8_t b = candidate[5 + i];
      if (b == 160) {
        break;
      }
      entryName.push_back(static_cast<char>(b));
    }
    if (entryName == "APP") {
      count++;
    }
  }
  CHECK(count == 1, "the image has %d APP entries, want 1", count);
}

// Counts the entries in the directory chain of the raw image.
static int countDirectoryEntries(const std::vector<uint8_t> &image) {
  int count = 0;
  uint8_t t = 18;
  uint8_t s = 1;
  for (int guard = 0; (guard < 20) && (t != 0); guard++) {
    const uint8_t *sector = &image[d64Offset(t, s)];
    for (int e = 0; e < 8; e++) {
      if ((sector[e * 32 + 2] & 0x0f) != 0) {
        count++;
      }
    }
    t = sector[0];
    s = sector[1];
  }
  return count;
}

static void testDirectoryExtension() {
  printf("floppy: a full directory gets another sector\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("dirfull.d64", image), "attaching the image failed");

  // Eight entries fill the first directory sector; the ninth has to add a
  // second one.
  for (int i = 0; i < 9; i++) {
    std::string name = "F" + std::to_string(i);
    saveWithKernel(name, "AB");
  }
  talkOn(15);
  CHECK(readErrorChannel() == "00,OK,00,00",
        "a save into the extended directory reported an error");
  floppy.detach();

  std::vector<uint8_t> written = readImageFile("dirfull.d64");
  CHECK(countDirectoryEntries(written) == 9, "the image has %d entries, want 9",
        countDirectoryEntries(written));
  CHECK(written[d64Offset(18, 1)] != 0,
        "the first directory sector has no link to the second one");

  // Replacing a file whose entry is not in the last directory sector: the
  // entry has to be read from its own sector, not from the end of the chain.
  CHECK(attachImage("dirfull.d64", written), "re-attaching the image failed");
  saveWithKernel("@0:F0", "CD");
  openByName("F0", 0xf2);
  talkOn(2);
  CHECK(readAll() == "CD", "the replaced entry in the first sector is wrong");
  floppy.detach();

  written = readImageFile("dirfull.d64");
  CHECK(countDirectoryEntries(written) == 9,
        "after replacing, the image has %d entries, want 9",
        countDirectoryEntries(written));
}

// Reads the BAM bit of a block from the raw image. A set bit means free.
static bool imageBlockFree(const std::vector<uint8_t> &image, int track,
                           int sector) {
  long bam = d64Offset(18, 0);
  uint16_t base = static_cast<uint16_t>(4 + (track - 1) * 4);
  return ((image[bam + base + 1 + (sector >> 3)] >> (sector & 7)) & 1) != 0;
}

// Marks a block as used in the raw image and keeps the track's free count in
// step, the way a freshly written disk image has it.
static void imageSetBlockUsed(std::vector<uint8_t> &image, int track,
                              int sector) {
  long bam = d64Offset(18, 0);
  uint16_t base = static_cast<uint16_t>(4 + (track - 1) * 4);
  uint8_t mask = static_cast<uint8_t>(1 << (sector & 7));
  uint8_t &byte = image[bam + base + 1 + (sector >> 3)];
  if ((byte & mask) != 0) {
    byte &= static_cast<uint8_t>(~mask);
    image[bam + base]--;
  }
}

static int imageTrackFree(const std::vector<uint8_t> &image, int track) {
  return image[d64Offset(18, 0) + 4 + (track - 1) * 4];
}

static void testScratch() {
  printf("floppy: S: scratches files by pattern\n");

  DirectoryEntry hello = {"HELLO", 17, 0, 1};
  DirectoryEntry other = {"OTHER", 17, 1, 1};
  DirectoryEntry third = {"THIRD", 17, 2, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello, other, third});
  writeFilePayload(image, 17, 0, {'H', 'I'});
  writeFilePayload(image, 17, 1, {'B', 'Y', 'E'});
  writeFilePayload(image, 17, 2, {'X'});
  // A written disk has the file blocks marked used; makeImage leaves them
  // free, which would make the BAM checks below meaningless.
  imageSetBlockUsed(image, 17, 0);
  imageSetBlockUsed(image, 17, 1);
  imageSetBlockUsed(image, 17, 2);
  CHECK(attachImage("scratch.d64", image), "attaching the image failed");

  // Two patterns in one command scratch both files.
  std::string status = runCommand("S:HELLO,THIRD");
  CHECK(status == "01,FILES SCRATCHED,02,00", "S:HELLO,THIRD reported \"%s\"",
        status.c_str());
  openByName("HELLO", 0xf2);
  talkOn(15);
  std::string message = readErrorChannel();
  CHECK(message == "62,FILE NOT FOUND,00,00", "HELLO is still there: \"%s\"",
        message.c_str());
  openByName("OTHER", 0xf2);
  talkOn(2);
  CHECK(readAll() == "BYE", "S:HELLO scratched the wrong file");

  // A wildcard matches, and a pattern that matches nothing reports zero.
  status = runCommand("S:OT*");
  CHECK(status == "01,FILES SCRATCHED,01,00", "S:OT* reported \"%s\"",
        status.c_str());
  status = runCommand("S:*");
  CHECK(status == "01,FILES SCRATCHED,00,00", "S:* reported \"%s\"",
        status.c_str());
  status = runCommand("S:");
  CHECK(status == "31,SYNTAX ERROR,00,00", "an empty scratch reported \"%s\"",
        status.c_str());

  floppy.detach();
  std::vector<uint8_t> written = readImageFile("scratch.d64");
  CHECK(countDirectoryEntries(written) == 0,
        "the directory still has %d entries", countDirectoryEntries(written));
  CHECK(imageBlockFree(written, 17, 0) && imageBlockFree(written, 17, 1) &&
            imageBlockFree(written, 17, 2),
        "the blocks of the scratched files are still marked used");
  CHECK(imageTrackFree(written, 17) == 21,
        "track 17 has %d free blocks, want 21", imageTrackFree(written, 17));
}

static void testValidate() {
  printf("floppy: V: rebuilds the BAM\n");

  DirectoryEntry big = {"BIG", 17, 0, 2};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {big});
  std::vector<uint8_t> payload(300);
  for (size_t i = 0; i < payload.size(); i++) {
    payload[i] = static_cast<uint8_t>(i);
  }
  writeFilePayload(image, 17, 0, payload); // two blocks: 17/0 and 17/1
  // A written disk has the file's blocks marked used; makeImage leaves them
  // free.
  imageSetBlockUsed(image, 17, 0);
  imageSetBlockUsed(image, 17, 1);
  CHECK(!imageBlockFree(image, 17, 0) && !imageBlockFree(image, 17, 1),
        "the test image does not mark the file blocks as used");
  CHECK(attachImage("valid.d64", image), "attaching the image failed");

  // Free one of them through the drive, then let V: put it back.
  CHECK(runCommand("B-F: 0 17 0") == "00,OK,00,00", "B-F failed");
  floppy.detach();
  std::vector<uint8_t> written = readImageFile("valid.d64");
  CHECK(imageBlockFree(written, 17, 0),
        "B-F did not free the block of the file");
  CHECK(imageTrackFree(written, 17) == 20,
        "track 17 has %d free blocks after B-F, want 20",
        imageTrackFree(written, 17));

  CHECK(attachImage("valid.d64", written), "re-attaching the image failed");
  std::string status = runCommand("V:");
  CHECK(status == "00,OK,00,00", "V: reported \"%s\"", status.c_str());
  floppy.detach();

  written = readImageFile("valid.d64");
  CHECK(!imageBlockFree(written, 17, 0) && !imageBlockFree(written, 17, 1),
        "V: did not mark the blocks of the file as used");
  CHECK(!imageBlockFree(written, 18, 0) && !imageBlockFree(written, 18, 1),
        "V: did not mark the BAM and the directory sector as used");
  CHECK(imageBlockFree(written, 1, 0), "V: marked an unused block as used");
  CHECK(imageTrackFree(written, 17) == 19,
        "track 17 has %d free blocks after V:, want 19",
        imageTrackFree(written, 17));
  CHECK(imageTrackFree(written, 18) == 17,
        "track 18 has %d free blocks after V:, want 17",
        imageTrackFree(written, 18));
  CHECK(imageTrackFree(written, 1) == 21,
        "track 1 has %d free blocks after V:, want 21",
        imageTrackFree(written, 1));

  // The name and ID area of the BAM sector must survive the rebuild.
  long bam = d64Offset(18, 0);
  std::string diskName(reinterpret_cast<const char *>(&written[bam + 0x90]), 8);
  CHECK(diskName == "TESTDISK", "V: changed the disk name to \"%s\"",
        diskName.c_str());
  CHECK(written[bam + 2] == 'A' && written[bam + 0] == 18 &&
            written[bam + 1] == 1,
        "V: changed the BAM header");
}

// Follows the BASIC line links of a directory listing, the way LIST does: the
// first two bytes are the load address, every line starts with a link to the
// next one. Returns the line numbers, which carry the block counts.
static std::vector<uint16_t> listingLineNumbers(const std::string &listing) {
  std::vector<uint16_t> numbers;
  if (listing.size() < 4) {
    return numbers;
  }
  std::vector<uint8_t> mem(0x10000, 0);
  for (size_t i = 2; i < listing.size(); i++) {
    mem[0x0801 + (i - 2)] = static_cast<uint8_t>(listing[i]);
  }
  uint16_t ptr = 0x0801;
  for (int guard = 0; (guard < 20) && (ptr != 0); guard++) {
    uint16_t next = mem[ptr] | (mem[ptr + 1] << 8);
    if (next == 0) {
      break; // this is the end marker, not a line
    }
    numbers.push_back(mem[ptr + 2] | (mem[ptr + 3] << 8));
    ptr = next;
  }
  return numbers;
}

static void testNewDisk() {
  printf("floppy: N: formats a disk\n");

  DirectoryEntry hello = {"HELLO", 2, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "OLDDISK", {hello});
  writeFilePayload(image, 2, 0, {'K', 'E', 'E', 'P'});
  CHECK(attachImage("format.d64", image), "attaching the image failed");

  std::string status = runCommand("N:NEWDISK,XY");
  CHECK(status == "00,OK,00,00", "N: reported \"%s\"", status.c_str());

  // The drive already shows the new name and ID and a clean disk.
  openByName("$", 0xf0);
  talkOn(0);
  std::string listing = readAll();
  CHECK(listing.find("NEWDISK") != std::string::npos,
        "the listing does not show the new disk name");
  CHECK(listing.find("XY") != std::string::npos,
        "the listing does not show the new disk ID");
  size_t at = listing.find("BLOCKS FREE.");
  CHECK(at >= 2, "the listing has no free block line");
  if (at >= 2) {
    int free = static_cast<uint8_t>(listing[at - 2]) |
               (static_cast<uint8_t>(listing[at - 1]) << 8);
    CHECK(free == 664, "the new disk has %d free blocks, want 664", free);
  }
  // LIST follows the line links: header first, then the free line.
  std::vector<uint16_t> lineNumbers = listingLineNumbers(listing);
  CHECK(lineNumbers.size() == 2, "the listing has %zu BASIC lines, want 2",
        lineNumbers.size());
  if (lineNumbers.size() == 2) {
    CHECK(lineNumbers[0] == 0, "the header line number is %u, want 0",
          lineNumbers[0]);
    CHECK(lineNumbers[1] == 664, "the free line number is %u, want 664",
          lineNumbers[1]);
  }

  floppy.detach();
  std::vector<uint8_t> written = readImageFile("format.d64");
  long bam = d64Offset(18, 0);
  CHECK(written[bam + 0] == 18 && written[bam + 1] == 1,
        "the BAM does not point at the first directory sector");
  CHECK(std::string(reinterpret_cast<const char *>(&written[bam + 0x90]), 7) ==
            "NEWDISK",
        "the disk name is wrong");
  CHECK(written[bam + 0xa2] == 'X' && written[bam + 0xa3] == 'Y',
        "the disk ID is wrong");
  CHECK(written[bam + 0xa5] == '2' && written[bam + 0xa6] == 'A',
        "the DOS type is wrong");
  CHECK(countDirectoryEntries(written) == 0,
        "the formatted disk still has directory entries");
  CHECK(imageTrackFree(written, 1) == 21 && imageTrackFree(written, 35) == 17,
        "the free counts of the new BAM are wrong");
  CHECK(imageBlockFree(written, 1, 0) && imageBlockFree(written, 35, 16),
        "the new BAM does not mark the blocks as free");
  bool zeroed = true;
  long oldBlock = d64Offset(2, 0);
  for (int i = 0; i < 256; i++) {
    if (written[oldBlock + i] != 0) {
      zeroed = false;
    }
  }
  CHECK(zeroed, "the low level format left old data behind");

  // Without an ID only the metadata is rewritten; the old data stays.
  image = makeImage(35, "OLDDISK", {hello});
  writeFilePayload(image, 2, 0, {'K', 'E', 'E', 'P'});
  CHECK(attachImage("quick.d64", image), "attaching the image failed");
  status = runCommand("N:QUICK");
  CHECK(status == "00,OK,00,00", "a quick format reported \"%s\"",
        status.c_str());
  status = runCommand("N:");
  CHECK(status == "31,SYNTAX ERROR,00,00", "N: without a name reported \"%s\"",
        status.c_str());
  floppy.detach();
  written = readImageFile("quick.d64");
  bam = d64Offset(18, 0);
  CHECK(std::string(reinterpret_cast<const char *>(&written[bam + 0x90]), 5) ==
            "QUICK",
        "the quick format did not set the disk name");
  CHECK(written[bam + 0xa2] == '0' && written[bam + 0xa3] == '0',
        "the quick format did not keep the old disk ID");
  CHECK(countDirectoryEntries(written) == 0,
        "the quick format left directory entries");
  CHECK(written[d64Offset(2, 0) + 2] == 'K',
        "the quick format erased the data");
}

static void testInitialize() {
  printf("floppy: I: reads the disk metadata again\n");

  std::vector<uint8_t> image = makeImage(35, "ORIG", {});
  CHECK(attachImage("init.d64", image), "attaching the image failed");
  openByName("$", 0xf0);
  talkOn(0);
  std::string listing = readAll();
  CHECK(listing.find("ORIG") != std::string::npos,
        "the listing does not show the old disk name");

  // Change the disk name behind the drive's back, then let I: re-read it.
  std::vector<uint8_t> changed = image;
  long bam = d64Offset(18, 0);
  std::memset(&changed[bam + 0x90], 0xa0, 16);
  std::memcpy(&changed[bam + 0x90], "CHANGED", 7);
  CHECK(writeFile(Config::PATH + std::string("init.d64"), changed),
        "writing the changed image failed");
  std::string status = runCommand("I:");
  CHECK(status == "00,OK,00,00", "I: reported \"%s\"", status.c_str());
  openByName("$", 0xf0);
  talkOn(0);
  listing = readAll();
  CHECK(listing.find("CHANGED") != std::string::npos,
        "I: did not read the changed disk name");
  floppy.detach();

  status = runCommand("I:");
  CHECK(status == "74,DRIVE NOT READY,00,00",
        "I: without a disk reported \"%s\"", status.c_str());
}

static void testFortyTrack() {
  printf("floppy: a 40 track image keeps its name and writes on 35 tracks\n");

  std::vector<uint8_t> image = makeImage(40, "BIGDISK", {});
  CHECK(attachImage("forty.d64", image), "attaching the image failed");
  saveWithKernel("FORTY", "AB");
  openByName("FORTY", 0xf2);
  talkOn(2);
  CHECK(readAll() == "AB", "the file on the 40 track image reads back wrong");

  // The listing counts the 35 standard tracks, not the bytes of the name.
  openByName("$", 0xf0);
  talkOn(0);
  std::string listing = readAll();
  size_t at = listing.find("BLOCKS FREE.");
  CHECK(at >= 2, "the 40 track listing has no free block line");
  if (at >= 2) {
    int free = static_cast<uint8_t>(listing[at - 2]) |
               (static_cast<uint8_t>(listing[at - 1]) << 8);
    CHECK(free == 663, "the 40 track image lists %d free blocks, want 663",
          free);
  }
  floppy.detach();

  std::vector<uint8_t> written = readImageFile("forty.d64");
  long bam = d64Offset(18, 0);
  std::string diskName(reinterpret_cast<const char *>(&written[bam + 0x90]), 7);
  CHECK(diskName == "BIGDISK", "the save changed the disk name to \"%s\"",
        diskName.c_str());
  const uint8_t *entry = findImageEntry(written, "FORTY");
  CHECK(entry != nullptr, "the directory has no FORTY entry");
  if (entry != nullptr) {
    CHECK(entry[3] <= 35, "the file starts on track %u, want at most 35",
          entry[3]);
  }
  CHECK(imageTrackFree(written, 1) == 21, "track 1 has %d free blocks, want 21",
        imageTrackFree(written, 1));
}

static void testBufferData() {
  printf("floppy: the C64 can fill a block channel with data\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("data.d64", image), "attaching the image failed");

  openByName("#", 0xf7);
  CHECK(runCommand("B-P: 7 0") == "00,OK,00,00", "B-P failed");

  // LISTEN and SECOND with ATN, the data bytes with ATN released, then
  // UNLISTEN, the way the KERNAL drives the serial bus.
  floppy.setAtn(true);
  floppy.iecout(0x28);
  floppy.iecout(0x67);
  floppy.setAtn(false);
  for (char c : std::string("TEST")) {
    floppy.iecout(static_cast<uint8_t>(c));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);

  CHECK(runCommand("U2: 7 0 5 0") == "00,OK,00,00", "U2 failed");

  floppy.detach();
  std::vector<uint8_t> written = readImageFile("data.d64");
  long at = d64Offset(5, 0);
  if (written.size() > static_cast<size_t>(at) + 4) {
    CHECK(written[at] == 'T' && written[at + 1] == 'E' &&
              written[at + 2] == 'S' && written[at + 3] == 'T',
          "the data bytes did not reach the sector: %02x %02x %02x %02x",
          written[at], written[at + 1], written[at + 2], written[at + 3]);
  } else {
    CHECK(false, "the image is too short to hold the written block");
  }
}

static void testBlockBufferWrap() {
  printf("floppy: a block channel pointer wraps after 256 bytes\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("wrap.d64", image), "attaching the image failed");

  openByName("#", 0xf2);
  CHECK(runCommand("B-P: 2 0") == "00,OK,00,00", "B-P 0 failed");

  // 300 bytes: the first 256 fill the buffer, the last 44 wrap around and
  // overwrite the start instead of being dropped.
  floppy.setAtn(true);
  floppy.iecout(0x28);
  floppy.iecout(0x62);
  floppy.setAtn(false);
  for (int i = 0; i < 256; i++) {
    floppy.iecout('A');
  }
  for (int i = 0; i < 44; i++) {
    floppy.iecout('B');
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);
  CHECK(runCommand("U2: 2 0 5 1") == "00,OK,00,00", "U2 failed");

  // B-W after the wrap writes the whole buffer as the block, with the
  // pointer (44) in its first byte and the last written bytes right behind.
  CHECK(runCommand("B-W: 2 0 5 3") == "00,OK,00,00", "B-W failed");

  // A pointer near the end wraps in the middle of the data.
  CHECK(runCommand("B-P: 2 250") == "00,OK,00,00", "B-P 250 failed");
  floppy.setAtn(true);
  floppy.iecout(0x28);
  floppy.iecout(0x62);
  floppy.setAtn(false);
  for (int i = 0; i < 10; i++) {
    floppy.iecout(static_cast<uint8_t>('a' + i));
  }
  floppy.setAtn(true);
  floppy.iecout(0x3f);
  CHECK(runCommand("U2: 2 0 5 2") == "00,OK,00,00", "U2 failed");

  floppy.detach();
  std::vector<uint8_t> written = readImageFile("wrap.d64");
  long at = d64Offset(5, 1);
  bool start = true;
  bool rest = true;
  for (int i = 0; i < 44; i++) {
    if (written[at + i] != 'B') {
      start = false;
    }
  }
  for (int i = 44; i < 256; i++) {
    if (written[at + i] != 'A') {
      rest = false;
    }
  }
  CHECK(start, "the last 44 bytes did not wrap to the start of the buffer");
  CHECK(rest, "the first 256 bytes are not in the block");

  // B-W stores the pointer in byte 0 and the wrapped buffer as the block.
  long at3 = d64Offset(5, 3);
  CHECK(written[at3] == 44, "B-W stored the pointer %u, want 44", written[at3]);
  bool bwRing = true;
  for (int i = 1; i < 44; i++) {
    if (written[at3 + i] != 'B') {
      bwRing = false;
    }
  }
  for (int i = 44; i < 256; i++) {
    if (written[at3 + i] != 'A') {
      bwRing = false;
    }
  }
  CHECK(bwRing, "B-W did not write the wrapped buffer as the block");

  long at2 = d64Offset(5, 2);
  bool tail = true;
  bool head = true;
  for (int i = 0; i < 6; i++) {
    if (written[at2 + 250 + i] != static_cast<uint8_t>('a' + i)) {
      tail = false;
    }
  }
  for (int i = 0; i < 4; i++) {
    if (written[at2 + i] != static_cast<uint8_t>('g' + i)) {
      head = false;
    }
  }
  CHECK(tail, "the bytes before the wrap are wrong");
  CHECK(head, "the bytes after the wrap did not reach the start");
}

static void testBlockReadWrite() {
  printf("floppy: U1 and U2 move whole blocks\n");

  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("block.d64", image), "attaching the image failed");

  openByName("#", 0xf3);
  std::string status = runCommand("U1: 3 0 1 0");
  CHECK(status == "00,OK,00,00", "U1 reported \"%s\"", status.c_str());

  talkOn(3);
  std::string block = readAll();
  CHECK(block.size() == 256, "U1 delivered %zu bytes, want 256", block.size());
  if (block.size() == 256) {
    CHECK(static_cast<uint8_t>(block[0]) == 0x00 &&
              static_cast<uint8_t>(block[1]) == 0x05 &&
              static_cast<uint8_t>(block[2]) == 0x01 &&
              static_cast<uint8_t>(block[3]) == 0x08 &&
              static_cast<uint8_t>(block[4]) == 'H' &&
              static_cast<uint8_t>(block[5]) == 'I',
          "the block content is wrong");
  }

  status = runCommand("U2: 3 0 1 1");
  CHECK(status == "00,OK,00,00", "U2 reported \"%s\"", status.c_str());

  status = runCommand("U1: 3 0 99 0");
  CHECK(status == "66,ILLEGAL TRACK OR SECTOR,99,00",
        "U1 with a bad track reported \"%s\"", status.c_str());

  floppy.detach();

  // The image was opened read/write, so the block has to be there now.
  std::vector<uint8_t> written = readImageFile("block.d64");
  if (written.size() > static_cast<size_t>(d64Offset(1, 1)) + 256) {
    bool same = true;
    for (int i = 0; i < 256; i++) {
      if (written[d64Offset(1, 1) + i] != static_cast<uint8_t>(block[i])) {
        same = false;
      }
    }
    CHECK(same, "the block written by U2 differs from the one read by U1");
  } else {
    CHECK(false, "the image is too short to hold the written block");
  }
}

static void testBlockReadWriteCommands() {
  printf("floppy: B-R, B-P and B-W use the block pointer\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  long sector = d64Offset(2, 0);
  image[sector] = 20; // number of valid bytes
  for (int i = 1; i < 20; i++) {
    image[sector + i] = static_cast<uint8_t>(0x40 + i);
  }
  image[sector + 100] = 0x77; // proves that the whole buffer is written
  CHECK(attachImage("brw.d64", image), "attaching the image failed");

  openByName("#", 0xf2);
  std::string status = runCommand("B-R: 2 0 2 0");
  CHECK(status == "00,OK,00,00", "B-R reported \"%s\"", status.c_str());

  // B-R puts the pointer on the first data byte and reads up to the count.
  talkOn(2);
  std::string data = readAll();
  CHECK(data.size() == 19, "B-R delivered %zu bytes, want 19", data.size());
  bool same = data.size() == 19;
  for (size_t i = 0; same && i < data.size(); i++) {
    same = static_cast<uint8_t>(data[i]) == static_cast<uint8_t>(0x40 + i + 1);
  }
  CHECK(same, "the bytes B-R delivered are wrong");

  status = runCommand("B-P: 2 5");
  CHECK(status == "00,OK,00,00", "B-P reported \"%s\"", status.c_str());

  status = runCommand("B-W: 2 0 2 1");
  CHECK(status == "00,OK,00,00", "B-W reported \"%s\"", status.c_str());

  floppy.detach();

  std::vector<uint8_t> written = readImageFile("brw.d64");
  long target = d64Offset(2, 1);
  if (written.size() > static_cast<size_t>(target) + 256) {
    CHECK(written[target] == 5, "B-W stored the pointer %u, want 5",
          written[target]);
    CHECK(written[target + 1] == 0x41 && written[target + 2] == 0x42 &&
              written[target + 3] == 0x43 && written[target + 4] == 0x44,
          "B-W stored the wrong payload bytes");
    // B-W writes the whole buffer, not just the valid bytes.
    CHECK(written[target + 5] == 0x45, "B-W lost the rest of the buffer");
    CHECK(written[target + 100] == 0x77, "B-W did not write the whole buffer");
  } else {
    CHECK(false, "the image is too short to hold the written block");
  }
}

static void testBlockAvailability() {
  printf("floppy: B-A and B-F change the BAM\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("bam.d64", image), "attaching the image failed");

  // 664 free blocks on an empty 35 track disk.
  openByName("$", 0xf0);
  talkOn(0);
  std::string listing = readAll();
  size_t at = listing.find("BLOCKS FREE.");
  CHECK(at != std::string::npos, "the free block line is missing");
  int freeBefore = 0;
  if (at >= 2) {
    freeBefore = static_cast<uint8_t>(listing[at - 2]) |
                 (static_cast<uint8_t>(listing[at - 1]) << 8);
  }
  CHECK(freeBefore == 664, "the listing shows %d free blocks, want 664",
        freeBefore);

  std::string status = runCommand("B-A: 0 17 3");
  CHECK(status == "00,OK,00,00", "B-A reported \"%s\"", status.c_str());

  // The same block again: NO BLOCK with the next free block.
  status = runCommand("B-A: 0 17 3");
  CHECK(status == "65,NO BLOCK,17,04", "the second B-A reported \"%s\"",
        status.c_str());

  // One block less.
  openByName("$", 0xf0);
  talkOn(0);
  listing = readAll();
  at = listing.find("BLOCKS FREE.");
  int freeAfterAlloc = 0;
  if (at >= 2) {
    freeAfterAlloc = static_cast<uint8_t>(listing[at - 2]) |
                     (static_cast<uint8_t>(listing[at - 1]) << 8);
  }
  CHECK(freeAfterAlloc == freeBefore - 1,
        "after B-A the listing shows %d blocks, want %d", freeAfterAlloc,
        freeBefore - 1);

  status = runCommand("B-F: 0 17 3");
  CHECK(status == "00,OK,00,00", "B-F reported \"%s\"", status.c_str());

  openByName("$", 0xf0);
  talkOn(0);
  listing = readAll();
  at = listing.find("BLOCKS FREE.");
  int freeAfterFree = 0;
  if (at >= 2) {
    freeAfterFree = static_cast<uint8_t>(listing[at - 2]) |
                    (static_cast<uint8_t>(listing[at - 1]) << 8);
  }
  CHECK(freeAfterFree == freeBefore,
        "after B-F the listing shows %d blocks, "
        "want %d",
        freeAfterFree, freeBefore);

  // A B-F on a block that is already free is harmless.
  status = runCommand("B-F: 0 17 3");
  CHECK(status == "00,OK,00,00", "a second B-F reported \"%s\"",
        status.c_str());

  std::string bamWithCR = "B-A: 0 17 3";
  bamWithCR += static_cast<char>(0x0d);
  CHECK(runCommand(bamWithCR) == "00,OK,00,00",
        "B-A with a carriage return failed");
  CHECK(runCommand("B-F: 0 17 3") == "00,OK,00,00", "B-F after it failed");

  status = runCommand("B-A: 0 99 0");
  CHECK(status == "66,ILLEGAL TRACK OR SECTOR,99,00",
        "B-A on track 99 reported \"%s\"", status.c_str());

  floppy.detach();
}

static void testMemoryCommands() {
  printf("floppy: M-W writes and M-R reads drive memory\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("mem.d64", image), "attaching the image failed");

  std::string write = "M-W";
  write += static_cast<char>(0x00); // address
  write += static_cast<char>(0x03);
  write += static_cast<char>(0x04); // count
  write += "TEST";
  std::string status = runCommand(write);
  CHECK(status == "00,OK,00,00", "M-W reported \"%s\"", status.c_str());

  std::string read = "M-R";
  read += static_cast<char>(0x00);
  read += static_cast<char>(0x03);
  read += static_cast<char>(0x04);
  openByName(read, 0x6f);
  talkOn(15);
  std::string data = readBytes(4);
  CHECK(data == "TEST", "M-R returned \"%s\", want TEST", data.c_str());

  // Without a count the memory read returns a single byte.
  read = "M-R";
  read += static_cast<char>(0x00);
  read += static_cast<char>(0x03);
  openByName(read, 0x6f);
  talkOn(15);
  data = readBytes(1);
  CHECK(data == "T", "M-R without a count returned \"%s\", want T",
        data.c_str());

  // Once the data the command produced is used up, the drive reports end of
  // data. It must not hand out a byte from behind the buffer.
  uint8_t extra = floppy.iecin();
  CHECK(floppy.lastStatus == 0x40,
        "the read after M-R returned $%02x with status $%02x, want EOI", extra,
        floppy.lastStatus);

  // Even with a file open the end of a memory read is the end of the data:
  // the drive must not hand out the next block of that file on channel 15.
  DirectoryEntry hello = {"HELLO", 1, 0, 1};
  image = makeImage(35, "TESTDISK", {hello});
  writeFilePayload(image, 1, 0, {0x01, 0x08, 'H', 'I'});
  CHECK(attachImage("memfile.d64", image), "attaching the image failed");
  openByName("HELLO", 0xf2); // opening a file uses buffer 0 for the directory
  openByName(write, 0x6f);   // put TEST back into $0300
  read = "M-R";
  read += static_cast<char>(0x00);
  read += static_cast<char>(0x03);
  openByName(read, 0x6f);
  talkOn(15);
  data = readBytes(1);
  CHECK(data == "T", "M-R with an open file returned \"%s\", want T",
        data.c_str());
  extra = floppy.iecin();
  CHECK(floppy.lastStatus == 0x40,
        "the read after M-R with an open file returned $%02x with status "
        "$%02x, want EOI",
        extra, floppy.lastStatus);

  floppy.detach();
}

static void testSyntaxErrors() {
  printf("floppy: unknown and malformed commands answer with SYNTAX ERROR\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("syntax.d64", image), "attaching the image failed");

  CHECK(runCommand("X-FOO") == "31,SYNTAX ERROR,00,00",
        "an unknown command was not rejected");
  CHECK(runCommand("U1 1") == "31,SYNTAX ERROR,00,00",
        "an incomplete U1 was not rejected");
  CHECK(runCommand("B-P") == "31,SYNTAX ERROR,00,00",
        "an incomplete B-P was not rejected");
  CHECK(runCommand("M-W") == "31,SYNTAX ERROR,00,00",
        "an incomplete M-W was not rejected");
  CHECK(runCommand("B-A") == "31,SYNTAX ERROR,00,00",
        "an incomplete B-A was not rejected");

  floppy.detach();
}

static void testUserCommands() {
  printf("floppy: user commands run code in the user buffer\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("user.d64", image), "attaching the image failed");

  // lda #$41 : sta $0333 : rts, at $0500 where U3 jumps to.
  std::string upload = "M-W";
  upload += static_cast<char>(0x00);
  upload += static_cast<char>(0x05);
  upload += static_cast<char>(6);
  upload += static_cast<char>(0xa9);
  upload += static_cast<char>(0x41);
  upload += static_cast<char>(0x8d);
  upload += static_cast<char>(0x33);
  upload += static_cast<char>(0x03);
  upload += static_cast<char>(0x60);
  CHECK(runCommand(upload) == "00,OK,00,00", "the upload failed");

  CHECK(runCommand("U3") == "00,OK,00,00", "U3 failed");
  CHECK(floppy.getMem(0x0333) == 0x41, "$0333 holds $%02x after U3, want $41",
        floppy.getMem(0x0333));

  // UC is the same command under its other name.
  CHECK(runCommand("UC") == "00,OK,00,00", "UC failed");
  CHECK(floppy.getMem(0x0333) == 0x41, "$0333 holds $%02x after UC",
        floppy.getMem(0x0333));

  // lda #$48 : sta $0333 : rts, at $050f where U8 and UH jump to.
  upload = "M-W";
  upload += static_cast<char>(0x0f);
  upload += static_cast<char>(0x05);
  upload += static_cast<char>(6);
  upload += static_cast<char>(0xa9);
  upload += static_cast<char>(0x48);
  upload += static_cast<char>(0x8d);
  upload += static_cast<char>(0x33);
  upload += static_cast<char>(0x03);
  upload += static_cast<char>(0x60);
  CHECK(runCommand(upload) == "00,OK,00,00", "the second upload failed");

  CHECK(runCommand("U8") == "00,OK,00,00", "U8 failed");
  CHECK(floppy.getMem(0x0333) == 0x48, "$0333 holds $%02x after U8, want $48",
        floppy.getMem(0x0333));
  CHECK(runCommand("UH") == "00,OK,00,00", "UH failed");
  CHECK(floppy.getMem(0x0333) == 0x48, "$0333 holds $%02x after UH",
        floppy.getMem(0x0333));

  // Commands may end with a carriage return instead of the end of the byte
  // stream, which is how the loader of a certain game sends them.
  std::string withCR = "U3";
  withCR += static_cast<char>(0x0d);
  CHECK(runCommand(withCR) == "00,OK,00,00",
        "U3 with a carriage return failed");
  CHECK(floppy.getMem(0x0333) == 0x41,
        "$0333 holds $%02x after U3 with a CR, want $41",
        floppy.getMem(0x0333));
  CHECK(runCommand("U8\r") == "00,OK,00,00", "U8 with a CR failed");
  CHECK(floppy.getMem(0x0333) == 0x48,
        "$0333 holds $%02x after U8 with a CR, want $48",
        floppy.getMem(0x0333));

  // An empty user buffer is a BRK, which has to end at once.
  CHECK(runCommand("U7") == "00,OK,00,00", "U7 on an empty buffer failed");

  floppy.detach();
}

static void testLongRunningUserCode() {
  printf("floppy: user code may run for a long time\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("loop.d64", image), "attaching the image failed");

  // ldy #$ff : ldx #$ff : dex : bne dex : dey : bne ldx : lda #$42 :
  // sta $0333 : rts, about 130000 instructions.
  const uint8_t code[] = {0xa0, 0xff, 0xa2, 0xff, 0xca, 0xd0, 0xfd, 0x88,
                          0xd0, 0xf8, 0xa9, 0x42, 0x8d, 0x33, 0x03, 0x60};
  std::string upload = "M-W";
  upload += static_cast<char>(0x00);
  upload += static_cast<char>(0x05);
  upload += static_cast<char>(sizeof(code));
  for (uint8_t byte : code) {
    upload += static_cast<char>(byte);
  }
  CHECK(runCommand(upload) == "00,OK,00,00", "the upload failed");

  // Clear the marker first, other tests wrote to the same cell.
  std::string clear = "M-W";
  clear += static_cast<char>(0x33);
  clear += static_cast<char>(0x03);
  clear += static_cast<char>(0x01);
  clear += static_cast<char>(0x00);
  CHECK(runCommand(clear) == "00,OK,00,00", "clearing the marker failed");

  CHECK(runCommand("U3") == "00,OK,00,00", "U3 failed");
  CHECK(floppy.getMem(0x0333) == 0x42,
        "$0333 holds $%02x, want $42, so the routine was cut off",
        floppy.getMem(0x0333));

  floppy.detach();
}

static void testUserCodeNeedsHardware() {
  printf("floppy: user code that needs the drive hardware is stopped\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("hw.d64", image), "attaching the image failed");

  // bit $1800 : beq $0500 : lda #$42 : sta $0333 : rts
  // BIT waits for the VIA1 byte ready flag, which this drive cannot produce.
  const uint8_t wait[] = {0x2c, 0x00, 0x18, 0xf0, 0xfb, 0xa9,
                          0x42, 0x8d, 0x33, 0x03, 0x60};
  std::string upload = "M-W";
  upload += static_cast<char>(0x00);
  upload += static_cast<char>(0x05);
  upload += static_cast<char>(sizeof(wait));
  for (uint8_t byte : wait) {
    upload += static_cast<char>(byte);
  }
  CHECK(runCommand(upload) == "00,OK,00,00", "the upload failed");

  std::string clear = "M-W";
  clear += static_cast<char>(0x33);
  clear += static_cast<char>(0x03);
  clear += static_cast<char>(0x01);
  clear += static_cast<char>(0x00);
  CHECK(runCommand(clear) == "00,OK,00,00", "clearing the marker failed");

  CHECK(runCommand("U3") == "74,DRIVE NOT READY,00,00",
        "U3 on hardware dependent code did not report DRIVE NOT READY");
  CHECK(floppy.lastUserCodeIo == 0x1800,
        "the drive reported hardware address $%04x, want $1800",
        floppy.lastUserCodeIo);
  CHECK(floppy.lastUserCodeInstructions < 50,
        "the routine ran %u instructions before giving up, want only a few",
        floppy.lastUserCodeInstructions);
  CHECK(floppy.getMem(0x0333) == 0x00,
        "the routine continued after the wait, $0333 holds $%02x",
        floppy.getMem(0x0333));

  // The serial bus port at $1c00 is not emulated either.
  const uint8_t serial[] = {0xad, 0x01, 0x1c, 0x60}; // lda $1c01 : rts
  upload = "M-W";
  upload += static_cast<char>(0x00);
  upload += static_cast<char>(0x05);
  upload += static_cast<char>(sizeof(serial));
  for (uint8_t byte : serial) {
    upload += static_cast<char>(byte);
  }
  CHECK(runCommand(upload) == "00,OK,00,00", "the second upload failed");
  CHECK(runCommand("U3") == "74,DRIVE NOT READY,00,00",
        "U3 on the serial port did not report DRIVE NOT READY");
  CHECK(floppy.lastUserCodeIo == 0x1c01,
        "the drive reported hardware address $%04x, want $1c01",
        floppy.lastUserCodeIo);

  // Code that never returns and does not touch the hardware runs into the
  // budget and reports the same error.
  const uint8_t forever[] = {0x4c, 0x00, 0x05}; // jmp $0500
  upload = "M-W";
  upload += static_cast<char>(0x00);
  upload += static_cast<char>(0x05);
  upload += static_cast<char>(sizeof(forever));
  for (uint8_t byte : forever) {
    upload += static_cast<char>(byte);
  }
  CHECK(runCommand(upload) == "00,OK,00,00", "the third upload failed");
  CHECK(runCommand("U3") == "74,DRIVE NOT READY,00,00",
        "U3 on an endless loop did not report DRIVE NOT READY");
  CHECK(floppy.lastUserCodeIo == 0x0000,
        "the endless loop reported hardware address $%04x",
        floppy.lastUserCodeIo);
  CHECK(floppy.lastUserCodeInstructions > 1000000,
        "the endless loop only ran %u instructions, so the budget did not "
        "apply",
        floppy.lastUserCodeInstructions);

  floppy.detach();
}

static void testResetCommands() {
  printf("floppy: the reset commands report the power-on message\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("reset.d64", image), "attaching the image failed");

  // Open a block channel so that the reset has something to close.
  openByName("#", 0xf2);

  CHECK(runCommand("U9") == "73,CBM DOS V2.6 1541,00,00",
        "U9 did not report the power-on message");
  CHECK(floppy.d64attached, "the reset detached the disk");

  // The channel is gone, the disk still lists.
  talkOn(2);
  floppy.iecin();
  CHECK(floppy.lastStatus == 0x42,
        "the reset left a channel open, status $%02x", floppy.lastStatus);

  openByName("$", 0xf0);
  talkOn(0);
  std::string listing = readAll();
  CHECK(listing.find("TESTDISK") != std::string::npos,
        "the disk is gone after the reset");

  CHECK(runCommand("UJ") == "73,CBM DOS V2.6 1541,00,00",
        "UJ did not report the power-on message");
  CHECK(runCommand("U:") == "73,CBM DOS V2.6 1541,00,00",
        "U: did not report the power-on message");
  CHECK(runCommand("UI") == "73,CBM DOS V2.6 1541,00,00",
        "UI did not report the power-on message");

  CHECK(runCommand("U0") == "00,OK,00,00", "U0 failed");
  CHECK(runCommand("UI+") == "00,OK,00,00", "UI+ failed");
  CHECK(runCommand("UI-") == "00,OK,00,00", "UI- failed");
  CHECK(runCommand("U+") == "00,OK,00,00", "U+ failed");
  CHECK(runCommand("U-") == "00,OK,00,00", "U- failed");
  std::string resetWithCR = "UJ";
  resetWithCR += static_cast<char>(0x0d);
  CHECK(runCommand(resetWithCR) == "73,CBM DOS V2.6 1541,00,00",
        "UJ with a carriage return failed");

  floppy.detach();
}

static void testWriteProtect() {
  printf("floppy: a read-only image answers WRITE PROTECT ON\n");

  std::vector<uint8_t> image = makeImage(35, "TESTDISK", {});
  CHECK(attachImage("ro.d64", image), "attaching the image failed");
  floppy.detach();

  std::string path = Config::PATH + std::string("ro.d64");
  chmod(path.c_str(), 0444);
  if (geteuid() == 0) {
    printf("  (running as root, a read-only file is still writable)\n");
    chmod(path.c_str(), 0644);
    return;
  }

  CHECK(floppy.attach("ro.d64"), "attaching the read-only image failed");
  openByName("#", 0xf2);
  std::string status = runCommand("U2: 2 0 1 1");
  CHECK(status == "26,WRITE PROTECT ON,00,00",
        "writing to a read-only image reported \"%s\"", status.c_str());

  // Reading still works.
  status = runCommand("U1: 2 0 1 0");
  CHECK(status == "00,OK,00,00", "reading from it reported \"%s\"",
        status.c_str());

  // A SAVE is refused as well.
  saveWithKernel("RO", "AB");
  talkOn(15);
  std::string message = readErrorChannel();
  CHECK(message == "26,WRITE PROTECT ON,00,00",
        "SAVE to a read-only image reported \"%s\"", message.c_str());

  // S: and V: change the image too.
  message = runCommand("S:*");
  CHECK(message == "26,WRITE PROTECT ON,00,00",
        "S: on a read-only image reported \"%s\"", message.c_str());
  message = runCommand("V:");
  CHECK(message == "26,WRITE PROTECT ON,00,00",
        "V: on a read-only image reported \"%s\"", message.c_str());
  message = runCommand("N:RO,XY");
  CHECK(message == "26,WRITE PROTECT ON,00,00",
        "N: on a read-only image reported \"%s\"", message.c_str());
  message = runCommand("I:");
  CHECK(message == "00,OK,00,00", "I: on a read-only image reported \"%s\"",
        message.c_str());

  floppy.detach();
  chmod(path.c_str(), 0644);
}

static void testListDirectory() {
  printf("floppy: the host directory is listed\n");

  std::vector<std::string> expected = {"list-a.prg", "list-b.d64", "list-c"};
  for (const std::string &name : expected) {
    std::vector<uint8_t> data = {0x01, 0x08, 0x00};
    writeFile(Config::PATH + name, data);
  }

  std::vector<std::string> found;
  std::string name;
  bool start = true;
  for (int guard = 0; guard < 100; guard++) {
    floppy.listnextentry(name, start);
    start = false;
    if (name.empty()) {
      break;
    }
    found.push_back(name);
  }

  for (const std::string &want : expected) {
    CHECK(std::find(found.begin(), found.end(), want) != found.end(),
          "%s is missing from the listing", want.c_str());
  }
  for (const std::string &want : expected) {
    CHECK(std::count(found.begin(), found.end(), want) == 1,
          "%s appears %d times in the listing", want.c_str(),
          (int)std::count(found.begin(), found.end(), want));
  }
}

int main() {
  printf("1541\n");

  PlatformManager::initialize(new TestPlatform());
  // the tests run in their own directory, the ROMs (if the user provided some)
  // are one level up
  RomSet::get().setDirectory("../roms/");
  std::filesystem::create_directories(Config::PATH);
  floppy.init(8);

  testMemoryMap();
  testRmPrgFromFilename();
  testLoadAndSave();
  testAttachDetach();
  testDirectoryListing();
  testFileRead();
  testMultipleOpenFiles();
  testSameFileTwice();
  testDirectoryWhileFileOpen();
  testHostSave();
  testSave();
  testOpenWriteModes();
  testDirectoryExtension();
  testScratch();
  testValidate();
  testNewDisk();
  testInitialize();
  testFortyTrack();
  testErrorChannelPerCommand();
  testStatusAndClose();
  testHashChannel();
  testBufferPool();
  testCommandChannelLeavesLowBuffers();
  testCommandWithOpenBlockChannel();
  testQuestionMarkInFilename();
  testBufferData();
  testBlockBufferWrap();
  testBlockReadWrite();
  testBlockReadWriteCommands();
  testBlockAvailability();
  testMemoryCommands();
  testSyntaxErrors();
  testUserCommands();
  testLongRunningUserCode();
  testUserCodeNeedsHardware();
  testResetCommands();
  testWriteProtect();
  testListDirectory();

  // Clean up what the test wrote. Only the files it made and the directory
  // itself, which is empty afterwards.
  for (const char *name :
       {"plain.d64",   "big.d64",    "tiny.d64",      "nodir.d64",
        "listing.d64", "full.d64",   "read.d64",      "bigfile.d64",
        "errchan.d64", "hash.d64",   "block.d64",     "brw.d64",
        "bam.d64",     "mem.d64",    "syntax.d64",    "ro.d64",
        "pool.d64",    "lowbuf.d64", "data.d64",      "dallas.d64",
        "memfile.d64", "save.d64",   "hw.d64",        "loop.d64",
        "reset.d64",   "user.d64",   "roundtrip.prg", "short.prg",
        "list-a.prg",  "list-b.d64", "list-c",        "role.d64"}) {
    std::error_code error;
    std::filesystem::remove(Config::PATH + std::string(name), error);
  }
  std::error_code error;
  std::filesystem::remove(Config::PATH, error);

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
