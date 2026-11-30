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
# QuickJS (quickjs-ng, MIT) runs Showdown's battle engine for offline battles; built once into objects
QJS_SRC := $(addprefix source/quickjs/,quickjs.c libregexp.c libunicode.c dtoa.c)
QJS_OBJ := $(patsubst source/quickjs/%.c,build/qjs/%.o,$(QJS_SRC))
QJSFLAGS := -O2 -w -D_GNU_SOURCE $(ARCH) -D__3DS__ -I$(CTRULIB)/include

all: $(TARGET).3dsx

.PHONY: all cia clean

build/qjs/%.o: source/quickjs/%.c $(wildcard source/quickjs/*.h)
	@mkdir -p build/qjs
	$(CC) $(QJSFLAGS) -c $< -o $@

$(TARGET).elf: $(SRC) $(wildcard source/*.h) $(QJS_OBJ)
	$(CC) $(CFLAGS) $(SRC) $(QJS_OBJ) $(LDFLAGS) $(LIBS) -o $@

$(TARGET).smdh: meta/icon.png
	smdhtool --create "PMSD3ds" "Unofficial Pokemon Showdown client" "homebrew" meta/icon.png $@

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
	rm -rf build $(TARGET).elf $(TARGET).smdh $(TARGET).3dsx $(TARGET).bnr $(TARGET).cia
