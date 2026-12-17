SHELL := /usr/bin/env bash

BUILD_DIR := build
DEPS_DIR := $(BUILD_DIR)/deps
ISO_ROOT := $(BUILD_DIR)/iso_root
LIMINE_DIR := $(DEPS_DIR)/limine
LIMINE_HEADER := $(DEPS_DIR)/limine.h

CC := clang
LD := ld.lld

CFLAGS := --target=x86_64-unknown-none-elf -std=c11 -O2 -Wall -Wextra -Werror \
          -ffreestanding -fno-stack-protector -fno-pic -fno-pie \
          -m64 -mno-red-zone -mcmodel=kernel -I$(DEPS_DIR)
LDFLAGS := -nostdlib -static -z max-page-size=0x1000 -T linker.ld

.PHONY: all deps kernel iso run test clean
all: iso

deps:
	bash tools/get-deps.sh

$(LIMINE_HEADER):
	$(MAKE) deps

$(BUILD_DIR)/kernel.o: kernel/core/kernel.c $(LIMINE_HEADER)
	mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

kernel: $(BUILD_DIR)/kernel.elf

$(BUILD_DIR)/kernel.elf: $(BUILD_DIR)/kernel.o linker.ld
	$(LD) $(LDFLAGS) -o $@ $(BUILD_DIR)/kernel.o

iso: $(BUILD_DIR)/astraos.iso

$(BUILD_DIR)/astraos.iso: kernel limine.conf
	rm -rf $(ISO_ROOT)
	mkdir -p $(ISO_ROOT)/boot
	cp $(BUILD_DIR)/kernel.elf $(ISO_ROOT)/boot/kernel.elf
	cp limine.conf $(ISO_ROOT)/limine.conf
	cp $(LIMINE_DIR)/limine-bios.sys $(ISO_ROOT)/limine-bios.sys
	cp $(LIMINE_DIR)/limine-bios-cd.bin $(ISO_ROOT)/limine-bios-cd.bin
	cp $(LIMINE_DIR)/limine-uefi-cd.bin $(ISO_ROOT)/limine-uefi-cd.bin
	xorriso -as mkisofs -R -r -J -b limine-bios-cd.bin -no-emul-boot \
		-boot-load-size 4 -boot-info-table --efi-boot limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label $(ISO_ROOT) -o $@
	$(LIMINE_DIR)/limine bios-install $@

run: iso
	qemu-system-x86_64 -M q35 -m 512M -cdrom $(BUILD_DIR)/astraos.iso \
		-serial stdio -no-reboot -no-shutdown

test: iso
	bash tools/qemu-smoke-test.sh $(BUILD_DIR)/astraos.iso

clean:
	rm -rf $(BUILD_DIR)
