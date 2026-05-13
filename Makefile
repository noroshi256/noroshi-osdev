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

# ── ELF user program (etapa 15) ──────────────────────────────────────────
# hello_user.asm → hello_user.o → hello_user.elf (ELF executável em 0x08048000)
#   --strip-all: remove section headers e símbolos → ELF mínimo (~300 bytes)
# hello_user_bin.o: objcopy converte o ELF binário em objeto linkável com
#   três símbolos automáticos:
#     _binary_hello_user_elf_start  (ponteiro para o início do blob)
#     _binary_hello_user_elf_end    (ponteiro para o fim)
#     _binary_hello_user_elf_size   (símbolo no endereço = tamanho; use end-start)

hello_user.o: user/hello_user.asm
	nasm -f elf32 user/hello_user.asm -o hello_user.o

hello_user.elf: hello_user.o
	$(LD) -m elf_i386 -Ttext=0x08048000 -n --strip-all hello_user.o -o hello_user.elf

hello_user_bin.o: hello_user.elf
	objcopy -I binary -O elf32-i386 -B i386 hello_user.elf hello_user_bin.o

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

elf.o: kernel/elf.c
	$(CC) $(CFLAGS) -c kernel/elf.c -o elf.o

kernel.bin: entry.o isr.o ring3.o shell.o hello_user_bin.o kernel.o gdt.o idt.o pmm.o paging.o sched.o vfs.o elf.o
	$(LD) $(LDFLAGS) entry.o isr.o ring3.o shell.o hello_user_bin.o kernel.o gdt.o idt.o pmm.o paging.o sched.o vfs.o elf.o -o kernel.bin

os.img: boot.bin kernel.bin
	cat boot.bin kernel.bin > os.img

run: os.img
	qemu-system-i386 -drive format=raw,file=os.img

# ── Test build ─────────────────────────────────────────────────────
# Compila o kernel com -DKTEST: kernel_main desvia pra ktest_run() em vez
# de iniciar o scheduler. Objetos com sufixo -t pra não pisar no build normal.

TEST_CFLAGS = $(CFLAGS) -DKTEST

kernel-t.o: kernel/kernel.c
	$(CC) $(TEST_CFLAGS) -c kernel/kernel.c -o kernel-t.o

ktest.o: tests/ktest.c
	$(CC) $(TEST_CFLAGS) -Itests -c tests/ktest.c -o ktest.o

kernel-test.bin: entry.o isr.o ring3.o shell.o hello_user_bin.o kernel-t.o gdt.o idt.o pmm.o paging.o sched.o vfs.o elf.o ktest.o
	$(LD) $(LDFLAGS) entry.o isr.o ring3.o shell.o hello_user_bin.o kernel-t.o gdt.o idt.o pmm.o paging.o sched.o vfs.o elf.o ktest.o -o kernel-test.bin

os-test.img: boot.bin kernel-test.bin
	cat boot.bin kernel-test.bin > os-test.img

# `make test` — boot headless, captura serial, checa exit code do QEMU.
# isa-debug-exit faz QEMU sair com (code<<1)|1, então 0x10 → 33, 0x11 → 35.
test: os-test.img
	@echo "── Running NoroshiOS kernel tests ──"
	@set +e; \
	qemu-system-i386 -drive format=raw,file=os-test.img \
		-device isa-debug-exit,iobase=0xf4,iosize=0x04 \
		-serial stdio -display none -no-reboot; \
	code=$$?; \
	echo "── QEMU exit: $$code ──"; \
	if [ $$code -eq 33 ]; then \
		echo "✅ ALL TESTS PASSED"; exit 0; \
	elif [ $$code -eq 35 ]; then \
		echo "❌ TESTS FAILED"; exit 1; \
	else \
		echo "⚠️  Unexpected exit code (boot crash?)"; exit 2; \
	fi

clean:
	rm -f boot.bin entry.o isr.o ring3.o shell.o kernel.o gdt.o idt.o pmm.o paging.o sched.o vfs.o elf.o kernel.bin os.img \
	      hello_user.o hello_user.elf hello_user_bin.o \
	      kernel-t.o ktest.o kernel-test.bin os-test.img
