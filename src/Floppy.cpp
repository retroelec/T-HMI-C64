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
#include "Floppy.h"
#include "Config.h"
#include "fs/FileFactory.h"
#include "platform/PlatformManager.h"
#include "roms/1541.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

static const char *TAG = "Floppy";

bool wildcard_match(const char *text, const char *pattern);

// A command like "N", "N0", "I" or "I0": the letter, optionally a medium
// number and nothing else.
static bool isMediumCommand(const std::string &command, char letter) {
  if (command.empty() || (command[0] != letter)) {
    return false;
  }
  for (size_t i = 1; i < command.size(); i++) {
    if (!std::isdigit(static_cast<unsigned char>(command[i]))) {
      return false;
    }
  }
  return true;
}

std::string decodeFileType(uint8_t t) {
  int f = t & 0x0f;
  bool closed = (t & 0x80) != 0;
  bool locked = (t & 0x40) != 0;
  std::string n;
  switch (f) {
  case 1:
    n = "SEQ";
    break;
  case 2:
    n = "PRG";
    break;
  case 3:
    n = "USR";
    break;
  case 4:
    n = "REL";
    break;
  default:
    n = "???";
    break;
  }
  if (!closed)
    n = n + "*";
  if (locked)
    n = n + ">";
  return n;
}

// A BAM bit set means the block is free. The per-track entry is four bytes:
// free count, then the bitmap for 24 sectors, least significant bit first.
static bool bamBlockFree(const uint8_t *bam, uint8_t track, uint8_t sector) {
  uint16_t byte = 4 + (track - 1) * 4 + 1 + (sector >> 3);
  return (bam[byte] & (1 << (sector & 7))) != 0;
}

static void bamSetBlockFree(uint8_t *bam, uint8_t track, uint8_t sector,
                            bool freeBlock) {
  uint16_t base = 4 + (track - 1) * 4;
  uint16_t byte = base + 1 + (sector >> 3);
  uint8_t mask = static_cast<uint8_t>(1 << (sector & 7));
  uint8_t freeCount = bam[base];
  if (freeBlock) {
    if ((bam[byte] & mask) == 0) {
      bam[byte] |= mask;
      bam[base] = static_cast<uint8_t>(freeCount + 1);
    }
  } else if ((bam[byte] & mask) != 0) {
    bam[byte] &= static_cast<uint8_t>(~mask);
    if (freeCount > 0) {
      bam[base] = static_cast<uint8_t>(freeCount - 1);
    }
  }
}

uint16_t countBitsLimited(uint32_t mask, uint8_t limit) {
  uint16_t cnt = 0;
  for (uint8_t i = 0; i < limit; ++i) {
    if (mask & (1u << i)) {
      cnt++;
    }
  }
  return cnt;
}

void Floppy::initChannels() {
  for (auto &ch : channels) {
    ch.buffernr = 0xff;
    ch.hasChannelName = false;
    ch.isOpen = false;
    ch.isBlock = false;
    ch.bufferidx = 0;
    ch.buffersize = 0;
    ch.isWriting = false;
    ch.hostWrite = false;
    ch.writeFailed = false;
    ch.writeName.clear();
    ch.writeTrack = 0;
    ch.writeSector = 0;
    ch.writeStartTrack = 0;
    ch.writeStartSector = 0;
    ch.writeBytes = 0;
    ch.writeBlocks = 0;
    ch.readTrack = 0;
    ch.readSector = 0;
    ch.isDirectory = false;
    ch.dirState = 0;
    ch.dirAddr = 0;
    ch.listTrack = 0;
    ch.listSector = 0;
    if (ch.file) {
      ch.file->close();
    }
  }
  for (auto &bm : bufferMeta) {
    bm.dirty = false;
    bm.track = 0;
    bm.sector = 0;
  }
  dirTrack = 0;
  dirSector = 0;
}

void Floppy::initAttach() {
  listening = false;
  talking = false;
  currentSecondary = 0;
  collectName = false;
  triggererrorchannel = false;
  triggercmdchannel = false;
  d64attached = false;
}

// A free block for a file. CBM DOS starts files on track 17 and uses the
// tracks above it before it wraps around to the lower ones. The BAM sector
// itself is never file data.
bool Floppy::findFreeBlockForWrite(uint8_t &track, uint8_t &sector) {
  // Only the 35 standard tracks have a BAM entry in the area of the sector
  // that the disk name follows; a 1541 writes there as well.
  const uint8_t lastWriteTrack = (numTracks < 35) ? numTracks : 35;
  for (uint8_t pass = 0; pass < 2; pass++) {
    uint8_t first = (pass == 0) ? 17 : 1;
    uint8_t last = (pass == 0) ? lastWriteTrack : 16;
    for (uint8_t t = first; t <= last; t++) {
      for (uint8_t s = 0; s < sectorsPerTrack[t]; s++) {
        if ((t == 18) && (s == 0)) {
          continue;
        }
        if (bamBlockFree(bam, t, s)) {
          track = t;
          sector = s;
          return true;
        }
      }
    }
  }
  return false;
}

// Follows a file chain and gives its blocks back to the BAM. Used when a SAVE
// replaces an existing file.
void Floppy::freeFileChain(uint8_t track, uint8_t sector) {
  uint8_t buf[256];
  for (uint16_t guard = 0; (guard < 683) && (track != 0); guard++) {
    bamSetBlockFree(bam, track, sector, true);
    if (!readSector(track, sector, buf)) {
      return;
    }
    track = buf[0];
    sector = buf[1];
  }
}

// S: deletes every file whose name matches one of the patterns. The blocks
// go back to the BAM, the directory entries are cleared and both are written
// back. Returns the number of files scratched, or -1 on an I/O error.
int Floppy::scratchFiles(const std::vector<std::string> &patterns) {
  if (!readBam()) {
    lastStatus = 0x42;
    setError(66);
    return -1;
  }
  int scratched = 0;
  uint8_t dir[256];
  uint8_t t = dirTrack;
  uint8_t s = dirSector;
  for (uint16_t guard = 0; (guard < 256) && (t != 0); guard++) {
    if (!readSector(t, s, dir)) {
      return -1;
    }
    uint8_t nextTrack = dir[0];
    uint8_t nextSector = dir[1];
    bool dirty = false;
    for (uint8_t e = 0; e < 8; e++) {
      uint8_t *entry = &dir[e * 32];
      if ((entry[2] & 0x0f) == 0) {
        continue;
      }
      std::string entryName;
      for (uint8_t i = 0; i < 16; i++) {
        uint8_t b = entry[5 + i];
        if (b == 160) {
          break;
        }
        entryName.push_back(b);
      }
      bool match = false;
      for (const std::string &pattern : patterns) {
        if (wildcard_match(entryName.c_str(), pattern.c_str())) {
          match = true;
          break;
        }
      }
      if (!match) {
        continue;
      }
      freeFileChain(entry[3], entry[4]);
      // Entry 0 shares its first two bytes with the sector's link.
      uint8_t linkTrack = dir[0];
      uint8_t linkSector = dir[1];
      std::memset(entry, 0, 32);
      dir[0] = linkTrack;
      dir[1] = linkSector;
      dirty = true;
      scratched++;
    }
    if (dirty && !writeSector(t, s, dir, 256)) {
      return -1;
    }
    t = nextTrack;
    s = nextSector;
  }
  if (!writeSector(18, 0, bam, 256)) {
    return -1;
  }
  freeBlocks = freeBlocksInBam(bam);
  return scratched;
}

// V: rebuilds the BAM from what is actually on the disk: the BAM sector and
// the directory chain are used, every block of every file chain is used and
// everything else is free.
bool Floppy::validateDisk() {
  if (!readBam()) {
    lastStatus = 0x42;
    setError(66);
    return false;
  }
  uint8_t dir[256];
  uint8_t firstDirTrack = bam[0];
  uint8_t firstDirSector = bam[1];
  // Only the entries of the 35 standard tracks live in front of the disk
  // name; the name and ID at $90 and the bytes after it have to survive.
  const uint8_t validateTracks = (numTracks < 35) ? numTracks : 35;
  std::memset(&bam[4], 0, 0x8c);
  for (uint8_t t = 1; t <= validateTracks; t++) {
    for (uint8_t s = 0; s < sectorsPerTrack[t]; s++) {
      bamSetBlockFree(bam, t, s, true);
    }
  }
  bamSetBlockFree(bam, 18, 0, false);
  uint8_t t = firstDirTrack;
  uint8_t s = firstDirSector;
  for (uint16_t guard = 0; (guard < 256) && (t != 0); guard++) {
    bamSetBlockFree(bam, t, s, false);
    if (!readSector(t, s, dir)) {
      return false;
    }
    for (uint8_t e = 0; e < 8; e++) {
      uint8_t *entry = &dir[e * 32];
      if ((entry[2] & 0x0f) == 0) {
        continue;
      }
      uint8_t block[256];
      uint8_t ft = entry[3];
      uint8_t fs = entry[4];
      for (uint16_t fileGuard = 0; (fileGuard < 683) && (ft != 0);
           fileGuard++) {
        // A block outside the standard tracks has no BAM entry in the area
        // this sector reserves for them, so it is only walked.
        if (ft <= validateTracks) {
          bamSetBlockFree(bam, ft, fs, false);
        }
        if (!readSector(ft, fs, block)) {
          break;
        }
        ft = block[0];
        fs = block[1];
      }
    }
    t = dir[0];
    s = dir[1];
  }
  if (!writeSector(18, 0, bam, 256)) {
    return false;
  }
  freeBlocks = freeBlocksInBam(bam);
  return true;
}

// N: creates a new filesystem. A low level format (an ID was given) also
// clears the data area; without an ID the old data stays and only the BAM,
// the directory and the name are rewritten.
bool Floppy::formatDisk(const std::string &name, const std::string &id,
                        bool lowLevel) {
  if (writeProtected) {
    lastStatus = 0x02;
    setError(26);
    return false;
  }
  uint8_t oldId0 = bam[0xa2];
  uint8_t oldId1 = bam[0xa3];
  if (lowLevel) {
    uint8_t zero[256] = {0};
    for (uint8_t t = 1; t <= numTracks; t++) {
      for (uint8_t s = 0; s < sectorsPerTrack[t]; s++) {
        if (!writeSector(t, s, zero, 256)) {
          return false;
        }
      }
    }
  }
  std::memset(bam, 0, sizeof(bam));
  bam[0] = 18;
  bam[1] = 1;
  bam[2] = 'A';
  for (uint8_t t = 1; (t <= numTracks) && (t <= 35); t++) {
    for (uint8_t s = 0; s < sectorsPerTrack[t]; s++) {
      bamSetBlockFree(bam, t, s, true);
    }
  }
  std::memset(&bam[0x90], 0xa0, 16);
  std::memcpy(&bam[0x90], name.data(), std::min<size_t>(16, name.size()));
  if (id.empty()) {
    bam[0xa2] = oldId0;
    bam[0xa3] = oldId1;
  } else {
    bam[0xa2] = static_cast<uint8_t>(id[0]);
    bam[0xa3] = (id.size() > 1) ? static_cast<uint8_t>(id[1]) : 0xa0;
  }
  bam[0xa4] = 0xa0;
  bam[0xa5] = '2';
  bam[0xa6] = 'A';
  std::memset(&bam[0xa7], 0xa0, 4);
  if (!writeSector(18, 0, bam, 256)) {
    return false;
  }
  uint8_t dir[256] = {0};
  dir[1] = 0xff; // end of the directory chain
  if (!writeSector(18, 1, dir, 256)) {
    return false;
  }
  dirTrack = 18;
  dirSector = 1;
  freeBlocks = freeBlocksInBam(bam);
  return true;
}

// Looks for a directory entry with the given name and returns the sector and
// the entry slot inside it.
bool Floppy::findDirectoryEntry(const std::string &filename,
                                uint8_t &entryTrack, uint8_t &entrySector,
                                uint8_t &slot) {
  uint8_t dir[256];
  uint8_t t = dirTrack;
  uint8_t s = dirSector;
  for (uint16_t guard = 0; (guard < 256) && (t != 0); guard++) {
    if (!readSector(t, s, dir)) {
      return false;
    }
    for (uint8_t e = 0; e < 8; e++) {
      uint8_t *base = &dir[e * 32];
      if ((base[2] & 0x0f) == 0) {
        continue;
      }
      std::string entryName;
      for (uint8_t i = 0; i < 16; i++) {
        uint8_t b = base[5 + i];
        if (b == 160) {
          break;
        }
        entryName.push_back(b);
      }
      if (entryName == filename) {
        entryTrack = t;
        entrySector = s;
        slot = e;
        return true;
      }
    }
    t = dir[0];
    s = dir[1];
  }
  return false;
}

// Takes the next free block for the file and remembers it as the block that
// is being filled. The directory entry points at the first one.
bool Floppy::allocateWriteBlock(uint8_t channel) {
  Channel &c = channels[channel];
  uint8_t t = 0;
  uint8_t s = 0;
  if (!findFreeBlockForWrite(t, s)) {
    c.writeFailed = true;
    lastStatus = 0x02;
    setError(72);
    return false;
  }
  bamSetBlockFree(bam, t, s, false);
  if (c.writeStartTrack == 0) {
    c.writeStartTrack = t;
    c.writeStartSector = s;
  }
  c.writeTrack = t;
  c.writeSector = s;
  c.writeBytes = 0;
  c.writeBlocks++;
  return true;
}

// One data byte of a file that is being written. The first two bytes of a
// block are the link to the next one, so 254 bytes fit into a block.
void Floppy::writeFileByte(uint8_t channel, uint8_t value) {
  Channel &c = channels[channel];
  if (c.writeFailed) {
    return;
  }
  if (c.writeTrack == 0) {
    if (!allocateWriteBlock(channel)) {
      return;
    }
  }
  if (c.writeBytes == 254) {
    // The block is full: link it to a new one and continue there.
    uint8_t t = 0;
    uint8_t s = 0;
    if (!findFreeBlockForWrite(t, s)) {
      c.writeFailed = true;
      lastStatus = 0x02;
      setError(72);
      return;
    }
    bamSetBlockFree(bam, t, s, false);
    uint8_t *buf = buffer[c.buffernr];
    buf[0] = t;
    buf[1] = s;
    if (!writeSector(c.writeTrack, c.writeSector, buf, 256)) {
      c.writeFailed = true;
      return;
    }
    c.writeTrack = t;
    c.writeSector = s;
    c.writeBytes = 0;
    c.writeBlocks++;
  }
  buffer[c.buffernr][2 + c.writeBytes] = value;
  c.writeBytes++;
}

// CLOSE of a file that was written: finish the last block, add the directory
// entry and write the BAM back.
bool Floppy::finishWriteFile(uint8_t channel) {
  Channel &c = channels[channel];
  if (!c.isWriting) {
    return true;
  }
  if (c.hostWrite) {
    // No image: the .prg on the host was written byte for byte.
    if (c.file) {
      c.file->close();
    }
    c.hostWrite = false;
    c.isWriting = false;
    c.isOpen = false;
    c.hasChannelName = false;
    c.writeName.clear();
    releaseBufferForChannel(channel);
    if (c.writeFailed) {
      lastStatus = 0x02;
      setError(25);
      return false;
    }
    return true;
  }
  bool ok = true;
  if (c.writeTrack == 0) {
    // No data arrived at all. A file with one empty block is the smallest
    // thing the directory can point at.
    ok = allocateWriteBlock(channel);
    if (ok) {
      uint8_t *buf = buffer[c.buffernr];
      buf[0] = 0;
      buf[1] = 1;
      ok = writeSector(c.writeTrack, c.writeSector, buf, 256);
    }
  } else {
    uint8_t *buf = buffer[c.buffernr];
    buf[0] = 0; // last block of the chain
    buf[1] = static_cast<uint8_t>(c.writeBytes + 1);
    ok = writeSector(c.writeTrack, c.writeSector, buf, 256);
  }
  if ((c.writeStartTrack != 0) &&
      !(c.writeAppend ? updateDirectoryEntry(channel)
                      : addDirectoryEntry(channel))) {
    ok = false;
  }
  if (!writeSector(18, 0, bam, 256)) {
    ok = false;
  }
  freeBlocks = freeBlocksInBam(bam);
  c.isWriting = false;
  c.writeName.clear();
  c.isOpen = false;
  c.hasChannelName = false;
  releaseBufferForChannel(channel);
  return ok;
}

// Open a file for writing (secondary address 1 or a ",W"/",A" suffix). A
// plain save replaces an existing file only when the name came with the "@"
// prefix, otherwise the drive answers FILE EXISTS like a real one. Append
// (",A") continues an existing file at its last block.
bool Floppy::beginWriteFile(uint8_t channel, const std::string &filename,
                            uint8_t type, bool append, bool replace) {
  Channel &c = channels[channel];
  std::string name = filename;
  if (name.size() > 16) {
    name.resize(16);
  }
  if (name.empty()) {
    lastStatus = 0x02;
    setError(31);
    return false;
  }
  if (!allocateBufferForChannel(channel)) {
    lastStatus = 0x02;
    setError(70);
    return false;
  }
  if (!readBam()) {
    lastStatus = 0x42;
    setError(66);
    return false;
  }
  // The BAM sector and the directory chain are never file data.
  bamSetBlockFree(bam, 18, 0, false);
  uint8_t dir[256];
  uint8_t t = dirTrack;
  uint8_t s = dirSector;
  for (uint16_t guard = 0; (guard < 256) && (t != 0); guard++) {
    bamSetBlockFree(bam, t, s, false);
    if (!readSector(t, s, dir)) {
      break;
    }
    t = dir[0];
    s = dir[1];
  }
  uint8_t et = 0;
  uint8_t es = 0;
  uint8_t slot = 0;
  bool found = findDirectoryEntry(name, et, es, slot);
  if (found && !append && !replace) {
    PlatformManager::getInstance().log(
        LOG_INFO, TAG, "save \"%s\" refused: 63,FILE EXISTS", name.c_str());
    lastStatus = 0x42;
    setError(63);
    return false;
  }
  bool appendExisting = found && append;
  bool typeGiven = (type != 0);
  c.writeType = typeGiven ? type : 0x82;
  if (found && !readSector(et, es, dir)) {
    lastStatus = 0x42;
    setError(66);
    return false;
  }
  c.writeTrack = 0;
  c.writeSector = 0;
  c.writeStartTrack = 0;
  c.writeStartSector = 0;
  c.writeBytes = 0;
  c.writeBlocks = 0;
  c.writeEntryTrack = 0;
  c.writeEntrySector = 0;
  c.writeEntrySlot = 0;
  if (appendExisting) {
    // Walk to the last block, keep it in the buffer and continue after the
    // bytes it already holds.
    uint8_t block[256];
    uint8_t lastTrack = dir[slot * 32 + 3];
    uint8_t lastSector = dir[slot * 32 + 4];
    uint16_t blocks = 0;
    uint8_t bt = lastTrack;
    uint8_t bs = lastSector;
    for (uint16_t guard = 0; (guard < 683) && (bt != 0); guard++) {
      if (!readSector(bt, bs, block)) {
        break;
      }
      bamSetBlockFree(bam, bt, bs, false);
      blocks++;
      lastTrack = bt;
      lastSector = bs;
      if (block[0] == 0) {
        break;
      }
      bt = block[0];
      bs = block[1];
    }
    uint8_t *buf = buffer[c.buffernr];
    if (!readSector(lastTrack, lastSector, buf)) {
      lastStatus = 0x42;
      setError(66);
      return false;
    }
    c.writeBytes = (buf[1] > 1) ? static_cast<uint16_t>(buf[1] - 1) : 0;
    if (c.writeBytes > 254) {
      c.writeBytes = 254;
    }
    c.writeBlocks = blocks;
    c.writeTrack = lastTrack;
    c.writeSector = lastSector;
    c.writeStartTrack = dir[slot * 32 + 3];
    c.writeStartSector = dir[slot * 32 + 4];
    c.writeEntryTrack = et;
    c.writeEntrySector = es;
    c.writeEntrySlot = slot;
    if (!typeGiven) {
      c.writeType = dir[slot * 32 + 2]; // keep the type the file already has
    }
  } else if (found) {
    // Replace the old file: free its chain and its directory entry.
    freeFileChain(dir[slot * 32 + 3], dir[slot * 32 + 4]);
    uint8_t linkTrack = dir[0];
    uint8_t linkSector = dir[1];
    uint8_t *entry = &dir[slot * 32];
    std::memset(entry, 0, 32);
    dir[0] = linkTrack;
    dir[1] = linkSector;
    writeSector(et, es, dir, 256);
  }
  c.writeAppend = appendExisting;
  c.writeName = name;
  c.isWriting = true;
  c.writeFailed = false;
  c.bufferidx = 0;
  c.buffersize = 0;
  c.isOpen = true;
  c.isBlock = false;
  lastStatus = 0;
  setError(0);
  return true;
}

// Writes the directory entry of the file in the given slot. Entry 0 shares
// its first two bytes with the sector's link to the next directory sector, so
// they have to survive the clearing.
void Floppy::fillDirectoryEntry(uint8_t *sector, uint8_t slot,
                                uint8_t channel) {
  Channel &c = channels[channel];
  uint8_t linkTrack = sector[0];
  uint8_t linkSector = sector[1];
  uint8_t *entry = &sector[slot * 32];
  std::memset(entry, 0, 32);
  sector[0] = linkTrack;
  sector[1] = linkSector;
  entry[2] = c.writeType;
  entry[3] = c.writeStartTrack;
  entry[4] = c.writeStartSector;
  std::memset(&entry[5], 0xa0, 16);
  std::memcpy(&entry[5], c.writeName.c_str(),
              std::min<size_t>(16, c.writeName.size()));
  entry[30] = static_cast<uint8_t>(c.writeBlocks & 0xff);
  entry[31] = static_cast<uint8_t>(c.writeBlocks >> 8);
}

// Rewrites the directory entry of a file that was appended to.
bool Floppy::updateDirectoryEntry(uint8_t channel) {
  Channel &c = channels[channel];
  uint8_t dir[256];
  if (c.writeEntryTrack == 0) {
    return false;
  }
  if (!readSector(c.writeEntryTrack, c.writeEntrySector, dir)) {
    return false;
  }
  fillDirectoryEntry(dir, c.writeEntrySlot, channel);
  return writeSector(c.writeEntryTrack, c.writeEntrySector, dir, 256);
}

// Adds the directory entry of the file and extends the directory chain when
// the last sector is full.
bool Floppy::addDirectoryEntry(uint8_t channel) {
  uint8_t dir[256];
  uint8_t t = dirTrack;
  uint8_t s = dirSector;
  uint8_t lastTrack = 0;
  uint8_t lastSector = 0;
  for (uint16_t guard = 0; (guard < 256) && (t != 0); guard++) {
    if (!readSector(t, s, dir)) {
      return false;
    }
    for (uint8_t e = 0; e < 8; e++) {
      if ((dir[e * 32 + 2] & 0x0f) == 0) {
        fillDirectoryEntry(dir, e, channel);
        return writeSector(t, s, dir, 256);
      }
    }
    lastTrack = t;
    lastSector = s;
    t = dir[0];
    s = dir[1];
  }
  // The last directory sector is full: add another one at the end of the
  // chain and put the entry into it.
  if (lastTrack == 0) {
    return false;
  }
  uint8_t nt = 0;
  uint8_t ns = 0;
  if (!findFreeBlockForWrite(nt, ns)) {
    lastStatus = 0x02;
    setError(72);
    return false;
  }
  if (!readSector(lastTrack, lastSector, dir)) {
    return false;
  }
  uint8_t fresh[256];
  std::memset(fresh, 0, sizeof(fresh));
  fresh[0] = 0;
  fresh[1] = 0xff; // end of the directory chain
  bamSetBlockFree(bam, nt, ns, false);
  if (!writeSector(nt, ns, fresh, 256)) {
    return false;
  }
  dir[0] = nt;
  dir[1] = ns;
  if (!writeSector(lastTrack, lastSector, dir, 256)) {
    return false;
  }
  fillDirectoryEntry(fresh, 0, channel);
  return writeSector(nt, ns, fresh, 256);
}

void Floppy::setError(uint8_t code, uint8_t blockTrack, uint8_t blockSector) {
  const char *text;
  switch (code) {
  case 0:
    text = "OK";
    break;
  case 1:
    text = "FILES SCRATCHED";
    break;
  case 25:
    text = "WRITE ERROR";
    break;
  case 26:
    text = "WRITE PROTECT ON";
    break;
  case 31:
    text = "SYNTAX ERROR";
    break;
  case 62:
    text = "FILE NOT FOUND";
    break;
  case 63:
    text = "FILE EXISTS";
    break;
  case 65:
    text = "NO BLOCK";
    break;
  case 66:
    text = "ILLEGAL TRACK OR SECTOR";
    break;
  case 67:
    text = "ILLEGAL SYSTEM T OR S";
    break;
  case 70:
    text = "NO CHANNEL";
    break;
  case 72:
    text = "DISK FULL";
    break;
  case 73:
    text = "CBM DOS V2.6 1541";
    break;
  case 74:
    text = "DRIVE NOT READY";
    break;
  default:
    text = "";
    break;
  }
  // CBM DOS sends "code,message,track,sector" with no space after the code
  // and 00,00 for the errors that are not about one particular block.
  snprintf((char *)errmessage, sizeof(errmessage), "%02d,%s,%02d,%02d", code,
           text, blockTrack, blockSector);
  // CBM DOS ends the status with a carriage return and signals EOI with it.
  // INPUT# on the command channel waits for that carriage return.
  size_t len = std::strlen((char *)errmessage);
  if (len + 1 < sizeof(errmessage)) {
    errmessage[len] = 0x0d;
    errmessage[len + 1] = 0;
    errmessagelen = static_cast<uint8_t>(len + 1);
  } else {
    errmessagelen = static_cast<uint8_t>(sizeof(errmessage));
  }
}

bool Floppy::allocateBufferForChannel(uint8_t channel, uint8_t wanted) {
  if (channels[channel].buffernr != 0xff) {
    if ((wanted == 0xff) || (channels[channel].buffernr == wanted)) {
      return true;
    }
    // another buffer was asked for, give the old one back first
    releaseBufferForChannel(channel);
  }
  if (wanted != 0xff) {
    if (wanted > 4) { // a 1541 has buffers 0 to 4
      return false;
    }
    for (auto &ch : channels) {
      if (ch.buffernr == wanted) {
        return false;
      }
    }
    channels[channel].buffernr = wanted;
    return true;
  }
  // The command channel takes the highest free buffer. Programs ask for the
  // low numbers by name ("#0" and so on), so those have to stay free even
  // while channel 15 holds a buffer for its own work.
  if (channel == 15) {
    for (int i = 4; i >= 0; i--) {
      bool free = true;
      for (auto &ch : channels) {
        if (ch.buffernr == static_cast<uint8_t>(i)) {
          free = false;
          break;
        }
      }
      if (free) {
        channels[15].buffernr = static_cast<uint8_t>(i);
        return true;
      }
    }
    return false;
  }
  for (uint8_t i = 0; i <= 4; i++) {
    bool free = true;
    for (auto &ch : channels) {
      if (ch.buffernr == i) {
        free = false;
        break;
      }
    }
    if (free) {
      channels[channel].buffernr = i;
      return true;
    }
  }
  return false;
}

void Floppy::releaseBufferForChannel(uint8_t channel) {
  uint8_t bnr = channels[channel].buffernr;
  if (bnr >= 5) {
    return;
  }
  bufferMeta[bnr].dirty = false;
  bufferMeta[bnr].track = 0;
  bufferMeta[bnr].sector = 0;
  channels[channel].buffernr = 0xff;
}

bool Floppy::writeBufferToDisk(uint8_t bufferId) {
  if (!bufferMeta[bufferId].dirty) {
    return true;
  }
  int64_t off =
      calcOffset(bufferMeta[bufferId].track, bufferMeta[bufferId].sector);
  if (!d64file->seek(off, SEEK_SET)) {
    return false;
  }
  if (d64file->write(buffer[bufferId], 256) != 256) {
    return false;
  }
  bufferMeta[bufferId].dirty = false;
  return true;
}

bool Floppy::checkBlock(uint8_t track, uint8_t sector) {
  if ((track < 1) || (track > numTracks) ||
      (sector >= sectorsPerTrack[track])) {
    lastStatus = 0x02;
    setError(66, track, sector);
    return false;
  }
  return true;
}

bool Floppy::readSector(uint8_t track, uint8_t sector, uint8_t *dst) {
  if (!checkBlock(track, sector)) {
    return false;
  }
  if (!d64file->seek(calcOffset(track, sector), SEEK_SET)) {
    lastStatus = 0x02;
    setError(66, track, sector);
    return false;
  }
  if (d64file->read(dst, 256) != 256) {
    lastStatus = 0x02;
    setError(66, track, sector);
    return false;
  }
  return true;
}

bool Floppy::writeSector(uint8_t track, uint8_t sector, const uint8_t *src,
                         uint16_t count) {
  if (!checkBlock(track, sector)) {
    return false;
  }
  if (writeProtected) {
    lastStatus = 0x02;
    setError(26);
    return false;
  }
  if (!d64file->seek(calcOffset(track, sector), SEEK_SET)) {
    lastStatus = 0x02;
    setError(66, track, sector);
    return false;
  }
  if (d64file->write(src, count) != count) {
    lastStatus = 0x02;
    setError(25, track, sector);
    return false;
  }
  return true;
}

uint16_t Floppy::freeBlocksInBam(const uint8_t *bam) {
  uint16_t free = 0;
  const uint8_t lastTrack = (numTracks < 35) ? numTracks : 35;
  for (uint8_t t = 1; t <= lastTrack; t++) {
    if (t == 18) {
      continue;
    }
    uint8_t base = (t - 1) * 4;
    uint32_t mask = static_cast<uint32_t>(bam[base + 5]) |
                    (static_cast<uint32_t>(bam[base + 6]) << 8) |
                    (static_cast<uint32_t>(bam[base + 7]) << 16);
    free += countBitsLimited(mask, sectorsPerTrack[t]);
  }
  return free;
}

// Reads the BAM (track 18 sector 0) and takes the free block count and the
// first directory sector from it.
bool Floppy::readBam() {
  // Seeking to the end first drops any buffered data, so an I: really reads
  // the metadata that is on the medium.
  d64file->seek(0, SEEK_END);
  if (!d64file->seek(calcOffset(18, 0), SEEK_SET)) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "unsuccessful seek operation");
    return false;
  }
  if (d64file->read(bam, 256) == 0) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "unsuccessful read operation");
    return false;
  }
  freeBlocks = freeBlocksInBam(bam);
  if (bam[0] == 0) {
    return false;
  }
  dirTrack = bam[0];
  dirSector = bam[1];
  return true;
}

// What a reset of the drive does: drop all channels and buffers, clear its
// RAM and read the BAM again. The disk stays inserted.
void Floppy::resetState() {
  initChannels();
  memset(ram, 0, sizeof(ram));
  freeBlocks = 0;
  dirTrack = 0;
  dirSector = 0;
  name.clear();
  listening = false;
  talking = false;
  currentSecondary = 0;
  collectName = false;
  triggererrorchannel = false;
  triggercmdchannel = false;
  if (d64attached) {
    readBam();
  }
}

// Finds the next free block after the given one, in increasing track and
// sector order, as the NO BLOCK error of the DOS reports it.
void Floppy::findNextFreeBlock(const uint8_t *bam, uint8_t track,
                               uint8_t sector, uint8_t &nextTrack,
                               uint8_t &nextSector) {
  nextTrack = 0;
  nextSector = 0;
  uint8_t t = track;
  uint8_t s = sector;
  for (uint16_t i = 0; i < 700; i++) { // more than the 683 blocks of a disk
    if (++s >= sectorsPerTrack[t]) {
      s = 0;
      if (++t > numTracks) {
        return;
      }
    }
    if (bamBlockFree(bam, t, s)) {
      nextTrack = t;
      nextSector = s;
      return;
    }
  }
}

// A budget for executed user code. The code runs synchronously inside the
// C64's execution, so it has to end: a routine that waits for something the
// drive side can never produce would otherwise hang the emulator. Five
// million instructions is roughly a quarter of a second.
static const uint32_t MAX_EXE_INSTRUCTIONS = 5000000;

bool Floppy::fsinitialized = false;
std::unique_ptr<FileDriver> Floppy::sysfile;

void Floppy::init(uint8_t device) {
  this->device = device;
  memset(ram, 0, sizeof(ram));
  buffer[0] = &ram[0x300];
  buffer[1] = &ram[0x400];
  buffer[2] = &ram[0x500];
  buffer[3] = &ram[0x600];
  buffer[4] = &ram[0x700];
  if (!fsinitialized) {
    sysfile = FileSys::create();
    fsinitialized = sysfile->init();
    d64file = FileSys::create();
    for (auto &ch : channels) {
      ch.file = FileSys::create();
    }
  }
  initChannels();
  initAttach();
}

bool Floppy::attach(const std::string &filename) {
  initChannels();
  initAttach();
  std::string d64filename = Config::PATH + filename;
  d64file->close();
  // Open read/write so that the block commands can write, but keep working
  // with a read-only image or file and report WRITE PROTECT ON then.
  writeProtected = false;
  if (!d64file->open(d64filename, "r+b")) {
    if (!d64file->open(d64filename, "rb")) {
      PlatformManager::getInstance().log(
          LOG_ERROR, "Floppy", "cannot open file %s", d64filename.c_str());
      return false;
    }
    writeProtected = true;
  }
  // try to detect tracks from file size
  int64_t filesize = d64file->size();
  if (filesize == -1) {
    return false;
  }
  numTracks = (filesize == 196608) ? 40 : 35;
  if (!readBam()) {
    return false;
  }
  d64attached = true;
  return true;
}

void Floppy::detach() {
  initChannels();
  initAttach();
  d64attached = false;
  d64file->close();
}

void addDirectoryLine(uint8_t *buf, uint16_t &idx, uint16_t &addr,
                      uint16_t blocks, const std::string &name,
                      const std::string &type) {
  addr += 32;
  uint16_t endidx = idx + 32;
  // nextline pointer
  buf[idx++] = addr & 0xff;
  buf[idx++] = (addr >> 8) & 0xff;
  // line number = number of blocks
  buf[idx++] = blocks & 0xff;
  buf[idx++] = (blocks >> 8) & 0xff;
  int padding = 4 - std::to_string((int)blocks).length();
  for (uint8_t i = 0; i < padding; i++) {
    buf[idx++] = ' ';
  }
  // name + file type
  buf[idx++] = '"';
  for (char c : name) {
    buf[idx++] = static_cast<uint8_t>(c);
  }
  buf[idx++] = '"';
  padding = 17 - name.length();
  for (uint8_t i = 0; i < padding; i++) {
    buf[idx++] = ' ';
  }
  for (char c : type) {
    buf[idx++] = static_cast<uint8_t>(c);
  }
  while (idx < endidx - 1) {
    buf[idx++] = ' ';
  }
  // line terminator
  buf[idx++] = 0;
}

bool Floppy::readNextDirBlk(uint8_t channel) {
  Channel &ch = channels[channel];
  uint8_t *buf = buffer[ch.buffernr];
  uint16_t idx = 0;
  switch (ch.dirState) {
  case 1: {
    ch.dirAddr = 0x0801; // basic start
    buf[idx++] = ch.dirAddr & 0xff;
    buf[idx++] = (ch.dirAddr >> 8) & 0xff;
    ch.dirAddr += 30;
    // nextline pointer
    buf[idx++] = ch.dirAddr & 0xff;
    buf[idx++] = (ch.dirAddr >> 8) & 0xff;
    // disk name
    std::string diskName;
    for (uint8_t i = 0; i < 16; i++) {
      diskName.push_back(bam[0x90 + i]);
    }
    // line number = number of blocks
    buf[idx++] = 0;
    buf[idx++] = 0;
    // name
    buf[idx++] = 18; // reverse on
    std::string line = "\"" + diskName + "\" ";
    for (char c : line) {
      buf[idx++] = static_cast<uint8_t>(c);
    }
    for (uint8_t i = 0; i < 5; i++) {
      uint8_t c = bam[0xa2 + i];
      buf[idx++] = c >= 128 ? c - 128 : c;
    }
    buf[idx++] = 0;
    ch.buffersize = 32;
    ch.bufferidx = 0;
    ch.dirState++;
    ch.listTrack = dirTrack;
    ch.listSector = dirSector;
    break;
  }
  case 2: {
    uint8_t entryTrack = 0;
    uint8_t entrySector = 0;
    iterateDirectoryBlk("", buf, ch.listTrack, ch.listSector, entryTrack,
                        entrySector,
                        [&](const std::string &name, const std::string &search,
                            const uint16_t blocks, const uint8_t fileType) {
                          (void)search;
                          addDirectoryLine(buf, idx, ch.dirAddr, blocks, name,
                                           decodeFileType(fileType));
                          return false;
                        });
    ch.buffersize = idx;
    ch.bufferidx = 0;
    if (ch.listTrack == 0) {
      ch.dirState++;
    }
    break;
  }
  case 3: {
    // The free line is the last line of the listing. Its link points at the
    // end marker that follows it, two zero bytes; BASIC only stops there, a
    // zero link would make it skip the free line itself. The line number is
    // the free block count.
    ch.dirAddr += 30;
    buf[idx++] = ch.dirAddr & 0xff;
    buf[idx++] = (ch.dirAddr >> 8) & 0xff;
    buf[idx++] = freeBlocks & 0xff;
    buf[idx++] = (freeBlocks >> 8) & 0xff;
    std::string line = "BLOCKS FREE.";
    for (char c : line) {
      buf[idx++] = static_cast<uint8_t>(c);
    }
    for (uint8_t i = 0; i < 13; i++) {
      buf[idx++] = 32;
    }
    buf[idx++] = 0; // end of the line
    buf[idx++] = 0; // end marker of the program
    buf[idx++] = 0;
    ch.buffersize = idx;
    ch.bufferidx = 0;
    ch.dirState++;
    break;
  }
  case 4: {
    lastStatus = 0x40; // EOI
    ch.buffersize = 0;
    ch.bufferidx = 0;
    return true;
  }
  }
  return false;
}

bool Floppy::readNextFileBlk(uint8_t channel) {
  Channel &ch = channels[channel];
  if (ch.readTrack != 0) {
    uint8_t bnr = ch.buffernr;
    if (bnr >= 5) {
      lastStatus = 0x02;
      setError(70);
      return true;
    }
    if (!d64file->seek(calcOffset(ch.readTrack, ch.readSector), SEEK_SET)) {
      lastStatus = 0x42;
      setError(62);
      return true;
    }
    // PlatformManager::getInstance().log(LOG_INFO, TAG,
    //                                   "readNextFileBlk, channel=%d",
    //                                   channel);
    uint8_t *buf = buffer[bnr];
    uint16_t s = d64file->read(buf, 256);
    if (s == 0) {
      ch.readTrack = 0;
      lastStatus = 0x40; // EOI
      return true;
    }
    uint8_t oldtrack = ch.readTrack;
    uint8_t oldsector = ch.readSector;
    ch.readTrack = buf[0];
    ch.readSector = buf[1];
    bufferMeta[bnr].track = oldtrack;
    bufferMeta[bnr].sector = oldsector;
    if ((oldtrack == ch.readTrack) && (oldsector == ch.readSector)) {
      PlatformManager::getInstance().log(
          LOG_ERROR, TAG, "IECIN error: track/sector repeating!");
      setError(67, oldtrack, oldsector);
      ch.readTrack = 0;
      lastStatus = 0x02;
      return true;
    }
    if (ch.readTrack == 0) {
      ch.buffersize = ch.readSector + 1;
    } else {
      ch.buffersize = 256;
    }
    ch.bufferidx = 2;
  } else {
    lastStatus = 0x40; // EOI
    return true;
  }
  return false;
}

bool Floppy::directLoad() {
  if (!channels[0].isOpen) {
    PlatformManager::getInstance().log(LOG_INFO, TAG, "file not found");
    lastStatus = 0x42;
    setError(62);
    return true;
  }
  uint8_t *buf = buffer[channels[0].buffernr];
  channels[0].bufferidx = 0;
  channels[0].buffersize = channels[0].file->read(buf, 256);
  if (channels[0].buffersize == 0) {
    lastStatus = 0x40; // EOI
    return true;
  }
  return false;
}

enum class CommandType { UNKNOWN, MEMORY, TEXT };

struct GeneralCommand {
  CommandType type = CommandType::UNKNOWN;
  std::string command;
  std::vector<uint8_t> rawArgs;
  std::vector<std::string> textArgs;
};

bool isMemoryCmd(const std::string &data) {
  return data.size() >= 3 && data[0] == 'M' && data[1] == '-' &&
         std::isalpha(static_cast<unsigned char>(data[2]));
}

bool isTextCmd(const std::string &data) {
  return !data.empty() && std::isalpha(static_cast<unsigned char>(data[0]));
}

std::string formatUInt8ArgsToHex(const std::vector<uint8_t> &args) {
  std::stringstream ss;
  ss << std::hex << std::setfill('0');
  for (uint8_t i = 0; i < args.size(); i++) {
    ss << std::setw(2) << static_cast<unsigned int>(args[i]);
    if (i < args.size() - 1) {
      ss << ",";
    }
  }
  return ss.str();
}

std::string formatStringArgsToHex(const std::vector<std::string> &args) {
  std::stringstream ss;
  for (uint8_t i = 0; i < args.size(); ++i) {
    ss << args[i];
    if (i < args.size() - 1) {
      ss << ",";
    }
  }
  return ss.str();
}

// A text command may be terminated by a carriage return instead of the end of
// the byte stream, so the name is trimmed of trailing whitespace. Binary
// arguments are never trimmed.
static void trimCommandName(std::string &command) {
  while (!command.empty() &&
         (static_cast<unsigned char>(command.back()) <= ' ')) {
    command.pop_back();
  }
}

std::optional<GeneralCommand> handleCommand(const std::string &data) {
  GeneralCommand cmd;
  if (isMemoryCmd(data)) {
    cmd.type = CommandType::MEMORY;
    cmd.command = data.substr(0, 3);
    cmd.rawArgs.assign(data.begin() + 3, data.end());
    return cmd;
  } else if (isTextCmd(data)) {
    cmd.type = CommandType::TEXT;
    auto pos = data.find_first_of(": ");
    if (pos == std::string::npos) {
      cmd.command = data;
      trimCommandName(cmd.command);
      return cmd;
    }
    cmd.command = data.substr(0, pos);
    trimCommandName(cmd.command);
    std::string params = data.substr(pos + 1);
    params.erase(0, params.find_first_not_of(" "));
    std::replace(params.begin(), params.end(), ',', ' ');
    std::stringstream ss(params);
    std::string token;
    while (ss >> token) {
      cmd.textArgs.push_back(token);
    }
    return cmd;
  }
  return std::nullopt;
}

// Reads one decimal argument of a text command. A missing or out of range
// argument is answered with SYNTAX ERROR by the caller.
static bool textArg(const GeneralCommand &cmd, size_t index, uint8_t &value) {
  if (index >= cmd.textArgs.size()) {
    return false;
  }
  try {
    unsigned long parsed = std::stoul(cmd.textArgs[index]);
    if (parsed > 0xff) {
      return false;
    }
    value = static_cast<uint8_t>(parsed);
    return true;
  } catch (const std::exception &) {
    return false;
  }
}

// U3 to U8 and UC to UH jump into the user buffer at $0500, three bytes
// apart, which is where uploaded drive code lives.
static int userJumpAddress(const std::string &command) {
  if ((command.size() != 2) || (command[0] != 'U')) {
    return -1;
  }
  char c = command[1];
  if ((c >= '3') && (c <= '8')) {
    return 0x0500 + 3 * (c - '3');
  }
  if ((c >= 'C') && (c <= 'H')) {
    return 0x0500 + 3 * (c - 'C');
  }
  return -1;
}

bool Floppy::handleCmdChannel() {
  auto cmd = handleCommand(name);
  if (!cmd) {
    lastStatus = 0x02;
    setError(31);
    return true;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG, "command: %s, args: %s",
                                     cmd->command.c_str(), name.c_str());

  // ---------------------------------------------------------------- memory
  if (cmd->type == CommandType::MEMORY) {
    if (cmd->rawArgs.size() < 2) {
      lastStatus = 0x02;
      setError(31);
      return true;
    }
    uint16_t addr = cmd->rawArgs[0] + (cmd->rawArgs[1] << 8);
    if (cmd->command == "M-R") {
      if (!allocateBufferForChannel(15)) {
        lastStatus = 0x02;
        setError(70);
        return true;
      }
      uint8_t *dst = buffer[channels[15].buffernr];
      // The count is optional and defaults to one.
      uint16_t bufsize = (cmd->rawArgs.size() > 2) ? cmd->rawArgs[2] : 1;
      if (bufsize == 0) {
        bufsize = 256;
      }
      for (uint16_t i = 0; i < bufsize && (addr + i) <= 0xffff; i++) {
        dst[i] = getMem(addr + i);
      }
      channels[15].bufferidx = 0;
      channels[15].buffersize = bufsize;
    } else if (cmd->command == "M-W") {
      uint8_t count = (cmd->rawArgs.size() > 2) ? cmd->rawArgs[2] : 0;
      for (uint8_t i = 0; i < count; i++) {
        size_t index = 3 + static_cast<size_t>(i);
        if (index >= cmd->rawArgs.size()) {
          break;
        }
        setMem(static_cast<uint16_t>(addr + i), cmd->rawArgs[index]);
      }
    } else if (cmd->command == "M-E") {
      exeSubroutine(addr);
    } else {
      lastStatus = 0x02;
      setError(31);
    }
    return true;
  }

  // ------------------------------------------------------------- block reads
  // U1/UA/B-R/B-E read a block into the buffer of a channel, U2/UB/B-W write
  // it back. All of them take channel, drive, track and sector.
  uint8_t channel = 0;
  uint8_t drive = 0;
  uint8_t blockTrack = 0;
  uint8_t blockSector = 0;
  bool isBlockCommand = (cmd->command == "U1") || (cmd->command == "UA") ||
                        (cmd->command == "U2") || (cmd->command == "UB") ||
                        (cmd->command == "B-R") || (cmd->command == "B-W") ||
                        (cmd->command == "B-E");
  if (isBlockCommand) {
    if (!textArg(*cmd, 0, channel) || !textArg(*cmd, 1, drive) ||
        !textArg(*cmd, 2, blockTrack) || !textArg(*cmd, 3, blockSector)) {
      lastStatus = 0x02;
      setError(31);
      return true;
    }
    (void)drive; // a 1541 has a single drive, the argument is ignored
    if (channel >= 16) {
      lastStatus = 0x02;
      setError(70);
      return true;
    }
    if (!allocateBufferForChannel(channel)) {
      lastStatus = 0x02;
      setError(70);
      return true;
    }
    if (!checkBlock(blockTrack, blockSector)) {
      return true;
    }

    uint8_t bnr = channels[channel].buffernr;
    uint8_t *buf = buffer[bnr];
    bool isWrite = (cmd->command == "U2") || (cmd->command == "UB") ||
                   (cmd->command == "B-W");
    if (isWrite) {
      if (cmd->command == "B-W") {
        // A block written with B-W is the whole buffer, like U2 writes it;
        // its first byte carries the buffer pointer, which tells a reader how
        // many bytes of the block are valid. The buffer itself is the block,
        // so writing it after a wrapped buffer pointer needs no reordering.
        buf[0] = (channels[channel].bufferidx > 255)
                     ? 255
                     : static_cast<uint8_t>(channels[channel].bufferidx);
      }
      if (!writeSector(blockTrack, blockSector, buf, 256)) {
        return true;
      }
      bufferMeta[bnr].track = blockTrack;
      bufferMeta[bnr].sector = blockSector;
      bufferMeta[bnr].dirty = false;
      return true;
    }

    if (bufferMeta[bnr].dirty) {
      lastStatus = 0x02;
      setError(65, bufferMeta[bnr].track, bufferMeta[bnr].sector);
      return true;
    }
    if (!readSector(blockTrack, blockSector, buf)) {
      return true;
    }
    bufferMeta[bnr].track = blockTrack;
    bufferMeta[bnr].sector = blockSector;
    bufferMeta[bnr].dirty = false;
    if (cmd->command == "B-E") {
      exeSubroutine(static_cast<uint16_t>(buf - ram));
      bufferMeta[bnr].dirty = true;
    } else if (cmd->command == "B-R") {
      // Byte 0 of the block is the number of valid bytes, the data starts
      // at byte 1.
      channels[channel].bufferidx = 1;
      channels[channel].buffersize = buf[0];
    } else {
      channels[channel].bufferidx = 0;
      channels[channel].buffersize = 256;
    }
    return true;
  }

  // --------------------------------------------------------------- buffer map
  if ((cmd->command == "B-A") || (cmd->command == "B-F")) {
    // "B-A:" drive track sector. A few references show a spare argument in
    // front, so the track and sector are taken from the end of the list.
    size_t args = cmd->textArgs.size();
    size_t trackIndex = (args >= 4) ? 2 : 1;
    size_t sectorIndex = (args >= 4) ? 3 : 2;
    if (!textArg(*cmd, trackIndex, blockTrack) ||
        !textArg(*cmd, sectorIndex, blockSector)) {
      lastStatus = 0x02;
      setError(31);
      return true;
    }
    if (!checkBlock(blockTrack, blockSector)) {
      return true;
    }
    if (!readSector(18, 0, bam)) {
      return true;
    }
    if (cmd->command == "B-A") {
      if (!bamBlockFree(bam, blockTrack, blockSector)) {
        uint8_t nextTrack = 0;
        uint8_t nextSector = 0;
        findNextFreeBlock(bam, blockTrack, blockSector, nextTrack, nextSector);
        lastStatus = 0x02;
        setError(65, nextTrack, nextSector);
        return true;
      }
      bamSetBlockFree(bam, blockTrack, blockSector, false);
    } else if (bamBlockFree(bam, blockTrack, blockSector)) {
      return true; // already free
    } else {
      bamSetBlockFree(bam, blockTrack, blockSector, true);
    }
    if (!writeSector(18, 0, bam, 256)) {
      return true;
    }
    freeBlocks = freeBlocksInBam(bam);
    return true;
  }

  if (cmd->command == "B-P") {
    uint8_t index = 0;
    if (!textArg(*cmd, 0, channel) || !textArg(*cmd, 1, index)) {
      lastStatus = 0x02;
      setError(31);
      return true;
    }
    if (channel >= 16) {
      lastStatus = 0x02;
      setError(70);
      return true;
    }
    if (!allocateBufferForChannel(channel)) {
      lastStatus = 0x02;
      setError(70);
      return true;
    }
    channels[channel].bufferidx = index;
    return true;
  }

  // ------------------------------------------------------------- filesystem
  // N: formats, I: reads the disk metadata again, S: scratches files by
  // pattern and V: rebuilds the BAM.
  if (isMediumCommand(cmd->command, 'N')) {
    if (!d64attached) {
      lastStatus = 0x42;
      setError(74);
      return true;
    }
    if (writeProtected) {
      lastStatus = 0x02;
      setError(26);
      return true;
    }
    // The raw command text keeps the spaces of a disk name; the generic
    // argument split would cut it at the first space.
    std::string text = name;
    while (!text.empty() && (static_cast<unsigned char>(text.back()) <= ' ')) {
      text.pop_back();
    }
    size_t pos = 1;
    while ((pos < text.size()) &&
           std::isdigit(static_cast<unsigned char>(text[pos]))) {
      pos++;
    }
    if ((pos >= text.size()) || (text[pos] != ':')) {
      lastStatus = 0x02;
      setError(31);
      return true;
    }
    text.erase(0, pos + 1);
    std::string diskName = text;
    std::string id;
    size_t comma = text.find(',');
    if (comma != std::string::npos) {
      diskName = text.substr(0, comma);
      std::string rest = text.substr(comma + 1);
      size_t nextComma = rest.find(',');
      id = (nextComma == std::string::npos) ? rest : rest.substr(0, nextComma);
    }
    if (diskName.empty()) {
      lastStatus = 0x02;
      setError(31);
      return true;
    }
    if (!formatDisk(diskName, id, !id.empty())) {
      return true;
    }
    lastStatus = 0;
    setError(0);
    return true;
  }
  if (isMediumCommand(cmd->command, 'I')) {
    if (!d64attached) {
      lastStatus = 0x42;
      setError(74);
      return true;
    }
    if (!readBam()) {
      lastStatus = 0x42;
      setError(66);
      return true;
    }
    lastStatus = 0;
    setError(0);
    return true;
  }
  if (cmd->command == "S") {
    if (cmd->textArgs.empty()) {
      lastStatus = 0x02;
      setError(31);
      return true;
    }
    if (!d64attached) {
      lastStatus = 0x42;
      setError(74);
      return true;
    }
    if (writeProtected) {
      lastStatus = 0x02;
      setError(26);
      return true;
    }
    int scratched = scratchFiles(cmd->textArgs);
    if (scratched < 0) {
      return true;
    }
    lastStatus = 0;
    setError(1, static_cast<uint8_t>(scratched), 0);
    return true;
  }
  if (cmd->command == "V") {
    if (!d64attached) {
      lastStatus = 0x42;
      setError(74);
      return true;
    }
    if (writeProtected) {
      lastStatus = 0x02;
      setError(26);
      return true;
    }
    if (!validateDisk()) {
      return true;
    }
    lastStatus = 0;
    setError(0);
    return true;
  }

  // ---------------------------------------------------------------- user
  // commands
  int jumpAddress = userJumpAddress(cmd->command);
  if (jumpAddress >= 0) {
    exeSubroutine(static_cast<uint16_t>(jumpAddress));
    return true;
  }
  if (cmd->command == "U0") {
    return true; // a 1541 keeps its vectors in ROM, nothing to restore
  }
  if ((cmd->command == "U9") || (cmd->command == "UI") ||
      (cmd->command == "UJ") || (cmd->command == "U")) {
    // "U:" arrives here as "U", the colon is the argument separator.
    resetState();
    setError(73);
    return true;
  }
  // The 1541 patches its NMI vector for the serial bus speed commands; its
  // ROM accepts "U+" and "U-" for them. "UI+"/"UI-" is the same toggle.
  if ((cmd->command == "UI+") || (cmd->command == "UI-") ||
      (cmd->command == "U+") || (cmd->command == "U-")) {
    return true; // serial bus speed, not modelled
  }

  PlatformManager::getInstance().log(LOG_ERROR, TAG, "unknown command: %s",
                                     name.c_str());
  lastStatus = 0x02;
  setError(31);
  return true;
}

uint8_t Floppy::iecin() {
  if (!talking) {
    return 0;
  }
  if (triggererrorchannel) {
    if (errmessageidx < errmessagelen) {
      uint8_t byte = errmessage[errmessageidx++];
      if (errmessageidx >= errmessagelen) {
        lastStatus = 0x40; // EOI together with the closing carriage return
      }
      return byte;
    }
    lastStatus = 0x40; // EOI
    triggererrorchannel = false;
    PlatformManager::getInstance().log(LOG_INFO, TAG, "errmessage sent!");
    return 0;
  }
  uint8_t cursec = currentSecondary;
  // PlatformManager::getInstance().log(
  //     LOG_INFO, TAG, "iecin, currentSecondary=%d", currentSecondary);
  lastStatus = 0;
  setError(0);
  if (!channels[cursec].isOpen) {
    lastStatus = 0x42; // file not found
    setError(62);
    return 0;
  }
  // send bytes to the c64
  if (channels[cursec].bufferidx >= channels[cursec].buffersize) {
    if (channels[cursec].isBlock) {
      lastStatus = 0x40; // end of the buffer
      return 0;
    }
    if (d64attached) {
      if (triggercmdchannel) {
        // The command produced the data in this buffer (M-R and the like) and
        // it is used up: the next read is the end of the data, not a byte from
        // behind the buffer. On another channel the flag is only a leftover
        // from an earlier command and must not stop a directory or file read.
        triggercmdchannel = false;
        if (cursec == 15) {
          lastStatus = 0x40; // EOI
          return 0;
        }
      }
      if (channels[cursec].isDirectory) {
        // Load the next line. A directory block without entries (the last
        // directory sector) is not a byte of the listing; go on to the next
        // line until one carries text.
        do {
          if (readNextDirBlk(cursec)) {
            return 0;
          }
        } while (channels[cursec].buffersize == 0);
      } else {
        if (readNextFileBlk(cursec)) {
          return 0;
        }
      }
    } else {
      if (directLoad()) {
        return 0;
      }
    }
  }
  if (channels[cursec].buffernr >= 5) {
    if (!allocateBufferForChannel(cursec)) {
      PlatformManager::getInstance().log(
          LOG_ERROR, TAG, "iecin: cannot allocate buffer for channel %d",
          cursec);
      lastStatus = 0x02;
      setError(70);
      return 0;
    }
  }
  uint8_t *buf = buffer[channels[cursec].buffernr];
  uint8_t byte = buf[channels[cursec].bufferidx];
  channels[cursec].bufferidx++;
  if (iecindebug) {
    PlatformManager::getInstance().log(LOG_INFO, TAG, "iecin byte: %x", byte);
  }
  return byte;
}

bool wildcard_match(const char *text, const char *pattern) {
  const char *retry_text = nullptr;
  const char *retry_pattern = nullptr;
  while (*text) {
    if (*pattern == '*') {
      retry_pattern = ++pattern;
      retry_text = text;
    } else if (*pattern == '?' || *text == *pattern) {
      pattern++;
      text++;
    } else if (retry_text) {
      pattern = retry_pattern;
      text = ++retry_text;
    } else {
      return false;
    }
  }
  while (*pattern == '*') {
    pattern++;
  }
  return !*pattern;
}

// A file name as it arrives on the bus: an optional "@" (replace without the
// FILE EXISTS check), an optional drive number in front ("0:"), the name, and
// then an optional file type and data mode after commas: "NAME,P,W".
struct ParsedFileName {
  std::string name;
  uint8_t type = 0; // 0: not given, 0x82 PRG, 0x81 SEQ, 0x83 USR
  char mode = 0;    // 0: default, 'R', 'W', 'A'
  bool replace = false;
  bool valid = true;
};

static ParsedFileName parseFileName(const std::string &raw) {
  ParsedFileName result;
  std::string text = raw;
  if (!text.empty() && (text[0] == '@')) {
    result.replace = true;
    text.erase(0, 1);
  }
  size_t colon = text.find(':');
  if ((colon != std::string::npos) && (colon >= 1) && (colon <= 2)) {
    bool digits = true;
    for (size_t i = 0; i < colon; i++) {
      if (!std::isdigit(static_cast<unsigned char>(text[i]))) {
        digits = false;
        break;
      }
    }
    if (digits) {
      text.erase(0, colon + 1);
    }
  }
  auto upper = [](char c) {
    return static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  };
  auto isMode = [&upper](char c) {
    char u = upper(c);
    return (u == 'R') || (u == 'W') || (u == 'A');
  };
  auto isType = [&upper](char c) {
    char u = upper(c);
    return (u == 'P') || (u == 'S') || (u == 'U') || (u == 'L');
  };
  size_t comma = text.rfind(',');
  if (comma != std::string::npos) {
    std::string tail = text.substr(comma + 1);
    if ((tail.size() == 1) && isMode(tail[0])) {
      result.mode = upper(tail[0]);
      text.erase(comma);
    }
  }
  comma = text.rfind(',');
  if (comma != std::string::npos) {
    std::string tail = text.substr(comma + 1);
    if ((tail.size() == 1) && isType(tail[0])) {
      switch (upper(tail[0])) {
      case 'P':
        result.type = 0x82;
        break;
      case 'S':
        result.type = 0x81;
        break;
      case 'U':
        result.type = 0x83;
        break;
      default:
        result.valid = false; // REL files are not modelled
        break;
      }
      text.erase(comma);
    }
  }
  result.name = text;
  return result;
}

void Floppy::iecout(uint8_t value) {
  // With ATN released the C64 sends data instead of commands. A block
  // channel stores it in its buffer at the current pointer, a file that is
  // being written appends it to its sector.
  if (!atnAsserted && !collectName && listening && (currentSecondary != 15) &&
      channels[currentSecondary].isOpen &&
      (channels[currentSecondary].buffernr < 5)) {
    Channel &channel = channels[currentSecondary];
    if (channel.isBlock) {
      // The buffer pointer of a block access channel is eight bits wide, like
      // the one on the drive: writing past the end wraps around to the start
      // of the buffer instead of dropping the rest.
      uint8_t index = static_cast<uint8_t>(channel.bufferidx);
      channel.bufferidx = static_cast<uint8_t>(index + 1);
      buffer[channel.buffernr][index] = value;
      if (channel.bufferidx == 0) {
        // The pointer wrapped, so the whole buffer has been written.
        channel.buffersize = 256;
      } else if (channel.buffersize < channel.bufferidx) {
        channel.buffersize = channel.bufferidx;
      }
      return;
    }
    if (channel.isWriting) {
      if (channel.hostWrite) {
        uint8_t byte = value;
        if (channel.file && (channel.file->write(&byte, 1) != 1)) {
          channel.writeFailed = true;
        }
      } else {
        writeFileByte(currentSecondary, value);
      }
      return;
    }
  }
  if (collectName) {
    // $3f is a legal filename character: the "?" wildcard of CBM DOS. Only
    // the UNLISTEN command ends the name, and the KERNAL sends that one with
    // ATN asserted. A name such as "01STG???????????" (16 characters) of the
    // Role cracks must therefore not be cut at its first '?'.
    if (atnAsserted && (value == 0x3f)) {
      // end of filename
      collectName = false;
      // Every command starts out as a success. A command that fails below
      // sets its own error, which survives until it is read; anything that
      // succeeds leaves the message at OK, so no stale error from an earlier
      // command is ever reported again.
      setError(0);
      PlatformManager::getInstance().log(LOG_INFO, TAG, "name = %s!",
                                         name.c_str());
      bool blockName = !name.empty() && (name[0] == '#');
      bool commandName = (currentSecondary == 15);
      ParsedFileName parsed;
      bool wantsWrite = false;
      if (!blockName && !commandName) {
        parsed = parseFileName(name);
        if (parsed.valid) {
          // Secondary address 1 is the SAVE channel; a ",W" or ",A" suffix
          // asks for writing on any channel. A ",R" always reads.
          wantsWrite = (parsed.mode == 'W') || (parsed.mode == 'A') ||
                       ((parsed.mode == 0) && (currentSecondary == 1));
          name = parsed.name;
        } else {
          lastStatus = 0x02;
          setError(31); // REL files are not modelled
          channels[currentSecondary].isOpen = false;
          channels[currentSecondary].isWriting = false;
        }
      }
      if (!blockName && !commandName && !parsed.valid) {
        // The name was rejected above.
      } else if (blockName) {
        // A block access channel: "#" takes the next free buffer, "#n" the
        // one with that number.
        uint8_t wanted = 0xff;
        bool valid = true;
        if (name.size() > 1) {
          try {
            unsigned long parsed = std::stoul(name.substr(1));
            if (parsed > 4) { // a 1541 has buffers 0 to 4
              valid = false;
            } else {
              wanted = static_cast<uint8_t>(parsed);
            }
          } catch (const std::exception &) {
            valid = false;
          }
        }
        if (!valid || !allocateBufferForChannel(currentSecondary, wanted)) {
          lastStatus = 0x02;
          setError(valid ? 70 : 31);
          channels[currentSecondary].isOpen = false;
        } else {
          channels[currentSecondary].isOpen = true;
          channels[currentSecondary].isBlock = true;
          channels[currentSecondary].isWriting = false;
          channels[currentSecondary].bufferidx = 1;
          channels[currentSecondary].buffersize = 256;
          lastStatus = 0;
          setError(0);
        }
      } else if (wantsWrite) {
        Channel &channel = channels[currentSecondary];
        if (!d64attached) {
          // No image: save the program as a .prg next to the emulator, the
          // same file the direct load reads. The KERNAL sends the load
          // address as the first two bytes, so the bytes go out unchanged.
          std::string filename = parsed.name;
          for (char &c : filename) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
          }
          if (filename.empty()) {
            lastStatus = 0x02;
            setError(31);
            channel.isOpen = false;
            channel.isWriting = false;
          } else if (!channel.file->open(Config::PATH + filename + ".prg",
                                         "wb")) {
            lastStatus = 0x02;
            setError(25);
            channel.isOpen = false;
            channel.isWriting = false;
          } else {
            channel.hostWrite = true;
            channel.writeFailed = false;
            channel.isWriting = true;
            channel.isBlock = false;
            channel.isDirectory = false;
            channel.writeName = filename;
            channel.bufferidx = 0;
            channel.buffersize = 0;
            channel.isOpen = true;
            lastStatus = 0;
            setError(0);
          }
        } else if (!beginWriteFile(currentSecondary, parsed.name, parsed.type,
                                   parsed.mode == 'A', parsed.replace)) {
          channel.isOpen = false;
          channel.isWriting = false;
        }
      } else if (currentSecondary == 15) {
        // Commands work whether or not a disk is inserted.
        if (listening) {
          PlatformManager::getInstance().log(LOG_INFO, TAG,
                                             "triggercmdchannel");
          handleCmdChannel();
          triggercmdchannel = true;
        }
      } else if (d64attached) {
        if (name == "$") {
          // The listing keeps its scan position and line state on the channel
          // it was opened on, so another open does not disturb it.
          uint8_t channel = currentSecondary;
          if (!allocateBufferForChannel(channel)) {
            lastStatus = 0x02;
            setError(70);
            channels[channel].isOpen = false;
          } else {
            channels[channel].isOpen = true;
            channels[channel].isBlock = false;
            channels[channel].isWriting = false;
            channels[channel].isDirectory = true;
            channels[channel].dirState = 1;
            channels[channel].dirAddr = 0;
            channels[channel].listTrack = dirTrack;
            channels[channel].listSector = dirSector;
            channels[channel].bufferidx = 0;
            channels[channel].buffersize = 0;
          }
        } else {
          lastStatus = 0;
          setError(0);
          uint8_t scanTrack = dirTrack;
          uint8_t scanSector = dirSector;
          uint8_t entryTrack = 0;
          uint8_t entrySector = 0;
          bool found = false;
          while ((scanTrack != 0) && (!found)) {
            uint8_t *buf = buffer[channels[currentSecondary].buffernr];
            found = iterateDirectoryBlk(
                name, buf, scanTrack, scanSector, entryTrack, entrySector,
                [&](const std::string &entryName, const std::string &search,
                    const uint16_t blocks, const uint8_t fileType) {
                  (void)blocks;
                  (void)fileType;
                  return wildcard_match(entryName.c_str(), search.c_str());
                });
          }
          if (!found) {
            lastStatus = 0x42; // file not found
            setError(62);
            channels[currentSecondary].isOpen = false;
          } else {
            channels[currentSecondary].readTrack = entryTrack;
            channels[currentSecondary].readSector = entrySector;
            channels[currentSecondary].isOpen = true;
            channels[currentSecondary].isDirectory = false;
            channels[currentSecondary].bufferidx = 0;
            channels[currentSecondary].buffersize = 0;
          }
        }
      } else { // "direct" load
        for (auto &c : name) {
          c = tolower(c);
        }
        lastStatus = 0;
        setError(0);
        std::string filename = Config::PATH + name + ".prg";
        if (!channels[0].file->open(filename, "rb")) {
          PlatformManager::getInstance().log(LOG_INFO, TAG, "cannot open file");
          channels[0].isOpen = false;
          lastStatus = 0x42; // file not found
          setError(62);
        } else {
          channels[0].isOpen = true;
          channels[0].bufferidx = 0;
          channels[0].buffersize = 0;
          allocateBufferForChannel(0);
        }
      }
    } else {
      // get next char for filename
      name += static_cast<char>(value);
    }
  }
  // The bus commands (LISTEN, TALK, SECOND, CLOSE, OPEN) are sent with ATN
  // asserted. A byte that arrives with ATN released is data for the addressed
  // channel; if nothing takes it, it is dropped. It must never be read as a
  // command, or the data of a write would look like OPEN/CLOSE bytes.
  if (atnAsserted && !collectName) {
    uint8_t cmd = value & 0xf0;
    if (value == 0x20 + device) {
      listening = true;
      talking = false;
    } else if (value == 0x3f) {
      // End of a command or filename. The error message is left alone: a
      // failed OPEN must still report FILE NOT FOUND on the error channel,
      // which is where the KERNAL looks right after it. The transfer status
      // itself is over, and a leftover EOI bit would make the next CHRIN
      // return a carriage return without reading the drive.
      lastStatus = 0;
      listening = false;
    } else if (value == 0x40 + device) {
      talking = true;
      listening = false;
    } else if (value == 0x5f) {
      // UNTALK ends the read transfer. The end-of-data bit of that transfer
      // must not stay in ST: the KERNAL never reads the drive again as long
      // as ST is not zero ($F1AD) and answers every CHRIN with a carriage
      // return instead. A program that reads the error channel and then a
      // file channel (the block loader of Lode Runner does) would only see
      // carriage returns. UNLISTEN already clears the status for the same
      // reason.
      triggererrorchannel = false;
      talking = false;
      lastStatus = 0;
    } else if (cmd == 0x60) {
      currentSecondary = value & 0x0f;
      if ((currentSecondary == 15) &&
          (channels[15].bufferidx >= channels[15].buffersize)) {
        if (talking) {
          errmessageidx = 0;
          channels[15].hasChannelName = false;
          channels[15].isOpen = true;
          triggererrorchannel = true;
        } else if (listening) {
          allocateBufferForChannel(15);
          channels[15].hasChannelName = true;
          channels[15].isOpen = true;
          name = "";
          collectName = true;
        }
      }
    } else if (cmd == 0xe0) {
      currentSecondary = value & 0x0f;
      if (channels[currentSecondary].isWriting) {
        finishWriteFile(currentSecondary);
      }
      releaseBufferForChannel(currentSecondary);
      channels[currentSecondary].hasChannelName = false;
      channels[currentSecondary].isOpen = false;
      channels[currentSecondary].isWriting = false;
      channels[currentSecondary].hostWrite = false;
      channels[currentSecondary].isDirectory = false;
      channels[currentSecondary].readTrack = 0;
      channels[currentSecondary].readSector = 0;
      // A closed channel leaves no end-of-data flag behind; otherwise the
      // next CHRIN would return a carriage return without reading the drive
      // (ST bit 6 tells it that the data is over).
      lastStatus = 0;
      name = "";
    } else if (cmd == 0xf0) {
      currentSecondary = value & 0x0f;
      if (!allocateBufferForChannel(currentSecondary)) {
        channels[currentSecondary].isOpen = false;
        PlatformManager::getInstance().log(
            LOG_ERROR, TAG, "no free buffer for channel %d", currentSecondary);
        return;
      }
      channels[currentSecondary].hasChannelName = true;
      channels[currentSecondary].isOpen = true;
      // Whether this channel reads or writes is decided when the name is
      // complete: secondary address 1 means SAVE, a ",W"/",A" suffix on any
      // channel means writing, everything else reads.
      channels[currentSecondary].isBlock = false;
      channels[currentSecondary].isWriting = false;
      channels[currentSecondary].hostWrite = false;
      channels[currentSecondary].isDirectory = false;
      channels[currentSecondary].readTrack = 0;
      channels[currentSecondary].readSector = 0;
      name = "";
      collectName = true;
    }
  }
}

uint16_t Floppy::load(const std::string &filename, uint8_t *ram) {
  std::string path = Config::PATH + filename;
  if (!sysfile->open(path, "rb")) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG, "cannot open file %s",
                                       path.c_str());
    return 0;
  }
  PlatformManager::getInstance().feedWDT();
  uint8_t buf[256];
  if (sysfile->read(buf, 2) != 2) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "not a prg file (header too short)");
    return 0;
  }
  uint8_t addrLow = buf[0], addrHigh = buf[1];
  uint16_t addr = addrLow | (addrHigh << 8);
  uint16_t startAddr = addr;
  uint16_t bytesRead;
  PlatformManager::getInstance().feedWDT();
  while ((bytesRead = sysfile->read(buf, sizeof(buf))) > 0) {
    PlatformManager::getInstance().feedWDT();
    for (uint16_t i = 0; i < bytesRead; i++) {
      ram[addr++] = buf[i];
    }
  }
  sysfile->close();
  PlatformManager::getInstance().feedWDT();
  // The KERNAL keeps the start and the end of the file it just loaded in
  // $ac-$af: $fb90 stores $c1/$c2 at $ac/$ad, and $f591 adds the length for
  // $ae/$af. A program that relocates or unpacks itself reads those pointers,
  // so a file loaded from the host has to set them as well - with them still
  // at zero the unpacker copies from $0000 and runs over its own code.
  ram[0xac] = startAddr & 0xff;
  ram[0xad] = (startAddr >> 8) & 0xff;
  ram[0xae] = addr & 0xff;
  ram[0xaf] = (addr >> 8) & 0xff;
  return addr;
}

bool Floppy::save(const std::string &filename, uint8_t *ram, uint16_t startaddr,
                  uint16_t endaddr) {
  std::string path = Config::PATH + filename;
  if (!sysfile->open(path, "wb")) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG, "cannot open file %s",
                                       path.c_str());
    return false;
  }
  uint8_t buf[2];
  buf[0] = startaddr & 0xff;
  buf[1] = (startaddr >> 8) & 0xff;
  if (sysfile->write(buf, 2) != 2) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG, "could not write file");
    return false;
  }
  uint16_t length = endaddr - startaddr;
  if (sysfile->write(ram + startaddr, length) != length) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG, "could not write file");
    return false;
  }
  sysfile->close();
  return true;
}

void Floppy::rmPrgFromFilename(std::string &filename) {
  if (filename.size() > 4 &&
      filename.compare(filename.size() - 4, 4, ".prg") == 0) {
    filename.erase(filename.size() - 4);
  }
}

bool Floppy::listnextentry(std::string &name, bool start) {
  return sysfile->listnextentry(name, start);
}

uint8_t Floppy::getMem(uint16_t addr) {
  if (userCodeRunning && (lastUserCodeIo == 0) && (addr >= 0x1800) &&
      (addr <= 0x1fff)) {
    // VIA1 ($1800, the disk controller) and VIA2 ($1c00, the serial bus) are
    // not emulated, so code that talks to them cannot work here.
    lastUserCodeIo = addr;
  }
  if (addr < 0x0800) {
    return ram[addr];
  } else if (addr >= 0xc000) {
    return rom_1541[addr - 0xc000];
  }
  return 0;
}

void Floppy::setMem(uint16_t addr, uint8_t val) {
  if (addr < 0x0800) {
    ram[addr] = val;
  }
}

#ifdef USE_DEBUGGER
void Floppy::logDebugInfo() {
  if (!execdebug) {
    return;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG,
                                     "pc: %2x, cmd: %s, a: %x, x: %x, y: %x, "
                                     "sp: %x, sr: %x, arg1 = %x, arg2 = %x",
                                     pc, cmdName[getMem(pc)], a, x, y, sp, sr,
                                     getMem(pc + 1), getMem(pc + 2));
}
#endif

void Floppy::exeSubroutine(uint16_t regpc) {
  sp = 0xff;
  uint32_t budget = MAX_EXE_INSTRUCTIONS;
  uint8_t tsp = sp;
  pc = regpc;
  lastUserCodeIo = 0;
  lastUserCodeInstructions = 0;
  userCodeRunning = true;
  bool needsHardware = false;
  while (budget != 0) {
    budget--;
    lastUserCodeInstructions++;
#ifdef USE_DEBUGGER
    logDebugInfo();
#endif
    uint8_t nextopc = getMem(pc++);
    if (lastUserCodeIo != 0) {
      needsHardware = true;
      break;
    }
    if ((nextopc == 0x00) || ((sp == tsp) && (nextopc == 0x60))) { // brk or rts
      break;
    }
    execute(nextopc);
    if (lastUserCodeIo != 0) {
      needsHardware = true;
      break;
    }
  }
  userCodeRunning = false;
  if (needsHardware) {
    // A fast loader or a copy protection routine waits on the VIA chips,
    // which this drive does not have. Give up at once and say why.
    PlatformManager::getInstance().log(
        LOG_WARN, TAG,
        "user code needs the drive hardware at %x, which is not emulated "
        "(stopped at pc = %x)",
        lastUserCodeIo, pc);
    lastStatus = 0x42;
    setError(74);
  } else if (budget == 0) {
    // User code runs inside the C64's execution, so it cannot wait for
    // anything. Say where it got stuck instead of hanging the emulator.
    PlatformManager::getInstance().log(
        LOG_WARN, TAG,
        "user code ran %u instructions without returning, stopped at pc = %x",
        MAX_EXE_INSTRUCTIONS, pc);
    lastStatus = 0x42;
    setError(74);
  }
}

void Floppy::run() {}
