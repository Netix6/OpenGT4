# OpenGT4 firmware for the Simagic GT4-C wheel (Nations N32G455REL7)
# Firmware: make (build/gt4.bin)        SimHub plugin: make plugin        Clean: make clean

TARGET   := gt4
BUILD    := build
NATIONS  := lib/nations
# Tools come from the PATH unless local.mk (not tracked by git) or the environment gives their path, for
# example "HOSTCC := C:/tools/zig.exe cc". HOSTCC: C compiler for the PC (builds tools/fw_trailer.c), zig by default.
-include local.mk
HOSTCC   ?= zig cc

CC       := arm-none-eabi-gcc
OBJCOPY  := arm-none-eabi-objcopy
SIZE     := arm-none-eabi-size
NM       := arm-none-eabi-nm

CPU      := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

DEFS     := -DN32G45X -DUSE_STDPERIPH_DRIVER

# Nations headers are included as system headers, so their warnings never stop our build.
INCS     := -Isrc \
            -isystem $(NATIONS)/CMSIS/core \
            -isystem $(NATIONS)/CMSIS/device \
            -isystem $(NATIONS)/n32g45x_std_periph_driver/inc \
            -isystem $(NATIONS)/n32g45x_usbfs_driver/inc

# Our code: warnings are errors.
WARN     := -Wall -Wextra -Werror -Wshadow -Wdouble-promotion -Wundef
# Nations code: built as is, without -Werror (we never modify it).
WARN_LIB := -w

CFLAGS   := $(CPU) $(DEFS) $(INCS) -std=c11 -Os -g3 \
            -ffunction-sections -fdata-sections -fno-common -MMD -MP

LDFLAGS  := $(CPU) -T ld/n32g455re.ld -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(TARGET).map \
            -Wl,--print-memory-usage --specs=nano.specs -Wl,--no-warn-rwx-segments

APP_SRC  := $(wildcard src/*.c)

# Only the Nations drivers we use are built.
LIB_SRC  := $(NATIONS)/CMSIS/device/system_n32g45x.c \
            $(NATIONS)/n32g45x_std_periph_driver/src/n32g45x_rcc.c \
            $(NATIONS)/n32g45x_std_periph_driver/src/n32g45x_gpio.c \
            $(NATIONS)/n32g45x_std_periph_driver/src/n32g45x_adc.c \
            $(NATIONS)/n32g45x_std_periph_driver/src/n32g45x_dma.c \
            $(NATIONS)/n32g45x_std_periph_driver/src/misc.c \
            $(wildcard $(NATIONS)/n32g45x_usbfs_driver/src/*.c)

ASM_SRC  := $(NATIONS)/CMSIS/device/startup/startup_n32g45x_gcc.s

APP_OBJ  := $(patsubst %.c,$(BUILD)/%.o,$(APP_SRC))
LIB_OBJ  := $(patsubst %.c,$(BUILD)/%.o,$(LIB_SRC))
ASM_OBJ  := $(patsubst %.s,$(BUILD)/%.o,$(ASM_SRC))
OBJS     := $(APP_OBJ) $(LIB_OBJ) $(ASM_OBJ)

.PHONY: all clean plugin

all: $(BUILD)/$(TARGET).bin

$(BUILD)/$(TARGET).elf: $(OBJS) ld/n32g455re.ld
	$(CC) $(LDFLAGS) $(OBJS) -o $@
	$(SIZE) $@

# The .bin the plugin sends: the raw firmware, then "OGT4" and its CRC-32 (tools/fw_trailer.c), which the plugin
# checks before any update.
$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf tools/fw_trailer.c
	$(OBJCOPY) -O binary $< $(BUILD)/$(TARGET).raw
	$(HOSTCC) -std=c11 $(WARN) -O1 tools/fw_trailer.c -o $(BUILD)/fw_trailer.exe
	$(BUILD)/fw_trailer.exe $(BUILD)/$(TARGET).raw $@

$(APP_OBJ): $(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) -c $< -o $@

$(LIB_OBJ): $(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN_LIB) -c $< -o $@

$(ASM_OBJ): $(BUILD)/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(CPU) -x assembler-with-cpp -c $< -o $@

clean:
	rm -rf $(BUILD)

# SimHub plugin (simhub/plugin/): build/plugin/Gt4Volant.dll (with simhub/device.json inside), built with the .NET Framework C# 5 compiler that
# ships with Windows and the SimHub DLLs. Options are written "-x" because Git Bash would turn "/x" into a path.
CSC      ?= C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe
SIMHUB   ?= C:/Program Files (x86)/SimHub
NETFX    := C:/Windows/Microsoft.NET/Framework64/v4.0.30319
plugin:
	@mkdir -p $(BUILD)/plugin
	"$(CSC)" -nologo -codepage:65001 -warnaserror -target:library "-out:build\plugin\Gt4Volant.dll" \
	    -r:"$(SIMHUB)/SimHub.Plugins.dll" -r:"$(SIMHUB)/GameReaderCommon.dll" -r:"$(SIMHUB)/HidSharp.dll" \
	    -r:"$(NETFX)/WPF/PresentationFramework.dll" -r:"$(NETFX)/WPF/PresentationCore.dll" \
	    -r:"$(NETFX)/WPF/WindowsBase.dll" -r:"$(NETFX)/System.Xaml.dll" \
	    -r:"$(SIMHUB)/Newtonsoft.Json.dll" -r:"$(SIMHUB)/SimHub.Logging.dll" -r:"$(SIMHUB)/log4net.dll" \
	    "-resource:simhub\device.json,Gt4Volant.device.json" \
	    "-resource:simhub\volant_devant.png,Gt4Volant.volant_devant.png" \
	    "-resource:simhub\buttoneditor.png,Gt4Volant.buttoneditor.png" "-resource:simhub\thumbnail.png,Gt4Volant.thumbnail.png" \
	    "simhub\plugin\Gt4Plugin.cs" "simhub\plugin\Gt4Updater.cs" "simhub\plugin\Gt4Protocol.cs" \
	    "simhub\plugin\Gt4Definition.cs" "simhub\plugin\Gt4Calibration.cs" "simhub\plugin\Gt4CalDevice.cs" \
	    "simhub\plugin\Gt4CalPanel.cs" "simhub\plugin\Gt4Wheel.cs" "simhub\plugin\Gt4WheelView.cs" \
	    "simhub\plugin\Gt4Keys.cs" "simhub\plugin\Gt4KeysPanel.cs"

-include $(OBJS:.o=.d)
