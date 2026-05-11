# Makefile — NoroshiOS build system

CC      = gcc
CFLAGS  = -m32 -ffreestanding -fno-stack-protector -nostdlib -O2 -fno-pic -fno-pie -Iinclude

LD      = ld
LDFLAGS = -m elf_i386 -T linker.ld --oformat binary

all: os.img

boot.bin: arch/x86/boot.asm
	nasm -f bin arch/x86/boot.asm -o boot.bin

entry.o: arch/x86/entry.asm
	nasm -f elf32 arch/x86/entry.asm -o entry.o

isr.o: arch/x86/isr.asm
	nasm -f elf32 arch/x86/isr.asm -o isr.o

ring3.o: arch/x86/ring3.asm
	nasm -f elf32 arch/x86/ring3.asm -o ring3.o

shell.o: user/shell.asm
	nasm -f elf32 user/shell.asm -o shell.o

gdt.o: arch/x86/gdt.c
	$(CC) $(CFLAGS) -c arch/x86/gdt.c -o gdt.o

idt.o: arch/x86/idt.c
	$(CC) $(CFLAGS) -c arch/x86/idt.c -o idt.o

kernel.o: kernel/kernel.c
	$(CC) $(CFLAGS) -c kernel/kernel.c -o kernel.o

pmm.o: mm/pmm.c
	$(CC) $(CFLAGS) -c mm/pmm.c -o pmm.o

paging.o: mm/paging.c
	$(CC) $(CFLAGS) -c mm/paging.c -o paging.o

sched.o: kernel/sched.c
	$(CC) $(CFLAGS) -c kernel/sched.c -o sched.o

vfs.o: kernel/vfs.c
	$(CC) $(CFLAGS) -c kernel/vfs.c -o vfs.o

kernel.bin: entry.o isr.o ring3.o shell.o kernel.o gdt.o idt.o pmm.o paging.o sched.o vfs.o
	$(LD) $(LDFLAGS) entry.o isr.o ring3.o shell.o kernel.o gdt.o idt.o pmm.o paging.o sched.o vfs.o -o kernel.bin

os.img: boot.bin kernel.bin
	cat boot.bin kernel.bin > os.img

run: os.img
	qemu-system-i386 -drive format=raw,file=os.img

clean:
	rm -f boot.bin entry.o isr.o ring3.o shell.o kernel.o gdt.o idt.o pmm.o paging.o sched.o vfs.o kernel.bin os.img
