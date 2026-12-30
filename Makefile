CFLAGS = -std=c11 -O2 -Wall -Wextra -ffreestanding -fpie -fno-ident \
	-fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns \
	-mno-red-zone -mgeneral-regs-only
DISK = disk
KERNEL = start.S boot.c cpu.c memory.c text.c wire.c rule.c system.c say.c program.c \
	disk.c setup.c ether.c log.c time.c keys.c serial.c screen.c bytes.c programs.S
PROGRAMS = sh.c wm.c nib.c show.c cc.c grep.c lc.c calc.c sort.c swap.c cal.c clock.c net.c fetch.c web.c draw.c plot.c install.c
OBJECTS = $(addsuffix .o, $(basename $(KERNEL)))

BOOTX64.EFI: $(OBJECTS)
	$(LD) -m i386pep --subsystem 10 --image-base 0x200000 -e boot $(OBJECTS) -o $@

$(OBJECTS) $(PROGRAMS:.c=.o) window.o page.o talk.o image.o std.o math.o: net.h Makefile
nib.o show.o page.o: page.h
start.o: logo font help
programs.o: $(PROGRAMS:.c=.bin)
nib.bin show.bin: page.o
fetch.o web.o talk.o: talk.h
fetch.bin web.bin: talk.o
image.o web.o: image.h
web.bin: image.o
cc.bin: header.o std.o math.o
cc.o std.o math.o: CFLAGS := $(filter-out -O2 -mgeneral-regs-only,$(CFLAGS)) -Os -mincoming-stack-boundary=3
calc.bin sort.bin swap.bin fetch.bin install.bin: console = 1
header.o: header std.h

header: net.h
	sed /decimal/q $< > $@

%.bin: call.o %.o bytes.o window.o program.ld
	$(LD) -T program.ld --defsym console=$(or $(console), 0) --oformat binary $(filter %.o, $^) -o $@

run: BOOTX64.EFI $(DISK)
	@mkdir -p /tmp/netlist/EFI/BOOT
	@cp BOOTX64.EFI /tmp/netlist/EFI/BOOT
	@qemu-system-x86_64 -accel kvm -accel tcg -bios OVMF.fd -nic user,model=e1000 -rtc base=localtime -serial stdio \
		-drive if=virtio,format=raw,readonly=on,file=fat:/tmp/netlist \
		-drive if=none,id=log,format=raw,file=$(DISK) -device nvme,serial=log,drive=log

disk:
	truncate -s 8M $@
	printf 'label: gpt\ntype=54F90043-8FC5-42A3-B361-FCE2E111AB75\n' | PATH=$$PATH:/usr/sbin sfdisk -q $@

test: BOOTX64.EFI
	@sh test.sh

count:
	@wc -l net.h $(KERNEL)
	@wc -l call.S window.c page.h page.c talk.h talk.c image.h image.c std.h std.c math.c $(PROGRAMS)

.PHONY: run test count
.PRECIOUS: %.o
