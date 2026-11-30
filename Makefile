ifeq ($(strip $(DEVKITARM)),)
$(error Set DEVKITARM (install devkitPro with the 3ds-dev, 3ds-curl, 3ds-mbedtls and 3ds-jansson packages))
endif
include $(DEVKITARM)/3ds_rules

TARGET  := showdown3ds
ARCH    := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS  := -O2 -Wall -Wextra -ffunction-sections $(ARCH) -D__3DS__ \
           -I$(CTRULIB)/include -I$(PORTLIBS)/include
LDFLAGS := -specs=3dsx.specs $(ARCH) -L$(PORTLIBS)/lib -L$(CTRULIB)/lib
LIBS    := -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -ljansson -lpng -lgif -ljpeg -lmpg123 -lz -lcitro2d -lcitro3d -lctru -lm
SRC     := $(wildcard source/*.c)

all: $(TARGET).3dsx

.PHONY: all cia clean

$(TARGET).elf: $(SRC) $(wildcard source/*.h)
	$(CC) $(CFLAGS) $(SRC) $(LDFLAGS) $(LIBS) -o $@

$(TARGET).smdh: meta/icon.png
	smdhtool --create "Showdown 3DS" "Unofficial Pokemon Showdown client" "homebrew" meta/icon.png $@

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh romfs/cacert.pem
	3dsxtool $< $@ --smdh=$(TARGET).smdh --romfs=romfs

# HOME menu install (.cia). Needs bannertool and makerom on your PATH;
# they aren't part of devkitPro, see README "Installing as a CIA".
cia: $(TARGET).cia

$(TARGET).bnr: meta/banner.png meta/jingle.wav
	bannertool makebanner -i meta/banner.png -a meta/jingle.wav -o $@

$(TARGET).cia: $(TARGET).elf $(TARGET).smdh $(TARGET).bnr meta/showdown3ds.rsf romfs/cacert.pem
	makerom -f cia -o $@ -elf $(TARGET).elf -rsf meta/showdown3ds.rsf -target t -exefslogo \
		-icon $(TARGET).smdh -banner $(TARGET).bnr

clean:
	rm -f $(TARGET).elf $(TARGET).smdh $(TARGET).3dsx $(TARGET).bnr $(TARGET).cia
