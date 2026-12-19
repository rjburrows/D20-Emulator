CXX ?= c++
PYTHON ?= python3
CXXFLAGS ?= -O2 -Wall -Wextra

PROBE := build/mainboard-probe
RESET_PROBE := build/reset-probe
CPU_DIR := third_party/di111
Z180_DIR := third_party/libz180
SOURCES := src/mainboard_probe.cpp $(CPU_DIR)/mcs96_cpu.cpp
HEADERS := $(wildcard $(CPU_DIR)/*.h $(CPU_DIR)/*.hxx)

.PHONY: all test probe reset-probe startup-probe

all: $(PROBE) $(RESET_PROBE)

$(PROBE): $(SOURCES) $(HEADERS)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I$(CPU_DIR) $(SOURCES) $(LDFLAGS) -o $@

build/z180.o: $(Z180_DIR)/z180.c $(Z180_DIR)/z180.h $(wildcard $(Z180_DIR)/codegen/*)
	mkdir -p build/z180/codegen
	cp $(Z180_DIR)/codegen/opcodes.lst $(Z180_DIR)/codegen/mktables.spec build/z180/codegen/
	$(CC) -std=gnu11 $(CPPFLAGS) $(CFLAGS) $(Z180_DIR)/codegen/mktables.c -o build/z180/codegen/mktables
	cd build/z180/codegen && ./mktables && grep '^static void' opcodes_impl.c | sed 's/)$$/);/' > opcodes_decl.h
	$(CC) -std=c11 $(CPPFLAGS) $(CFLAGS) -Ibuild/z180 -c $(Z180_DIR)/z180.c -o $@

$(RESET_PROBE): src/reset_probe.cpp src/machine.cpp src/machine.h src/machine_internal.h src/machine_boards.h src/startup_devices.h src/floppy_controller.h src/boot_trace.h src/sequencer_timer.h src/sequencer_csio.h src/panel_matrix.h $(CPU_DIR)/mcs96_cpu.cpp $(HEADERS) $(Z180_DIR)/z180.h build/z180.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I$(CPU_DIR) -I$(Z180_DIR) $< src/machine.cpp $(CPU_DIR)/mcs96_cpu.cpp build/z180.o $(LDFLAGS) -o $@

build/sequencer-timer-test: tests/sequencer_timer_test.cpp src/sequencer_timer.h src/startup_devices.h src/floppy_controller.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc $< $(LDFLAGS) -o $@

build/sequencer-csio-test: tests/sequencer_csio_test.cpp src/sequencer_csio.h src/startup_devices.h src/floppy_controller.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc $< $(LDFLAGS) -o $@

build/mainboard-timer-test: tests/mainboard_timer_test.cpp $(CPU_DIR)/mcs96_cpu.cpp $(HEADERS)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I$(CPU_DIR) $< $(CPU_DIR)/mcs96_cpu.cpp $(LDFLAGS) -o $@

build/panel-matrix-test: tests/panel_matrix_test.cpp src/panel_matrix.h src/startup_devices.h src/floppy_controller.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc $< $(LDFLAGS) -o $@

build/mainboard-adc-test: tests/mainboard_adc_test.cpp $(CPU_DIR)/mcs96_cpu.cpp $(HEADERS)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I$(CPU_DIR) $< $(CPU_DIR)/mcs96_cpu.cpp $(LDFLAGS) -o $@

build/mainboard-ports-test: tests/mainboard_ports_test.cpp $(CPU_DIR)/mcs96_cpu.cpp $(HEADERS)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I$(CPU_DIR) $< $(CPU_DIR)/mcs96_cpu.cpp $(LDFLAGS) -o $@

test: build/rom-load-safety-test build/floppy-test build/part-bridge-test build/audio-transport-test build/host-session-test build/machine-test $(PROBE) $(RESET_PROBE) build/sequencer-timer-test build/sequencer-csio-test build/mainboard-timer-test build/panel-matrix-test build/mainboard-adc-test build/mainboard-ports-test
	$(PYTHON) -m unittest discover -s tests -v
	$(PROBE) --self-test
	$(RESET_PROBE) --self-test
	build/sequencer-timer-test
	build/sequencer-csio-test
	build/mainboard-timer-test
	build/panel-matrix-test
	build/mainboard-adc-test
	build/mainboard-ports-test
	build/machine-test
	build/floppy-test
	build/host-session-test
	build/rom-load-safety-test
	build/audio-transport-test
	build/part-bridge-test

probe: $(PROBE)
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE)

reset-probe: $(PROBE) $(RESET_PROBE)
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --reset-runner $(RESET_PROBE)

startup-probe: $(PROBE) $(RESET_PROBE)
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --reset-runner $(RESET_PROBE) --startup

.PHONY: link-probe harness run-harness
link-probe: $(PROBE) $(RESET_PROBE)
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --reset-runner $(RESET_PROBE) --events

harness: all build/D20Harness.app/Contents/MacOS/D20Harness

build/D20Harness.app/Contents/MacOS/D20Harness: harness/D20Harness.swift harness/Info.plist
	mkdir -p build/D20Harness.app/Contents/MacOS build/swift-cache
	cp harness/Info.plist build/D20Harness.app/Contents/Info.plist
	swiftc -swift-version 5 -module-cache-path build/swift-cache -framework AppKit harness/D20Harness.swift -o $@

run-harness: harness
	open build/D20Harness.app --args --repo "$(CURDIR)" --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)"

.PHONY: panel-probe warm-probe battery-probe
panel-probe: all
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --reset-runner $(RESET_PROBE) --panel-test

warm-probe: all
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --reset-runner $(RESET_PROBE) --warm

battery-probe: all
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --reset-runner $(RESET_PROBE) --low-battery

build/machine-test: tests/machine_test.cpp src/machine.cpp src/machine.h src/machine_internal.h src/machine_boards.h $(wildcard src/*.h) $(HEADERS) $(CPU_DIR)/mcs96_cpu.cpp build/z180.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc -I$(CPU_DIR) -I$(Z180_DIR) $< src/machine.cpp $(CPU_DIR)/mcs96_cpu.cpp build/z180.o $(LDFLAGS) -o $@

build/machine-rom-test: tests/machine_rom_test.cpp src/machine.cpp src/machine.h src/machine_internal.h src/machine_boards.h $(wildcard src/*.h) $(HEADERS) $(CPU_DIR)/mcs96_cpu.cpp build/z180.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc -I$(CPU_DIR) -I$(Z180_DIR) $< src/machine.cpp $(CPU_DIR)/mcs96_cpu.cpp build/z180.o $(LDFLAGS) -o $@

.PHONY: machine-probe
machine-probe: $(PROBE) build/machine-rom-test
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --machine-runner build/machine-rom-test

build/host-session-test: tests/host_session_test.cpp src/host_session.cpp src/host_session.h src/machine.cpp $(wildcard src/*.h) $(HEADERS) $(CPU_DIR)/mcs96_cpu.cpp build/z180.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -pthread -Isrc -I$(CPU_DIR) -I$(Z180_DIR) $< src/host_session.cpp src/machine.cpp $(CPU_DIR)/mcs96_cpu.cpp build/z180.o $(LDFLAGS) -o $@

build/host-session-rom-test: tests/host_session_rom_test.cpp src/host_session.cpp src/host_session.h src/machine.cpp $(wildcard src/*.h) $(HEADERS) $(CPU_DIR)/mcs96_cpu.cpp build/z180.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -pthread -Isrc -I$(CPU_DIR) -I$(Z180_DIR) $< src/host_session.cpp src/machine.cpp $(CPU_DIR)/mcs96_cpu.cpp build/z180.o $(LDFLAGS) -o $@

.PHONY: host-test host-probe
host-test: build/audio-transport-test build/host-session-test
	build/host-session-test
	build/audio-transport-test
host-probe: $(PROBE) build/host-session-rom-test
	$(PYTHON) -m tools.probe --firmware-dir "$(FIRMWARE_DIR)" --wave-dir "$(WAVE_DIR)" --runner $(PROBE) --machine-runner build/host-session-rom-test

build/audio-transport-test: tests/audio_transport_test.cpp src/sample_clock.h src/audio_transport.h src/rendered_fifo.h src/physical_write.h src/midi_limits.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -pthread -Isrc $< $(LDFLAGS) -o $@

build/part-bridge-test: tests/part_bridge_test.cpp src/part_bridge.h src/startup_devices.h src/floppy_controller.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc $< $(LDFLAGS) -o $@

# ROM-free media ownership/no-media/protection checks.
build/floppy-test: tests/floppy_test.cpp src/machine.cpp $(wildcard src/*.h) $(HEADERS) $(CPU_DIR)/mcs96_cpu.cpp build/z180.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc -I$(CPU_DIR) -I$(Z180_DIR) $< src/machine.cpp $(CPU_DIR)/mcs96_cpu.cpp build/z180.o $(LDFLAGS) -o $@

build/rom-load-safety-test: tests/rom_load_safety_test.cpp src/host_session.cpp src/machine.cpp $(wildcard src/*.h) $(HEADERS) $(CPU_DIR)/mcs96_cpu.cpp build/z180.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -pthread -Isrc -I$(CPU_DIR) -I$(Z180_DIR) $< src/host_session.cpp src/machine.cpp $(CPU_DIR)/mcs96_cpu.cpp build/z180.o $(LDFLAGS) -o $@
