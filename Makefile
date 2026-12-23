TARGET   := megabonk
SOURCES  := source
LIBNDS   := $(DEVKITPRO)/libnds
CALICO   := $(DEVKITPRO)/calico
ARCH     := -mthumb -mthumb-interwork
CFLAGS   := -g -Wall -O2 -march=armv5te -mtune=arm946e-s $(ARCH) -DARM9 -D__NDS__ -I$(LIBNDS)/include -I$(CALICO)/include
LDFLAGS  := $(ARCH) -specs=$(CALICO)/share/ds9.specs -g -L$(LIBNDS)/lib -L$(CALICO)/lib -Wl,-Map,$(TARGET).map
LIBS     := -lnds9 -lcalico_ds9
ARM7_ELF := $(CALICO)/bin/ds7_maine.elf

include $(DEVKITARM)/ds_rules

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
OFILES   := $(CFILES:.c=.o)

all: $(TARGET).nds

$(TARGET).nds: $(TARGET).elf
	ndstool -c $@ -9 $< -7 $(ARM7_ELF)

$(TARGET).elf: $(OFILES)
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

%.o: $(SOURCES)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o *.elf *.nds *.map
