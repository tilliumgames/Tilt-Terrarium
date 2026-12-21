# Tilt Terrarium - flat Makefile (devkitARM + libctru + citro2d)
# make        -> TiltTerrarium.3dsx (Homebrew Launcher)
# make cia    -> TiltTerrarium.cia  (installable with FBI)

DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
export PATH := $(DEVKITARM)/bin:$(DEVKITPRO)/tools/bin:$(PATH)

TARGET     := TiltTerrarium
TITLE      := Tilt Terrarium
DESC       := A tiny living world. Tilt to peek around!
AUTHOR     := Made with Claude

MAKEROM    ?= tools/bin/makerom
BANNERTOOL ?= tools/bin/bannertool

CC      := arm-none-eabi-gcc
CTRULIB := $(DEVKITPRO)/libctru
PORTLIBS:= $(DEVKITPRO)/portlibs/3ds
ARCH    := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS  := -g -Wall -O2 -mword-relocations -ffunction-sections $(ARCH) -D__3DS__ -std=gnu11 \
           -I$(CTRULIB)/include -I$(PORTLIBS)/include
LDFLAGS := -specs=3dsx.specs -g $(ARCH) -L$(CTRULIB)/lib -L$(PORTLIBS)/lib
LIBS    := -lcitro2d -lcitro3d -lctru -lm

SRC  := $(wildcard source/*.c)
OBJ  := $(patsubst source/%.c,build/%.o,$(SRC))

all: $(TARGET).3dsx
cia: $(TARGET).cia

build/%.o: source/%.c
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJ)
	$(CC) $(LDFLAGS) $(OBJ) $(LIBS) -o $@

build/icon.icn: assets/icon.png
	@mkdir -p build
	smdhtool --create "$(TITLE)" "$(DESC)" "$(AUTHOR)" assets/icon.png $@

build/banner.bnr: assets/banner.png assets/audio.wav
	@mkdir -p build
	$(BANNERTOOL) makebanner -i assets/banner.png -a assets/audio.wav -o $@

$(TARGET).3dsx: $(TARGET).elf build/icon.icn
	3dsxtool $< $@ --smdh=build/icon.icn

$(TARGET).cia: $(TARGET).elf app.rsf build/icon.icn build/banner.bnr
	$(MAKEROM) -f cia -o $@ -elf $(TARGET).elf -rsf app.rsf -icon build/icon.icn -banner build/banner.bnr -exefslogo -target t

clean:
	rm -rf build $(TARGET).elf $(TARGET).3dsx $(TARGET).cia

.PHONY: all cia clean
