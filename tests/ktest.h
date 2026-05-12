#pragma once

/* ktest.h — Framework mínimo de testes para o kernel.
 *
 * Sem libc, sem heap dinâmico, sem setjmp.  Cada teste é uma função void
 * registrada manualmente em ktest_run().  Asserts incrementam contadores
 * globais — não abortam o teste atual (queremos ver TODAS as falhas,
 * não só a primeira).
 *
 * Saída dupla: VGA (visualização interativa) + COM1 (captura em CI).
 */

/* Contadores acessados pelos asserts e pelo runner. */
extern int ktest_total;
extern int ktest_failed;
extern int ktest_current_failed;  /* falhas dentro do teste atual */

/* Imprime uma linha em VGA + serial.  Cor só aplica ao VGA. */
void ktest_log(const char *s);
void ktest_log_dec(unsigned int n);
void ktest_log_hex(unsigned int n);

/* Inicia/finaliza um teste — chamados pelas macros TEST/END abaixo. */
void ktest_begin(const char *name);
void ktest_end(void);

/* Ponto de entrada: executa todos os testes e chama qemu_exit. */
void ktest_run(void);

/* ── Macros de assert ───────────────────────────────────────────────
 *
 * KTEST_ASSERT(expr, msg): se expr for falsa, registra falha com msg.
 * KTEST_ASSERT_EQ(a, b):   versão para igualdade, imprime ambos valores.
 *
 * As macros usam um do { ... } while(0) clássico para virarem statement
 * único (permite `if (cond) KTEST_ASSERT(...); else ...` sem ambiguidade).
 */

#define KTEST_ASSERT(expr, msg)                                        \
    do {                                                               \
        if (!(expr)) {                                                 \
            ktest_failed++;                                            \
            ktest_current_failed++;                                    \
            ktest_log("    FAIL: ");                                   \
            ktest_log(msg);                                            \
            ktest_log("\n");                                           \
        }                                                              \
    } while (0)

#define KTEST_ASSERT_EQ(a, b, msg)                                     \
    do {                                                               \
        unsigned int _a = (unsigned int)(a);                           \
        unsigned int _b = (unsigned int)(b);                           \
        if (_a != _b) {                                                \
            ktest_failed++;                                            \
            ktest_current_failed++;                                    \
            ktest_log("    FAIL: ");                                   \
            ktest_log(msg);                                            \
            ktest_log("  (got=");                                      \
            ktest_log_hex(_a);                                         \
            ktest_log(" expected=");                                   \
            ktest_log_hex(_b);                                         \
            ktest_log(")\n");                                          \
        }                                                              \
    } while (0)

#define KTEST_ASSERT_NE(a, b, msg) KTEST_ASSERT((a) != (b), msg)

/* TEST/END: delimitam um teste, atualizam contadores e imprimem header.
 * Uso:
 *   TEST("pmm: alloc returns aligned address") {
 *       void *p = pmm_alloc_page();
 *       KTEST_ASSERT(((unsigned int)p & 0xFFF) == 0, "not page-aligned");
 *   } END
 */
#define TEST(name) do { ktest_begin(name);
#define END        ktest_end(); } while (0);
