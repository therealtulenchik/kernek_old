ARM_CC = arm-none-eabi-gcc
BUILD_DIR = build
FLAGS = -Iinclude -mcpu=cortex-m0plus -mthumb -nostdlib -nostartfiles -T linker-pico.ld -lgcc 

build_firmware: $(BUILD_DIR)/firmware.elf
	./utils/elf2uf2-rs convert $(BUILD_DIR)/firmware.elf $(BUILD_DIR)/firmware.uf2

$(BUILD_DIR)/firmware.elf: $(BUILD_DIR)/std-driver.o $(BUILD_DIR)/startup.o
	$(ARM_CC) $(BUILD_DIR)/std-driver.o $(BUILD_DIR)/startup.o $(FLAGS) -o $(BUILD_DIR)/firmware.elf

$(BUILD_DIR)/std-driver.o: arch/armv6-m/pi-pico/std-driver.c
	$(ARM_CC) arch/armv6-m/pi-pico/std-driver.c $(FLAGS) -c -o $(BUILD_DIR)/std-driver.o

$(BUILD_DIR)/startup.o: arch/armv6-m/pi-pico/startup.c
	$(ARM_CC) arch/armv6-m/pi-pico/startup.c $(FLAGS) -c -o $(BUILD_DIR)/startup.o
