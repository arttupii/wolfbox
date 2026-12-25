# Cross-compile the custom UI for the WOLFBOX G850 Pro (SigmaStar SSC8838G, armhf).
#
# Device: ARM Cortex-A7, armhf, Linux 4.9.227, loader /lib/ld-linux-armhf.so.3.
# Any arm-linux-gnueabihf toolchain works. M1 uses only libc, so we link
# -static to avoid any glibc-version mismatch with the device.
#
#   make                     # builds ./euiapp (drops in for the stock UI)
#   make CROSS=arm-linux-gnueabihf-   # pick your toolchain prefix
#
# Deploy & run (never overwrites the stock binary — runs from /tmp):
#   ../tools/UploadAndTry.sh ./euiapp

CROSS ?= arm-linux-gnueabihf-
CC     = $(CROSS)gcc

CFLAGS  = -O2 -Wall -Wextra -marm -march=armv7-a -mfpu=neon -mfloat-abi=hard
LDFLAGS = -static

SRC = src/main.c src/fb.c src/bl.c src/input.c src/cardv.c src/gpio.c
OUT = euiapp

$(OUT): $(SRC) src/fb.h
	$(CC) $(CFLAGS) $(SRC) -o $(OUT) $(LDFLAGS)

clean:
	rm -f $(OUT)

.PHONY: clean
