TARGET   := megabonk
BUILD    := build
SOURCES  := source
LIBNDS   := $(DEVKITPRO)/libnds
ARCH     := -mthumb -mthumb-interwork
CFLAGS   := -g -Wall -O2 -march=armv5te -mtune=arm946e-s $(ARCH) -DARM9 -I$(LIBNDS)/include
LDFLAGS  := -specs=ds_arm9.specs -g $(ARCH) -L$(LIBNDS)/lib -Wl,-Map,$(notdir $*).map
LIBS     := -lnds9

include $(DEVKITARM)/ds_rules

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
OFILES   := $(CFILES:.c=.o)

all: $(TARGET).nds

$(TARGET).nds: $(TARGET).elf
	ndstool -c $@ -9 $<

$(TARGET).elf: $(OFILES)
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

%.o: $(SOURCES)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o *.elf *.nds *.map
