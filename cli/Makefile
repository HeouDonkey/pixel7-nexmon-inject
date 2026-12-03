UNAME_S := $(shell uname -s)
NDK_HOST_TAG ?= $(if $(filter Darwin,$(UNAME_S)),darwin-x86_64,linux-x86_64)
NDK_BIN := $(if $(ANDROID_NDK_HOME),$(ANDROID_NDK_HOME)/toolchains/llvm/prebuilt/$(NDK_HOST_TAG)/bin,)
NDK_CLANG ?= $(if $(NDK_BIN),$(NDK_BIN)/aarch64-linux-android29-clang,aarch64-linux-android29-clang)
NDK_STRIP ?= $(if $(NDK_BIN),$(NDK_BIN)/aarch64-linux-android-strip,aarch64-linux-android-strip)
CC := $(NDK_CLANG)
CFLAGS := -O2 -Wall -Wextra -Werror -std=c99
LDFLAGS := -lz

TARGET := nexinject

.PHONY: all clean

all: $(TARGET)

$(TARGET): nexinject.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)
	if command -v $(NDK_STRIP) >/dev/null 2>&1; then $(NDK_STRIP) --strip-unneeded $@; fi

clean:
	rm -f $(TARGET) *.o
