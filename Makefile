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
          -m64 -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mno-avx \
          -mcmodel=kernel -Ikernel/include -I$(DEPS_DIR)
ASFLAGS := --target=x86_64-unknown-none-elf -m64 -ffreestanding -fno-pic -fno-pie
LDFLAGS := -nostdlib -static -z max-page-size=0x1000 -T linker.ld

KERNEL_C_SOURCES := kernel/core/kernel.c kernel/arch/x86_64/gdt.c kernel/arch/x86_64/idt.c kernel/mm/pmm.c kernel/mm/vmm.c kernel/mm/heap.c
KERNEL_ASM_SOURCES := kernel/arch/x86_64/gdt.S kernel/arch/x86_64/interrupts.S
KERNEL_OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(KERNEL_C_SOURCES)) \
                  $(patsubst %.S,$(BUILD_DIR)/%.asm.o,$(KERNEL_ASM_SOURCES))

.PHONY: all deps kernel iso run test clean
all: iso

deps:
	bash tools/get-deps.sh

$(LIMINE_HEADER):
	$(MAKE) deps

$(BUILD_DIR)/kernel/core/kernel.o: $(LIMINE_HEADER)
$(BUILD_DIR)/kernel/mm/pmm.o: $(LIMINE_HEADER)

$(BUILD_DIR)/%.o: %.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.asm.o: %.S
	mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

kernel: $(BUILD_DIR)/kernel.elf

$(BUILD_DIR)/kernel.elf: $(KERNEL_OBJECTS) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(KERNEL_OBJECTS)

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
