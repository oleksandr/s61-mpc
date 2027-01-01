#ifndef S61_ASSERT_H
#define S61_ASSERT_H

#include <stdio.h>
#include <stdlib.h>

/*
 * Always-on runtime assertion for programmer errors. Never stripped by NDEBUG.
 * Operational errors must use explicit typed status enums instead.
 */
_Noreturn static inline void s61_assert_fail(
    const char *file_path,
    int line_number,
    const char *condition_text)
{
    (void)fprintf(
        stderr,
        "s61_assert failed: %s:%d: %s\n",
        file_path,
        line_number,
        condition_text);
    (void)fflush(stderr);
    abort();
}

#define s61_assert(cond)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            s61_assert_fail(__FILE__, __LINE__, #cond);     \
        }                                                   \
    } while (0)

#define S61_STATIC_ASSERT(cond, msg) _Static_assert((cond), msg)

#endif /* S61_ASSERT_H */
