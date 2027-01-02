# Electrosmith Daisy Seed firmware Makefile for RetroPedal
#
# Prerequisites:
#   - arm-none-eabi-gcc toolchain
#   - libDaisy cloned at LIBDAISY_DIR (default: ../../libDaisy)
#   - dfu-util (for `make program-dfu`)

TARGET = RetroPedal
APP_TYPE = BOOT_SRAM

LIBDAISY_DIR ?= ../../libDaisy
DSP_DIR = ../src/dsp

CPP_SOURCES = \
	src/main.cpp \
	src/lp5018.cpp

C_SOURCES = \
	src/pedal_controls.c \
	src/sdram_alloc.c \
	$(DSP_DIR)/pedal_engine.c \
	$(DSP_DIR)/dist_v2.c \
	$(DSP_DIR)/dist_v2_tube.c \
	$(DSP_DIR)/dist_oversampling.c \
	$(DSP_DIR)/dist_chain.c \
	$(DSP_DIR)/drive.c \
	$(DSP_DIR)/classic.c \
	$(DSP_DIR)/classic_chain.c \
	$(DSP_DIR)/classic_split.c \
	$(DSP_DIR)/peak_eq.c \
	$(DSP_DIR)/magic.c \
	$(DSP_DIR)/tube_pair.c \
	$(DSP_DIR)/air_pressure.c \
	$(DSP_DIR)/iron_transformer.c \
	$(DSP_DIR)/gain.c \
	$(DSP_DIR)/wobble.c \
	$(DSP_DIR)/wobble_smooth.c \
	$(DSP_DIR)/wobble_rate.c \
	$(DSP_DIR)/wobble_sync.c \
	$(DSP_DIR)/wobble_wave.c \
	$(DSP_DIR)/wobble_macro.c \
	$(DSP_DIR)/wobble_flux_v2.c \
	$(DSP_DIR)/space.c \
	$(DSP_DIR)/space_prepare.c \
	$(DSP_DIR)/space_macro.c \
	$(DSP_DIR)/space_ir_v2.c \
	$(DSP_DIR)/full_convolution.c \
	$(DSP_DIR)/master_echo.c \
	$(DSP_DIR)/echo_delay_v2.c \
	$(DSP_DIR)/echo_grain_v2.c \
	$(DSP_DIR)/echo_throw_v2.c \
	$(DSP_DIR)/echo_smoothing_v2.c \
	$(DSP_DIR)/magnetic_v2.c \
	$(DSP_DIR)/bitcolor.c \
	$(DSP_DIR)/digital_flux.c \
	$(DSP_DIR)/master_eq.c \
	$(DSP_DIR)/tone_convolution.c \
	$(DSP_DIR)/master_dynamics.c \
	$(DSP_DIR)/master_dynamics_v2.c \
	$(DSP_DIR)/master_compressor_v2.c \
	$(DSP_DIR)/master_maximizer_v2.c \
	$(DSP_DIR)/master_clip.c \
	$(DSP_DIR)/stereo_width.c \
	$(DSP_DIR)/noise_comp.c \
	$(DSP_DIR)/noise_follow_filter.c \
	$(DSP_DIR)/noise_tone_coeff.c \
	$(DSP_DIR)/curves.c \
	$(DSP_DIR)/relations.c \
	$(DSP_DIR)/noisegen.c \
	$(DSP_DIR)/tape_play.c \
	$(DSP_DIR)/tape_crossover.c \
	$(DSP_DIR)/tape_compand.c \
	$(DSP_DIR)/tape_head.c \
	$(DSP_DIR)/tape_wet.c \
	$(DSP_DIR)/varispeed.c

C_INCLUDES += -I$(DSP_DIR) -Isrc

OPT = -O3
C_DEFS += -DARM_MATH_CM7

# Route large DSP allocations (>4 KB) to 64 MB SDRAM while keeping hot structs in AXI SRAM
LDFLAGS += \
	-Wl,--wrap=malloc \
	-Wl,--wrap=calloc \
	-Wl,--wrap=realloc \
	-Wl,--wrap=free

# Use Daisy bootloader QSPI flash if binary exceeds 128 KB internal flash
# Uncomment the next line after flashing the Daisy Bootloader once:
# APP_TYPE = BOOT_QSPI

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile
