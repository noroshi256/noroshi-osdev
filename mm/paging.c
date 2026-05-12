/* paging.c — Paginação x86 (2-level paging, 4KB pages)
 *
 * Responsabilidades:
 *   1. Alocar do PMM: 1 Page Directory + 4 Page Tables
 *   2. Preencher identity mapping: virtual == físico para os primeiros 16MB
 *   3. Carregar CR3 e ativar paginação via CR0
 *
 * Depois que paging_init() retornar, a MMU está ativa.
 * Todo acesso de memória passa pela tradução de endereços.
 */

/* Flags de cada entrada (PDE / PTE) — bits 0-11:
 *
 *  bit 0 (P)   = Present  — 1 = entrada válida, 0 = CPU gera page fault
 *  bit 1 (R/W) = Read/Write — 1 = leitura e escrita, 0 = só leitura
 *  bit 2 (U/S) = User/Supervisor — 0 = só ring 0 (kernel)
 *
 *  bits 12-31  = endereço físico da PT ou página (alinhado a 4KB)
 *                Os 12 bits baixos do endereço são sempre 0 (alinhamento),
 *                então podemos usar esses bits para os flags sem conflito.
 */
#define PAGE_PRESENT  (1u << 0)
#define PAGE_WRITE    (1u << 1)
#define PAGE_USER     (1u << 2)   /* U/S=1: ring3 pode acessar esta página */

#include "pmm.h"

/* Zera 4096 bytes (uma página) — sem memset, sem libc */
static void zero_page(void* addr) {
    unsigned int* p = (unsigned int*)addr;
    for (int i = 0; i < 1024; i++)   /* 1024 × 4 bytes = 4096 bytes */
        p[i] = 0;
}

/* Endereço do Page Directory — guardamos para poder mostrar depois */
static unsigned int* page_directory = 0;

/* paging_init — configura e ativa a paginação
 *
 * Alocações do PMM (em sequência, a partir de 0x100000):
 *   0x100000 → Page Directory
 *   0x101000 → Page Table 0 (cobre 0x000000 - 0x3FFFFF, 4MB)
 *   0x102000 → Page Table 1 (cobre 0x400000 - 0x7FFFFF, 4MB)
 *   0x103000 → Page Table 2 (cobre 0x800000 - 0xBFFFFF, 4MB) ← inclui VGA 0xB8000
 *   0x104000 → Page Table 3 (cobre 0xC00000 - 0xFFFFFF, 4MB)
 *
 * Total: 5 páginas × 4KB = 20KB de estruturas de paginação
 */
void paging_init(void) {
    /* 1. Aloca e zera o Page Directory
     *    Começar zerado garante que entradas não configuradas têm P=0.
     *    Se a CPU tentar acessar um endereço fora dos 16MB mapeados,
     *    receberá um #PF (page fault) em vez de pular para lixo. */
    page_directory = (unsigned int*)pmm_alloc_page();
    zero_page(page_directory);

    /* 2. Cria 4 Page Tables — cada uma cobre 4MB
     *
     *    Cálculo do endereço físico de cada página:
     *      t = índice da Page Table (0-3)
     *      p = índice dentro da PT   (0-1023)
     *      endereço físico = (t * 1024 + p) * 4096
     *
     *    Para t=0, p=0:   0x000000
     *    Para t=0, p=1:   0x001000
     *    Para t=1, p=0:   0x400000
     *    Para t=3, p=1023: 0xFFFF000 ≈ 0xFFFFFF (fim dos 16MB)
     */
    for (int t = 0; t < 4; t++) {
        unsigned int* pt = (unsigned int*)pmm_alloc_page();

        for (int p = 0; p < 1024; p++) {
            unsigned int phys = ((unsigned int)(t * 1024 + p)) * 4096;
            pt[p] = phys | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
        }

        /* Registra a PT no PD — PDE também precisa de PAGE_USER:
         * a CPU verifica U/S em AMBOS (PDE e PTE) para permitir acesso ring3 */
        page_directory[t] = (unsigned int)pt | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
    }

    /* 3. Carrega CR3 com o endereço físico do Page Directory
     *
     *    CR3 = Page Directory Base Register (PDBR).
     *    A CPU lê este registrador para iniciar cada tradução de endereço.
     *    Precisa ser o endereço FÍSICO (paging ainda está desligado aqui). */
    __asm__ volatile ("mov %0, %%cr3" : : "r"((unsigned int)page_directory));

    /* 4. Ativa paginação: seta o bit PG (bit 31) do CR0
     *
     *    Fazemos isso em 3 passos para preservar os outros bits do CR0:
     *      a) lê CR0
     *      b) seta bit 31
     *      c) escreve de volta
     *
     *    A instrução "mov %0, %%cr0" é a que efetivamente LIGA a MMU.
     *    A instrução SEGUINTE já é traduzida pela MMU.
     *    Como temos identity mapping, o kernel continua rodando normalmente. */
    unsigned int cr0;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= (1u << 31);
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0));

    /* Se chegamos aqui = paginação ativa e kernel ainda rodando.
     * O identity mapping funcionou — sem triple fault. */
}

/* paging_create_user_pd — cria um Page Directory por processo.
 *
 * Estratégia:
 *   1. Aloca 1 página do PMM → novo PD zerado
 *   2. Copia as 4 PDEs do PD do boot (kernel mapping: 0x000000–0xFFFFFF)
 *      para o novo PD.  As Page Tables em si são *compartilhadas* — não
 *      copiamos as PTs, só os ponteiros do PD para elas.
 *   3. Retorna o endereço físico do novo PD (vai para tasks[i].page_dir e
 *      eventualmente para CR3 no context switch).
 *
 * Por que compartilhar as PTs do kernel?
 *   Se o kernel escreve algo em 0x100000 (ex: aloca via PMM), essa escrita
 *   modifica a PT física — e todos os processos, que apontam para a mesma
 *   PT, enxergam a mudança automaticamente.  Sem sincronização extra.
 *
 * Entradas 4–1023 ficam zeradas (P=0).  Qualquer acesso a virtual > 16MB
 *   gera #PF — o que é o comportamento correto por enquanto.
 */
unsigned int paging_create_user_pd(void) {
    unsigned int *new_pd = (unsigned int *)pmm_alloc_page();
    zero_page(new_pd);

    /* Copia os 4 PDEs do kernel — compartilha as PTs, não as duplica */
    for (int i = 0; i < 4; i++)
        new_pd[i] = page_directory[i];

    return (unsigned int)new_pd;
}

/* paging_map_user_page — instala um mapeamento virt→phys num PD qualquer.
 *
 * Decomposição do endereço virtual (32-bit, paginação 2-level):
 *
 *   31      22 21      12 11        0
 *   ┌─────────┬─────────┬───────────┐
 *   │ pd_idx  │ pt_idx  │  offset   │
 *   │ 10 bits │ 10 bits │  12 bits  │
 *   └─────────┴─────────┴───────────┘
 *
 *   pd_idx  = virt >> 22         → seleciona entrada no Page Directory
 *   pt_idx  = (virt >> 12) & 0x3FF → seleciona entrada na Page Table
 *   offset  = virt & 0xFFF       → byte dentro da página (irrelevante aqui)
 *
 * Caminho:
 *   1. Olha o PDE. Se não tem PT (P=0), aloca uma do PMM, zera, e
 *      grava no PD com USER|WRITE|PRESENT.
 *      ⚠ U/S no PDE precisa ser 1 também — a CPU faz AND lógico das
 *      flags dos dois níveis pra decidir acesso ring3.
 *   2. Pega o ponteiro físico da PT (que é também virtual, identity-map).
 *   3. Grava phys | flags | PRESENT no PTE.
 *
 * Por que o cast de PT pra (unsigned int*) funciona?
 *   A PT vive em memória física, no range 0x100000+ (PMM). Esse range
 *   está identity-mapped no nosso esquema (etapa 6), então o endereço
 *   físico é também um endereço virtual válido. Vale enquanto o kernel
 *   só toca PTs de PDs alocados via PMM. */
void paging_map_user_page(unsigned int pd, unsigned int virt,
                          unsigned int phys, unsigned int flags) {
    unsigned int *pd_ptr = (unsigned int *)pd;
    unsigned int pd_idx  = virt >> 22;
    unsigned int pt_idx  = (virt >> 12) & 0x3FF;

    unsigned int *pt;
    if (!(pd_ptr[pd_idx] & PAGE_PRESENT)) {
        pt = (unsigned int *)pmm_alloc_page();
        zero_page(pt);
        pd_ptr[pd_idx] = (unsigned int)pt | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
    } else {
        /* Reutiliza PT existente — máscara remove os flags pra pegar só
         * o endereço físico (bits 12-31). */
        pt = (unsigned int *)(pd_ptr[pd_idx] & 0xFFFFF000);
    }

    pt[pt_idx] = (phys & 0xFFFFF000) | flags | PAGE_PRESENT;

    /* Se o virt mapeado pertence ao espaço do PD atualmente em CR3,
     * o TLB pode ter cacheado a tradução antiga (de "not present").
     * INVLPG invalida só essa entrada — barato e correto. */
    __asm__ volatile ("invlpg (%0)" : : "r"(virt) : "memory");
}

/* Retorna o endereço do Page Directory (para debug) */
unsigned int paging_pd_addr(void) {
    return (unsigned int)page_directory;
}

/* Retorna o valor atual de CR3 (confirmação de que foi carregado) */
unsigned int paging_get_cr3(void) {
    unsigned int val;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(val));
    return val;
}
