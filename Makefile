# Makefile — NoroshiOS build system

CC      = gcc
CFLAGS  = -m32 -ffreestanding -fno-stack-protector -nostdlib -O2 -fno-pic -fno-pie

LD      = ld
# -T linker.ld  usa nosso script para controlar a ordem dos arquivos
# --oformat binary  gera binário cru (sem headers ELF)
LDFLAGS = -m elf_i386 -T linker.ld --oformat binary

all: os.img

boot.bin: boot.asm
	nasm -f bin boot.asm -o boot.bin

# entry.asm: ponto de entrada garantido em 0x1000 (via linker.ld)
entry.o: entry.asm
	nasm -f elf32 entry.asm -o entry.o

# isr.asm: stubs de interrupção (PUSHA/POPA + IRET)
isr.o: isr.asm
	nasm -f elf32 isr.asm -o isr.o

kernel.o: kernel.c
	$(CC) $(CFLAGS) -c kernel.c -o kernel.o

idt.o: idt.c
	$(CC) $(CFLAGS) -c idt.c -o idt.o

# Ordem: entry.o PRIMEIRO (linker.ld garante .text.entry antes de tudo)
pmm.o: pmm.c
	$(CC) $(CFLAGS) -c pmm.c -o pmm.o

paging.o: paging.c
	$(CC) $(CFLAGS) -c paging.c -o paging.o

kernel.bin: entry.o isr.o kernel.o idt.o pmm.o paging.o
	$(LD) $(LDFLAGS) entry.o isr.o kernel.o idt.o pmm.o paging.o -o kernel.bin

os.img: boot.bin kernel.bin
	cat boot.bin kernel.bin > os.img

run: os.img
	qemu-system-i386 -drive format=raw,file=os.img

clean:
	rm -f boot.bin entry.o isr.o kernel.o idt.o pmm.o paging.o kernel.bin os.img
