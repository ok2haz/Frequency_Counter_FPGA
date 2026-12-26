/**
 * @file str_copy.h
 * @brief Kopie retezce s orezem, vzdy ukoncena nulou.
 * @details Stejny vysledek jako `strncpy(dst, src, n - 1); dst[n - 1] = 0;`
 * vcetne vyplne zbytku nulami (na tu spoleha porovnani blobu a snapshotu).
 * Orez je zde zamerny, proto ne strncpy: GCC ho pri -O2 hlasi jako varovani.
 */
#ifndef STR_COPY_H
#define STR_COPY_H

#include <string.h>

/** @param n velikost cile v bajtech (>= 1); cte se nejvys n - 1 bajtu zdroje. */
static inline void str_copy(char *dst, size_t n, const char *src)
{
    size_t l = strnlen(src, n - 1u);
    memcpy(dst, src, l);
    memset(dst + l, 0, n - l);
}

#endif /* STR_COPY_H */
