# Host tests: make test
# Real firmware: make firmware SDK=/path/to/mspm0-sdk ARM_PREFIX=arm-none-eabi-
SDK ?= /path/to/mspm0-sdk
ARM_PREFIX ?= arm-none-eabi-
HOST_CC ?= cc
STUBS ?= 0
PROFILE_CONFIRMED ?= 0
BUILD := build/firmware-$(STUBS)-$(PROFILE_CONFIRMED)
ARM_CC := $(ARM_PREFIX)gcc
ARM_SIZE := $(ARM_PREFIX)size
ARM_OBJCOPY := $(ARM_PREFIX)objcopy
INCLUDES := -Isrc -Isrc/config -I$(SDK)/source \
    -I$(SDK)/source/third_party/CMSIS/Core/Include \
    -I$(SDK)/kernel/freertos/Source/include \
    -I$(SDK)/kernel/freertos/Source/portable/GCC/ARM_CM0
DEFINES := -D__MSPM0L1116__ -DCB_USE_SENSOR_STUBS=$(STUBS) \
    -DCB_SENSOR_PROFILE_CONFIRMED=$(PROFILE_CONFIRMED)
CFLAGS := -std=c11 -Os -g3 -mcpu=cortex-m0plus -mthumb -ffunction-sections \
    -fdata-sections -fno-common -Wall -Wextra -Werror -MMD -MP \
    $(INCLUDES) $(DEFINES)

APP_SOURCES := $(wildcard src/*.c src/app/*.c src/app/test/*.c src/product/*.c \
    src/wrapper/hal/*.c)
SDK_SOURCES := source/ti/devices/msp/m0p/startup_system_files/gcc/startup_mspm0l111x_gcc.c \
    source/ti/driverlib/dl_common.c source/ti/driverlib/dl_i2c.c source/ti/driverlib/dl_spi.c \
    source/ti/driverlib/dl_timer.c source/ti/driverlib/dl_flashctl.c \
    source/ti/driverlib/dl_rtc_common.c source/ti/driverlib/dl_lfss.c \
    source/ti/driverlib/m0p/dl_factoryregion.c \
    source/ti/driverlib/m0p/sysctl/dl_sysctl_mspm0l111x.c \
    kernel/freertos/Source/tasks.c kernel/freertos/Source/queue.c \
    kernel/freertos/Source/list.c \
    kernel/freertos/Source/portable/GCC/ARM_CM0/port.c \
    kernel/freertos/Source/portable/GCC/ARM_CM0/portasm.c
APP_OBJECTS := $(patsubst %.c,$(BUILD)/%.o,$(APP_SOURCES))
SDK_OBJECTS := $(patsubst %.c,$(BUILD)/sdk/%.o,$(SDK_SOURCES))
OBJECTS := $(APP_OBJECTS) $(SDK_OBJECTS)
HOST_FLAGS := -std=c11 -g -Wall -Wextra -Werror -Isrc
HOST_HEADERS := $(wildcard src/product/*.h src/app/*.h src/config/*.h \
    src/wrapper/hal/*.h tests/fakes/*.h tests/fakes/config/*.h)
PRODUCT_SOURCES := src/product/protocol.c src/product/settings.c \
    src/product/settings_store.c src/product/conductivity_hooks.c
DEVICE_SOURCES := src/wrapper/hal/ad7124.c src/wrapper/hal/dac60501.c \
    src/wrapper/hal/pca9615.c src/product/settings.c

.PHONY: all test firmware check-sdk clean
all: test

test: build/test_product build/test_devices build/test_i2c_target build/test_comms
	./build/test_product
	./build/test_devices
	./build/test_i2c_target
	./build/test_comms

build/test_product: tests/test_product.c $(PRODUCT_SOURCES) $(HOST_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_FLAGS) tests/test_product.c $(PRODUCT_SOURCES) -o $@

build/test_devices: tests/test_devices.c $(DEVICE_SOURCES) $(HOST_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_FLAGS) tests/test_devices.c $(DEVICE_SOURCES) -o $@

build/test_i2c_target: tests/test_i2c_target.c src/wrapper/hal/i2c_target.c src/product/protocol.c $(HOST_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -Itests/fakes $(HOST_FLAGS) tests/test_i2c_target.c \
	    src/wrapper/hal/i2c_target.c src/product/protocol.c -o $@

build/test_comms: tests/test_comms.c src/app/comms_task.c src/product/protocol.c src/product/settings.c $(HOST_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -Itests/fakes $(HOST_FLAGS) tests/test_comms.c \
	    src/product/protocol.c src/product/settings.c -o $@

check-sdk:
	@test -f "$(SDK)/source/ti/devices/msp/m0p/mspm0l111x.h" || \
	    (echo "Set SDK to an installed MSPM0 SDK directory"; exit 1)
	@test -f "$(SDK)/kernel/freertos/Source/portable/GCC/ARM_CM0/portasm.c" || \
	    (echo "FreeRTOS 11.2.0 ARM_CM0 port required; see project/DEPENDENCIES.md"; exit 1)

firmware: check-sdk $(BUILD)/conductivity_board.elf $(BUILD)/conductivity_board.hex
	$(ARM_SIZE) $(BUILD)/conductivity_board.elf

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(ARM_CC) $(CFLAGS) -c $< -o $@

$(BUILD)/sdk/%.o: $(SDK)/%.c
	@mkdir -p $(@D)
	$(ARM_CC) $(filter-out -Werror,$(CFLAGS)) -c $< -o $@

$(BUILD)/conductivity_board.elf: $(OBJECTS) project/mspm0l1116.lds
	$(ARM_CC) -mcpu=cortex-m0plus -mthumb -nostartfiles --specs=nano.specs \
	    --specs=nosys.specs -Tproject/mspm0l1116.lds $(OBJECTS) \
	    -Wl,--gc-sections,-Map,$(BUILD)/conductivity_board.map,--print-memory-usage \
	    -o $@

$(BUILD)/conductivity_board.hex: $(BUILD)/conductivity_board.elf
	$(ARM_OBJCOPY) -O ihex $< $@

clean:
	$(RM) -r build

-include $(OBJECTS:.o=.d)
