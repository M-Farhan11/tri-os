# TriOS build. All paths are relative: the project folder may contain spaces.
BUILD   := build
IMAGE   := $(BUILD)/trios.img

AS      := nasm
CXX     := clang++
LD      := ld.lld
OBJCOPY := llvm-objcopy
NM      := llvm-nm
QEMU    ?= qemu-system-i386
PYTHON  ?= python3

CXXFLAGS := --target=i686-elf -march=i686 -std=c++17 -O2 -g -Wall -Wextra \
            -ffreestanding -fno-exceptions -fno-rtti -fstack-protector-strong \
            -fno-threadsafe-statics -fno-pic -fno-strict-aliasing \
            -fno-asynchronous-unwind-tables -mgeneral-regs-only \
            -Ikernel/include -MMD -MP

# Stage 2 loads the kernel between 0x10000 and 0x80000.
MAX_KERNEL_BYTES := 458752

ASM_SRC := $(wildcard kernel/*/*.asm asmlib/*.asm)
CXX_SRC := $(wildcard kernel/*.cpp kernel/*/*.cpp)
OBJ     := $(ASM_SRC:%.asm=$(BUILD)/%.asm.o) $(CXX_SRC:%.cpp=$(BUILD)/%.cpp.o)

.PHONY: all run test debug clean
all: $(IMAGE)

$(BUILD)/%.asm.o: %.asm
	@mkdir -p $(@D)
	$(AS) -f elf32 -g -F dwarf $< -o $@

$(BUILD)/%.cpp.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/kernel.elf: $(OBJ) kernel/linker.ld
	$(LD) -m elf_i386 -T kernel/linker.ld -o $@ $(OBJ)

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@
	@size=$$(wc -c < $@); if [ $$size -gt $(MAX_KERNEL_BYTES) ]; then \
	  echo "error: kernel is $$size bytes, loader limit is $(MAX_KERNEL_BYTES)"; \
	  rm -f $@; exit 1; fi

$(BUILD)/stage1.bin: boot/stage1.asm
	@mkdir -p $(@D)
	$(AS) -f bin $< -o $@
	@test $$(wc -c < $@) -eq 512 || { echo "error: stage 1 must be 512 bytes"; rm -f $@; exit 1; }
	@test "$$(tail -c 2 $@ | od -An -tx1 | tr -d ' \n')" = "55aa" || \
	  { echo "error: boot signature missing"; rm -f $@; exit 1; }

# Stage 2 is told how many sectors to load, so it depends on the kernel.
$(BUILD)/stage2.bin: boot/stage2.asm $(BUILD)/kernel.bin
	$(AS) -f bin -DKERNEL_SECTORS=$$(( ($$(wc -c < $(BUILD)/kernel.bin) + 511) / 512 )) $< -o $@

$(IMAGE): $(BUILD)/stage1.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin
	cat $^ > $@
	truncate -s 2M $@
	$(PYTHON) tools/manifest.py $@ $(BUILD)/stage2.bin $(BUILD)/kernel.bin \
	  $$($(NM) $(BUILD)/kernel.elf | grep ' __data_start$$' | cut -d' ' -f1)
	@echo "built $@"

# QMP on loopback lets the Alex bridge take a screenshot when asked "what's on my screen".
run: $(IMAGE)
	$(QEMU) -drive format=raw,file=$(IMAGE) -serial stdio -netdev user,id=n0 -device e1000,netdev=n0 \
	  -qmp tcp:127.0.0.1:4444,server=on,wait=off

test: $(IMAGE)
	$(PYTHON) tests/run_tests.py --qemu $(QEMU) --image $(IMAGE)

debug: $(IMAGE)
	$(QEMU) -drive format=raw,file=$(IMAGE) -serial stdio -s -S

clean:
	rm -rf $(BUILD)

-include $(CXX_SRC:%.cpp=$(BUILD)/%.cpp.d)
