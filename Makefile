TARGET    := craftds
SOURCES   := source
INCLUDES  := source

# Toolchain setup
DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
LIBNDS    ?= $(DEVKITPRO)/libnds
CALICO    ?= $(DEVKITPRO)/calico

PREFIX    := $(DEVKITARM)/bin/arm-none-eabi-
CC        := $(PREFIX)gcc
OBJCOPY   := $(PREFIX)objcopy
NDSTOOL   := $(DEVKITPRO)/tools/bin/ndstool

ARCH      := -march=armv5te -mtune=arm946e-s -mthumb -mthumb-interwork
CFLAGS    := -g -Wall -O3 -ffast-math $(ARCH) -D__NDS__ -DARM9 \
             -I$(LIBNDS)/include -I$(CALICO)/include -I$(INCLUDES)
LDFLAGS   := -specs=$(CALICO)/share/ds9.specs -g $(ARCH) \
             -L$(LIBNDS)/lib -L$(CALICO)/lib \
             -lnds9 -lcalico_ds9 -lm

CFILES    := $(wildcard $(SOURCES)/*.c)
OFILES    := $(CFILES:.c=.o)

.PHONY: all clean

all: $(TARGET).nds

$(TARGET).nds: $(TARGET).elf
	$(NDSTOOL) -c $@ -9 $< -7 $(CALICO)/bin/ds7_maine.elf -g "CRFT" "00" "CraftDS"

$(TARGET).elf: $(OFILES)
	$(CC) $(OFILES) $(LDFLAGS) -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OFILES) $(TARGET).elf $(TARGET).nds
