# Project Name
TARGET = main

# Sources
CPP_SOURCES = \
	main.cpp \
	../../nodegui/daisy/NodeGraph/NodeGraph.cpp

# buffers (nodes buffer/read/write) staan in de SDRAM: 4 MB past niet in het interne RAM
# (libDaisy's core Makefile leest alleen C_DEFS, niet C_DEFS)
C_DEFS += -DNG_POOL_SDRAM

# Library Locations
LIBDAISY_DIR = ../../libDaisy/
DAISYSP_DIR = ../../DaisySP/
NODEGUI_DIR = ../../nodegui/

# Add header search path
C_INCLUDES += -I$(NODEGUI_DIR)/daisy/NodeGraph

# Core location, and generic Makefile.
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile
