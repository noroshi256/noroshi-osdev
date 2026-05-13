#pragma once

/* Formatos ELF32 necessários para o loader mínimo do NoroshiOS.
 *
 * Referência: System V ABI, "ELF-64 Object File Format" (adaptado para 32-bit).
 * Só definimos os campos que realmente usamos — sem cruft desnecessário.
 */

/* Identificação no e_ident[0..3] — os primeiros 4 bytes de qualquer ELF válido */
#define ELF_MAGIC   0x464C457Fu   /* "\x7fELF" little-endian como uint32 */

/* e_type: tipo do executável */
#define ET_EXEC     2u            /* executável (não relocável, não shared) */

/* e_machine: arquitetura alvo */
#define EM_386      3u            /* Intel 80386 */

/* p_type: tipo do segmento no program header */
#define PT_LOAD     1u            /* segmento a ser carregado em memória */

/* ELF Header de 32 bits (52 bytes) */
typedef struct {
    unsigned int   e_magic;       /* 0x7f 'E' 'L' 'F' */
    unsigned char  e_class;       /* 1 = 32-bit, 2 = 64-bit */
    unsigned char  e_data;        /* 1 = little-endian */
    unsigned char  e_version_id;
    unsigned char  e_osabi;
    unsigned char  e_pad[8];
    unsigned short e_type;        /* ET_EXEC */
    unsigned short e_machine;     /* EM_386 */
    unsigned int   e_version;
    unsigned int   e_entry;       /* endereço virtual do _start */
    unsigned int   e_phoff;       /* offset do program header table no arquivo */
    unsigned int   e_shoff;
    unsigned int   e_flags;
    unsigned short e_ehsize;      /* 52 para ELF32 */
    unsigned short e_phentsize;   /* 32 para ELF32 */
    unsigned short e_phnum;       /* número de program headers */
    unsigned short e_shentsize;
    unsigned short e_shnum;
    unsigned short e_shstrndx;
} __attribute__((packed)) Elf32_Ehdr;

/* Program Header de 32 bits (32 bytes) — descreve um segmento */
typedef struct {
    unsigned int p_type;    /* PT_LOAD = 1 */
    unsigned int p_offset;  /* onde começa o segmento no arquivo ELF */
    unsigned int p_vaddr;   /* endereço virtual onde deve ser carregado */
    unsigned int p_paddr;   /* endereço físico (ignorado em OS com VM) */
    unsigned int p_filesz;  /* bytes do arquivo a copiar */
    unsigned int p_memsz;   /* bytes em memória (p_memsz >= p_filesz; diferença = zero-fill) */
    unsigned int p_flags;   /* PF_X=1, PF_W=2, PF_R=4 */
    unsigned int p_align;   /* alinhamento requerido (geralmente 0x1000) */
} __attribute__((packed)) Elf32_Phdr;

/* Carrega um ELF executável de `data[0..size)` em um novo espaço de endereço.
 *
 * Para cada segmento PT_LOAD:
 *   - Aloca páginas físicas via PMM
 *   - Copia bytes do arquivo para as páginas (aproveitando o identity-map do kernel)
 *   - Mapeia as páginas no PD da nova task via paging_map_user_page()
 *
 * Saída:
 *   *out_pd    = endereço físico do Page Directory da nova task (para CR3)
 *   *out_entry = endereço virtual do entry point (e_entry do ELF header)
 *
 * Retorna 0 em caso de sucesso, -1 em erro (magic inválido, tipo errado, etc.). */
int elf_load(const unsigned char *data, unsigned int size,
             unsigned int *out_pd, unsigned int *out_entry);
