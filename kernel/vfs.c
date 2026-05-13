/* vfs.c — Ramdisk: sistema de arquivos simples em RAM
 *
 * Sem disco, sem drivers. Os arquivos vivem num array estático.
 * fd (file descriptor) = índice nesse array (0..MAX_FILES-1).
 *
 * Limites intencionais (OS educacional):
 *   - MAX_FILES    = 8   arquivos simultâneos
 *   - MAX_NAMELEN  = 32  chars no nome
 *   - MAX_FILESIZE = 512 bytes por arquivo
 */

#include "vfs.h"

static ramdisk_entry_t ramdisk[MAX_FILES];

/* ── Helpers de string (sem libc) ────────────────────────────────── */

static unsigned int kstrlen(const char *s) {
    unsigned int n = 0;
    while (s[n]) n++;
    return n;
}

static int kstreq(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return *a == *b;   /* 1 se iguais, 0 se não */
}

static void kstrcpy(char *dst, const char *src, unsigned int max) {
    unsigned int i = 0;
    while (i < max - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

static void kmemcpy(char *dst, const char *src, unsigned int n) {
    for (unsigned int i = 0; i < n; i++) dst[i] = src[i];
}

/* ── API pública ─────────────────────────────────────────────────── */

void vfs_init(void) {
    for (int i = 0; i < MAX_FILES; i++) {
        ramdisk[i].used    = 0;
        ramdisk[i].size    = 0;
        ramdisk[i].name[0] = '\0';
    }
}

/* vfs_create — cria um arquivo novo ou reabre se já existir.
 * Retorna o fd (índice) ou -1 se não houver espaço. */
int vfs_create(const char *name) {
    for (int i = 0; i < MAX_FILES; i++)
        if (ramdisk[i].used && kstreq(ramdisk[i].name, name))
            return i;   /* já existe — devolve o fd existente */

    for (int i = 0; i < MAX_FILES; i++) {
        if (!ramdisk[i].used) {
            ramdisk[i].used = 1;
            ramdisk[i].size = 0;
            kstrcpy(ramdisk[i].name, name, MAX_NAMELEN);
            return i;
        }
    }
    return -1;
}

/* vfs_open — abre arquivo existente por nome.
 * Retorna fd ou -1 se não encontrado. */
int vfs_open(const char *name) {
    for (int i = 0; i < MAX_FILES; i++)
        if (ramdisk[i].used && kstreq(ramdisk[i].name, name))
            return i;
    return -1;
}

/* vfs_write — escreve string null-terminated no arquivo (sobrescreve).
 * Trunca em MAX_FILESIZE-1. Retorna bytes escritos ou -1. */
int vfs_write(int fd, const char *data) {
    if (fd < 0 || fd >= MAX_FILES || !ramdisk[fd].used) return -1;
    unsigned int len = kstrlen(data);
    if (len >= MAX_FILESIZE) len = MAX_FILESIZE - 1;
    kmemcpy(ramdisk[fd].data, data, len);
    ramdisk[fd].data[len] = '\0';
    ramdisk[fd].size = len;
    return (int)len;
}

/* vfs_read — copia conteúdo do arquivo em buf.
 * Copia no máximo maxlen-1 bytes + '\0'. Retorna bytes copiados ou -1. */
int vfs_read(int fd, char *buf, unsigned int maxlen) {
    if (fd < 0 || fd >= MAX_FILES || !ramdisk[fd].used) return -1;
    unsigned int n = ramdisk[fd].size;
    if (n >= maxlen) n = maxlen - 1;
    kmemcpy(buf, ramdisk[fd].data, n);
    buf[n] = '\0';
    return (int)n;
}

/* vfs_write_bin — escreve dados binários (pode conter bytes '\0') no arquivo.
 * Diferente de vfs_write, não usa kstrlen: copia exatamente `size` bytes.
 * Necessário para ELF, que tem null bytes em headers e padding. */
int vfs_write_bin(int fd, const unsigned char *data, unsigned int size) {
    if (fd < 0 || fd >= MAX_FILES || !ramdisk[fd].used) return -1;
    if (size > MAX_FILESIZE) size = MAX_FILESIZE;
    for (unsigned int i = 0; i < size; i++)
        ramdisk[fd].data[i] = (char)data[i];
    ramdisk[fd].size = size;
    return (int)size;
}

/* vfs_get — devolve ponteiro direto para a entrada (para sys_list).
 * Retorna NULL se fd inválido. */
ramdisk_entry_t *vfs_get(int fd) {
    if (fd < 0 || fd >= MAX_FILES) return (ramdisk_entry_t *)0;
    return &ramdisk[fd];
}
