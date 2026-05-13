/* elf.c — ELF loader mínimo para o NoroshiOS (etapa 15)
 *
 * Carrega executáveis ELF32 do ramdisk para um novo espaço de endereço.
 *
 * Algoritmo central:
 *   1. Valida magic e tipo do ELF
 *   2. Para cada segmento PT_LOAD, aloca páginas físicas via PMM
 *   3. Escreve os dados nas páginas ANTES de mapeá-las no PD da task
 *      (isso funciona porque o kernel tem identity-map de toda a RAM física:
 *       se pmm_alloc_page() devolveu 0x00200000, escrever em *(char*)0x00200000
 *       atinge diretamente essa página — sem precisar mapeá-la primeiro)
 *   4. Mapeia cada página no PD da nova task via paging_map_user_page()
 */

#include "elf.h"
#include "pmm.h"
#include "paging.h"

/* Auxiliares sem libc ─────────────────────────────────────────── */

static void kzero(void *dst, unsigned int n) {
    unsigned char *p = (unsigned char *)dst;
    for (unsigned int i = 0; i < n; i++) p[i] = 0;
}

static void kmemcpy_elf(void *dst, const void *src, unsigned int n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    for (unsigned int i = 0; i < n; i++) d[i] = s[i];
}

/* Máximo de PHDRs que processamos — suficiente para programas simples */
#define MAX_PHDRS 8

int elf_load(const unsigned char *data, unsigned int size,
             unsigned int *out_pd, unsigned int *out_entry)
{
    /* ── 1. Valida o ELF header ──────────────────────────────────── */

    if (size < 52) return -1;   /* menor que um ELF header de 32 bits */

    const Elf32_Ehdr *eh = (const Elf32_Ehdr *)data;

    if (eh->e_magic   != ELF_MAGIC) return -1;
    if (eh->e_class   != 1)         return -1;   /* 1 = 32-bit */
    if (eh->e_data    != 1)         return -1;   /* 1 = little-endian */
    if (eh->e_type    != ET_EXEC)   return -1;
    if (eh->e_machine != EM_386)    return -1;

    if (eh->e_phoff == 0 || eh->e_phnum == 0)  return -1;
    if (eh->e_phentsize < 32)                  return -1;

    unsigned int num_phdrs = eh->e_phnum;
    if (num_phdrs > MAX_PHDRS) num_phdrs = MAX_PHDRS;

    /* ── 2. Cria o Page Directory da nova task ───────────────────── */
    unsigned int pd = paging_create_user_pd();

    /* ── 3. Itera os Program Headers e carrega segmentos PT_LOAD ─── */
    for (unsigned int i = 0; i < num_phdrs; i++) {
        unsigned int ph_off = eh->e_phoff + i * eh->e_phentsize;
        if (ph_off + 32 > size) break;

        const Elf32_Phdr *ph = (const Elf32_Phdr *)(data + ph_off);

        if (ph->p_type != PT_LOAD)  continue;   /* ignora não-LOAD */
        if (ph->p_memsz == 0)       continue;

        /* Alinha o início do segmento para baixo (para a página) */
        unsigned int virt_start = ph->p_vaddr & ~0xFFFu;
        unsigned int virt_end   = (ph->p_vaddr + ph->p_memsz + 0xFFFu) & ~0xFFFu;

        /* Para cada página do segmento: */
        for (unsigned int virt = virt_start; virt < virt_end; virt += 4096) {
            unsigned int phys = (unsigned int)pmm_alloc_page();

            /* O kernel tem identity-map para toda a RAM física (0–16 MB).
             * pmm_alloc_page() devolve um endereço dentro desse range.
             * Podemos escrever diretamente em `phys` como ponteiro C. */
            unsigned char *page_buf = (unsigned char *)phys;
            kzero(page_buf, 4096);

            /* Determina quanto do conteúdo do arquivo cai nessa página.
             *
             *   Arquivo cobre: [p_vaddr, p_vaddr + p_filesz)
             *   Esta página cobre: [virt, virt + 4096)
             *   Interseção: [max(p_vaddr, virt), min(p_vaddr+p_filesz, virt+4096))
             */
            unsigned int file_start = ph->p_vaddr;
            unsigned int file_end   = ph->p_vaddr + ph->p_filesz;

            unsigned int seg_lo = (file_start > virt)       ? file_start : virt;
            unsigned int seg_hi = (file_end   < virt + 4096) ? file_end   : virt + 4096;

            if (seg_lo < seg_hi) {
                unsigned int dst_off = seg_lo - virt;                     /* offset na página */
                unsigned int src_off = seg_lo - ph->p_vaddr;             /* offset no arquivo */
                unsigned int copy_n  = seg_hi - seg_lo;

                unsigned int src_abs = ph->p_offset + src_off;
                if (src_abs + copy_n <= size)
                    kmemcpy_elf(page_buf + dst_off, data + src_abs, copy_n);
            }

            /* Mapeia a página no PD da task com flags de user-space */
            paging_map_user_page(pd, virt, phys, PG_USER | PG_WRITE);
        }
    }

    *out_pd    = pd;
    *out_entry = eh->e_entry;
    return 0;
}
