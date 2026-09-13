# 注意：Makefile 里的缩进必须是 Tab 键，不能是空格！

CMAKE ?= cmake
OPENOCD ?= openocd
OBJCOPY ?= arm-none-eabi-objcopy

OPENOCD_INTERFACE ?= interface/stlink.cfg
OPENOCD_TARGET ?= target/stm32f4x.cfg
TOOLCHAIN ?= cmake/gcc-arm-none-eabi.cmake

BOOTLOADER_BUILD_DIR ?= build-bootloader
APP_A_BUILD_DIR ?= build-app-a

.PHONY: config build clean flash serial rebuild_download
.PHONY: bootloader-config bootloader-build bootloader-bin bootloader-flash
.PHONY: app-a-config app-a-build app-a-bin app-a-flash
.PHONY: flash-bootloader flash-app-a flash-boot-app-a bootflag-erase flash-boot-app-a-boot-a

# 重新生成配置，并自动建立 compile_commands.json 的软链接
config:
	$(CMAKE) -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$(TOOLCHAIN) -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
	ln -sf build/compile_commands.json .

# 编译代码
build:
	$(CMAKE) --build build

# 彻底清理缓存
clean:
	rm -rf build

# 一键烧录 (假设用 ST-Link 和 STM32F4)
flash:
	$(OPENOCD) -f $(OPENOCD_INTERFACE) -f $(OPENOCD_TARGET) -c "program build/FreeRTOS_TETS.elf verify reset exit"

bootloader-config:
	$(CMAKE) -S bootloader -B $(BOOTLOADER_BUILD_DIR) -DCMAKE_TOOLCHAIN_FILE=../$(TOOLCHAIN)

bootloader-build: bootloader-config
	$(CMAKE) --build $(BOOTLOADER_BUILD_DIR) --target MPS_Bootloader

bootloader-bin: bootloader-build
	$(OBJCOPY) -O binary $(BOOTLOADER_BUILD_DIR)/MPS_Bootloader.elf $(BOOTLOADER_BUILD_DIR)/MPS_Bootloader.bin

bootloader-flash: bootloader-build
	$(OPENOCD) -f $(OPENOCD_INTERFACE) -f $(OPENOCD_TARGET) -c "program $(BOOTLOADER_BUILD_DIR)/MPS_Bootloader.elf verify reset exit"

app-a-config:
	$(CMAKE) -S . -B $(APP_A_BUILD_DIR) -DCMAKE_TOOLCHAIN_FILE=$(TOOLCHAIN) -DMPS_FLASH_ORIGIN=0x08020000 -DMPS_FLASH_LENGTH=0x60000 -DMPS_APP_VECTOR_OFFSET=0x20000 -DMPS_APP_SLOT_NAME=APP_A -DMPS_OTA_ENABLE_STM32_FLASH_STORAGE=ON -DMPS_OTA_ENABLE_BOOT_FLAG_COMMIT=ON -DMPS_OTA_FLASH_BASE_ADDR=0x08080000 -DMPS_OTA_FLASH_SIZE_BYTES=0x60000 -DMPS_OTA_TARGET_APP_BASE_ADDR=0x08080000 -DMPS_OTA_TARGET_APP_MAX_ADDR=0x080E0000
	ln -sf $(APP_A_BUILD_DIR)/compile_commands.json .

app-a-build: app-a-config
	$(CMAKE) --build $(APP_A_BUILD_DIR) --target FreeRTOS_TETS

app-a-bin: app-a-build
	$(OBJCOPY) -O binary $(APP_A_BUILD_DIR)/FreeRTOS_TETS.elf $(APP_A_BUILD_DIR)/FreeRTOS_TETS_app_a.bin

app-a-flash: app-a-build
	$(OPENOCD) -f $(OPENOCD_INTERFACE) -f $(OPENOCD_TARGET) -c "program $(APP_A_BUILD_DIR)/FreeRTOS_TETS.elf verify reset exit"

flash-bootloader: bootloader-flash

flash-app-a: app-a-flash

flash-boot-app-a: bootloader-flash app-a-flash

bootflag-erase:
	$(OPENOCD) -f $(OPENOCD_INTERFACE) -f $(OPENOCD_TARGET) -c "init; halt; flash erase_sector 0 4 4; reset run; shutdown"

flash-boot-app-a-boot-a: flash-boot-app-a bootflag-erase

serial:
	sudo screen /dev/ttyUSB0 115200

rebuild_download:
	make clean
	make config
	make build
	make flash
