# Host side tests for the 6502 core and the CIAs.
#
#     make test      (from the project root)
#     make run       (from this directory)
#
# cpu_functional_test runs Klaus Dormann's functional test suite, which checks
# what every documented instruction leaves behind.
#
# cpu_65x02_test runs single step cases from SingleStepTests/65x02, which also
# covers instruction timing. It is run twice: once for the undocumented
# opcodes and once for the documented ones, whose cycle counts nothing else
# checks.
#
# cia_test checks the 6526 timers, interrupt latches and the time-of-day clock.
# It needs no hardware and no wall clock, the tests advance the timers by hand.
#
# The data files are vendored here so the tests run without network access.

CXX      ?= g++
CXXFLAGS ?= -std=gnu++17 -Wall -Wextra -O2 -g -I../src

HEADERS = TestCpu.h ../src/CPU6502.h

.PHONY: run klaus undocumented documented cia vic sid floppy c64sys joystick \
        audio clean

run: klaus undocumented documented cia vic sid floppy c64sys joystick audio

klaus: cpu_functional_test
	./cpu_functional_test 6502_functional_test.bin

undocumented: cpu_65x02_test
	./cpu_65x02_test 65x02_undocumented.bin

documented: cpu_65x02_test
	./cpu_65x02_test 65x02_documented.bin

cia: cia_test
	./cia_test

vic: vic_test
	./vic_test

sid: sid_test
	./sid_test

floppy: floppy_test
	./floppy_test

c64sys: c64sys_test
	./c64sys_test

# Pure logic, no SDL and no hardware: the header only needs <cstdint>.
joystick: joystick_test
	./joystick_test

# The ring buffer between the emulation and the DAC DMA plus the 16 to 8 bit
# conversion of the CYD. Also pure logic, no ESP-IDF and no hardware.
audio: audio_test
	./audio_test

cpu_functional_test: cpu_functional_test.cpp $(HEADERS) ../src/CPU6502.cpp
	$(CXX) $(CXXFLAGS) -o $@ cpu_functional_test.cpp ../src/CPU6502.cpp

cpu_65x02_test: cpu_65x02_test.cpp $(HEADERS) ../src/CPU6502.cpp
	$(CXX) $(CXXFLAGS) -o $@ cpu_65x02_test.cpp ../src/CPU6502.cpp

cia_test: cia_test.cpp ../src/CIA.h ../src/CIA.cpp
	$(CXX) $(CXXFLAGS) -o $@ cia_test.cpp ../src/CIA.cpp

# The whole machine, for the memory map and I/O routing test.
C64SYS_SRCS = c64sys_test.cpp ../src/C64Sys.cpp ../src/CPU6502.cpp \
              ../src/VIC.cpp ../src/SID.cpp ../src/CIA.cpp \
              ../src/Floppy.cpp ../src/ExternalCmds.cpp ../src/Hooks.cpp \
              ../src/Snapshot.cpp ../src/FileConfig.cpp \
              ../src/debug/Debugger.cpp \
              ../src/joystick/JoystickFactory.cpp ../src/fs/LinuxFile.cpp \
              ../src/roms/RomSet.cpp ../src/roms/open/OpenRoms.cpp

C64SYS_HEADERS = ../src/C64Sys.h ../src/CPU6502.h ../src/VIC.h ../src/CIA.h \
                 ../src/Floppy.h ../src/ExternalCmds.h \
                 ../src/debug/Debugger.h TestPlatform.h

# The VIC and the SID include Config.h and the driver factories.
# LINUX_NODISPLAY gives them headless drivers, so no SDL and no window.
HOSTFLAGS = -DPLATFORM_LINUX -DLINUX_NODISPLAY

vic_test: vic_test.cpp ../src/VIC.h ../src/VIC.cpp ../src/Config.h
	$(CXX) $(CXXFLAGS) $(HOSTFLAGS) -o $@ vic_test.cpp ../src/VIC.cpp

sid_test: sid_test.cpp ../src/SID.h ../src/SID.cpp ../src/Config.h
	$(CXX) $(CXXFLAGS) $(HOSTFLAGS) -o $@ sid_test.cpp ../src/SID.cpp

c64sys_test: $(C64SYS_SRCS) $(C64SYS_HEADERS)
	$(CXX) $(CXXFLAGS) $(HOSTFLAGS) -pthread -o $@ $(C64SYS_SRCS)

floppy_test: floppy_test.cpp ../src/Floppy.h ../src/Floppy.cpp \
             ../src/roms/RomSet.cpp ../src/roms/open/OpenRoms.cpp \
             ../src/fs/LinuxFile.cpp $(HEADERS) ../src/Config.h
	$(CXX) $(CXXFLAGS) $(HOSTFLAGS) -o $@ floppy_test.cpp ../src/Floppy.cpp \
	  ../src/CPU6502.cpp ../src/roms/RomSet.cpp \
	  ../src/roms/open/OpenRoms.cpp ../src/fs/LinuxFile.cpp

joystick_test: joystick_test.cpp ../src/joystick/JoyAxisDecoder.h \
               ../src/joystick/JoystickMenuInput.h
	$(CXX) $(CXXFLAGS) -o $@ joystick_test.cpp

audio_test: audio_test.cpp ../src/sound/CYDAudioRing.h \
            ../src/sound/CYDAudioResampler.h ../src/sound/CYDDacConverter.h \
            ../src/sound/CYDDacDmaFormat.h
	$(CXX) $(CXXFLAGS) -o $@ audio_test.cpp

clean:
	rm -f cpu_functional_test cpu_65x02_test cia_test vic_test sid_test \
	      floppy_test c64sys_test joystick_test audio_test
