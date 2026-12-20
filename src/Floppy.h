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
#ifndef FLOPPY_H
#define FLOPPY_H

#include "CPU6502.h"
#include "IDebugBus.h"
#include "fs/FileDriver.h"
#include "platform/PlatformManager.h"
#include <fstream>
#include <memory>
#include <string>
#include <vector>

class Floppy : public CPU6502 {
private:
  static constexpr uint8_t sectorsPerTrack[41] = {
      0,  21, 21, 21, 21, 21, 21, 21, 21, 21,
      21, 21, 21, 21, 21, 21, 21, 21,        // 1–17
      19, 19, 19, 19, 19, 19, 19,            // 18–24
      18, 18, 18, 18, 18, 18,                // 25–30
      17, 17, 17, 17, 17, 17, 17, 17, 17, 17 // 31–40
  };

  struct BufferMeta {
    bool dirty = false;
    uint8_t track = 0;
    uint8_t sector = 0;
  };

  struct Channel {
    std::unique_ptr<FileDriver> file;
    uint8_t buffernr;
    bool hasChannelName;
    bool isOpen = false;
    bool isBlock = false; // opened as "#", a block access buffer
    // The read position in the buffer. File reads count up to 256 so that
    // running past the data can be detected; a block access channel uses the
    // low byte only, because its pointer is eight bits wide like the drive's
    // and wraps around after 256 bytes.
    uint16_t bufferidx;
    uint16_t buffersize;
    // A file that is being written (SAVE) keeps its state here: the name, the
    // block that is being filled, the first block for the directory entry and
    // how many bytes of the current block are used.
    bool isWriting = false;
    // writing a .prg to the host because no image is attached
    bool hostWrite = false;
    bool writeFailed = false;
    bool writeAppend = false;
    std::string writeName;
    uint8_t writeType = 0x82; // PRG, closed
    uint8_t writeTrack = 0;
    uint8_t writeSector = 0;
    uint8_t writeStartTrack = 0;
    uint8_t writeStartSector = 0;
    uint8_t writeEntryTrack = 0; // where the entry of an appended file lives
    uint8_t writeEntrySector = 0;
    uint8_t writeEntrySlot = 0;
    uint16_t writeBytes = 0;
    uint16_t writeBlocks = 0;
    // Reading a file keeps its position in the sector chain here, so several
    // files can be open at the same time.
    uint8_t readTrack = 0;
    uint8_t readSector = 0;
    // A "$" channel lists the directory with its own scan position and line
    // state, which also lets it stay open while another file is opened.
    bool isDirectory = false;
    uint8_t dirState = 0;
    uint16_t dirAddr = 0;
    uint8_t listTrack = 0;
    uint8_t listSector = 0;
  };

  std::unique_ptr<FileDriver> d64file;
  // a copy of the BAM sector, kept in emulator state rather than in one of
  // the five buffers, so that all of them stay available to the channels
  uint8_t bam[256];
  uint8_t *buffer[5];
  BufferMeta bufferMeta[5];
  uint8_t errmessage[48];
  // the length served from errmessage, including the closing carriage return
  uint8_t errmessagelen = 0;
  uint8_t errmessageidx;
  uint16_t freeBlocks;
  uint8_t dirTrack;
  uint8_t dirSector;
  Channel channels[16];
  std::string name;
  uint8_t device = 8;
  // the image is open read/write unless the file could only be opened "rb"
  bool writeProtected = false;
  bool userCodeRunning = false;
  // 35 or 40, taken from the size of the image in attach()
  uint8_t numTracks = 35;
  bool listening = false;
  bool talking = false;
  uint8_t currentSecondary = 0;
  bool collectName = false;
  bool triggererrorchannel = false;
  bool triggercmdchannel = false;
  IDebugBus *debugBus;

  uint8_t ram[0x800];

  int64_t calcOffset(uint8_t track, uint8_t sector) {
    int64_t off = 0;
    for (uint8_t t = 1; t < track; ++t) {
      off += static_cast<int64_t>(sectorsPerTrack[t]) * 256;
    }
    off += static_cast<int64_t>(sector) * 256;
    return off;
  }

  bool checkBlock(uint8_t track, uint8_t sector);
  bool readSector(uint8_t track, uint8_t sector, uint8_t *dst);
  bool writeSector(uint8_t track, uint8_t sector, const uint8_t *src,
                   uint16_t count);
  uint16_t freeBlocksInBam(const uint8_t *bam);
  bool readBam();
  void findNextFreeBlock(const uint8_t *bam, uint8_t track, uint8_t sector,
                         uint8_t &nextTrack, uint8_t &nextSector);

  // Walks one directory sector. The scan position and the T/S of the entry
  // that the callback looked at are passed in by the caller, so a search for
  // a file to open does not disturb the scan of an open directory listing.
  template <typename Callback>
  bool iterateDirectoryBlk(const std::string &filename, uint8_t *buf,
                           uint8_t &iterTrack, uint8_t &iterSector,
                           uint8_t &entryTrack, uint8_t &entrySector,
                           Callback cb) {
    if (iterTrack != 0) {
      if (!d64file->seek(calcOffset(iterTrack, iterSector), SEEK_SET)) {
        PlatformManager::getInstance().log(LOG_ERROR, "Floppy",
                                           "unsuccessful seek operation");
        return false;
      }
      if (d64file->read(buf, 256) == 0) {
        PlatformManager::getInstance().log(LOG_ERROR, "Floppy",
                                           "unsuccessful read operation");
        return false;
      }
      iterTrack = buf[0];
      iterSector = buf[1];
      for (uint8_t e = 0; e < 8; e++) {
        uint8_t base = e * 32;
        uint8_t fileType = buf[base + 2];
        uint8_t fileTypeE = fileType & 0x0f;
        entryTrack = buf[base + 3];
        entrySector = buf[base + 4];
        std::string fname;
        for (uint8_t i = 0; i < 16; i++) {
          uint8_t b = buf[base + 5 + i];
          if (b == 160) {
            break;
          }
          fname.push_back(b);
        }
        if ((fileTypeE < 1) || (fileTypeE > 4)) {
          continue;
        }
        uint16_t blocks = buf[base + 30] + (buf[base + 31] << 8);
        if (cb(fname, filename, blocks, fileType)) {
          return true;
        }
      }
    }
    return false;
  }

  bool readNextDirBlk(uint8_t channel);
  bool readNextFileBlk(uint8_t channel);
  bool handleCmdChannel();
  bool directLoad();
  // writing a file to the image (SAVE): the open, the data phase and CLOSE
  bool beginWriteFile(uint8_t channel, const std::string &filename,
                      uint8_t type, bool append, bool replace);
  void writeFileByte(uint8_t channel, uint8_t value);
  bool finishWriteFile(uint8_t channel);
  bool allocateWriteBlock(uint8_t channel);
  bool findFreeBlockForWrite(uint8_t &track, uint8_t &sector);
  bool findDirectoryEntry(const std::string &filename, uint8_t &entryTrack,
                          uint8_t &entrySector, uint8_t &slot);
  bool addDirectoryEntry(uint8_t channel);
  bool updateDirectoryEntry(uint8_t channel);
  void fillDirectoryEntry(uint8_t *sector, uint8_t slot, uint8_t channel);
  void freeFileChain(uint8_t track, uint8_t sector);
  // filesystem commands: scratch files by pattern, rebuild the BAM
  int scratchFiles(const std::vector<std::string> &patterns);
  bool validateDisk();
  bool formatDisk(const std::string &name, const std::string &id,
                  bool lowLevel);
  void initChannels();
  void initAttach();
#ifdef USE_DEBUGGER
  void logDebugInfo();
#endif
  void exeSubroutine(uint16_t regpc);
  void setError(uint8_t code, uint8_t blockTrack = 0, uint8_t blockSector = 0);
  bool allocateBufferForChannel(uint8_t channel, uint8_t wanted = 0xff);
  void releaseBufferForChannel(uint8_t channel);
  bool writeBufferToDisk(uint8_t bufferId);

public:
  static std::unique_ptr<FileDriver> sysfile;

  Floppy(IDebugBus *debug = nullptr) : debugBus(debug) {}

  bool iecindebug = false;
#ifdef USE_DEBUGGER
  // log every instruction of executed user code (U3-U8, M-E, B-E)
  bool execdebug = false;
#endif
  // the drive hardware address the last executed user code asked for, 0 if
  // it never touched the unemulated VIA chips, for the tests and for logging
  uint16_t lastUserCodeIo = 0;
  // the ATN line of the serial bus: asserted for the bus addressing bytes
  // (LISTEN, TALK, SECOND, UNLISTEN) and released for the data bytes
  bool atnAsserted = true;
  // how many instructions the last executed user code ran
  uint32_t lastUserCodeInstructions = 0;
  static bool fsinitialized;

  bool d64attached = false;
  uint8_t lastStatus = 0;

  void init(uint8_t device);
  // A drive reset: drops channels and buffers and clears the drive RAM, but
  // keeps an attached image inserted.
  void resetState();
  // ATN is asserted while the KERNAL sends the serial bus addressing bytes
  void setAtn(bool asserted) { atnAsserted = asserted; }
  bool attach(const std::string &filename);
  void detach();
  uint8_t iecin();
  void iecout(uint8_t value);
  uint16_t load(const std::string &filename, uint8_t *ram);
  bool save(const std::string &filename, uint8_t *ram, uint16_t startaddr,
            uint16_t endaddr);
  void rmPrgFromFilename(std::string &filename);
  bool listnextentry(std::string &name, bool start);

  uint8_t getMem(uint16_t addr) override;
  void setMem(uint16_t addr, uint8_t val) override;
  void run() override;
};
#endif // FLOPPY_H
