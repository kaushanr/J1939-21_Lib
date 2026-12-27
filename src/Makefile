CC      ?= gcc
AR      ?= ar
ARFLAGS ?= rcs

PREFIX    ?= ../install
BUILD_DIR := ../build
TARGET    := $(BUILD_DIR)/libj1939dl.a

SRCS := J1939DlCore.c \
        J1939DlQueue.c \
        J1939DlPdu.c \
        J1939DlTpRts.c \
        J1939DlTpBam.c

PUBLIC_HDRS := J1939Compiler.h \
               J1939DlConfig.h \
               J1939DlTypes.h \
               J1939Dl.h \
               J1939Platform.h

HDRS := $(PUBLIC_HDRS) \
        J1939DlInternal.h

OBJS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(SRCS))

# Common flags (C11, strict warnings, self-contained library headers)
BASE_CFLAGS := -std=c11 -Wall -Wextra -I. -DJ1939DL_INTERNAL_BUILD

# Mode-specific flags
DEBUG_CFLAGS   := -O0 -g3 -DJ1939DL_DEBUG=1
RELEASE_CFLAGS := -O1 -DNDEBUG

CFLAGS ?= $(BASE_CFLAGS) $(RELEASE_CFLAGS)

.PHONY: all debug release install clean

all: release

debug: CFLAGS := $(BASE_CFLAGS) $(DEBUG_CFLAGS)
debug: $(TARGET)

release: CFLAGS := $(BASE_CFLAGS) $(RELEASE_CFLAGS)
release: $(TARGET)

install: release
	@mkdir -p "$(PREFIX)/include" "$(PREFIX)/lib"
	cp $(PUBLIC_HDRS) "$(PREFIX)/include/"
	cp $(TARGET) "$(PREFIX)/lib/"

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.o: %.c $(HDRS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	$(AR) $(ARFLAGS) $@ $^

clean:
	rm -rf $(BUILD_DIR)
