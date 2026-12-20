# Project Name
TARGET = main

# Sources
CPP_SOURCES = \
	main.cpp \
	usb_audio.cpp \
	clock_lock.cpp

# daisy_dxc_mother.h uses inline variables (C++17)
CPP_STANDARD = -std=gnu++17

# Library Locations
LIBDAISY_DIR = ../../libDaisy/
DAISYSP_DIR = ../../DaisySP/

# Core location, and generic Makefile.
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile
