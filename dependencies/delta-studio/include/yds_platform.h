#ifndef YDS_PLATFORM_H
#define YDS_PLATFORM_H

// What the code base takes from the Microsoft compiler and C runtime, for the other compilers.

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if !defined(_MSC_VER)

#ifndef __forceinline
#define __forceinline inline __attribute__((always_inline))
#endif

#if !defined(_WIN32)
inline void *_aligned_malloc(size_t size, size_t alignment) {
    void *block = nullptr;
    if (alignment < sizeof(void *)) alignment = sizeof(void *);
    return posix_memalign(&block, alignment, size) == 0 ? block : nullptr;
}

inline void _aligned_free(void *block) {
    free(block);
}
#endif

// The bounds-checked string functions, as truncating ones.
inline int strcpy_s(char *dest, size_t size, const char *src) {
    if (size == 0) return 1;
    snprintf(dest, size, "%s", src);
    return 0;
}

template <size_t N>
inline int strcpy_s(char (&dest)[N], const char *src) {
    return strcpy_s(dest, N, src);
}

inline int strcat_s(char *dest, size_t size, const char *src) {
    const size_t length = strlen(dest);
    if (length >= size) return 1;
    snprintf(dest + length, size - length, "%s", src);
    return 0;
}

template <size_t N>
inline int strcat_s(char (&dest)[N], const char *src) {
    return strcat_s(dest, N, src);
}

template <typename... T_Args>
inline int sprintf_s(char *dest, size_t size, const char *format, T_Args... args) {
    return snprintf(dest, size, format, args...);
}

template <size_t N, typename... T_Args>
inline int sprintf_s(char (&dest)[N], const char *format, T_Args... args) {
    return snprintf(dest, N, format, args...);
}

inline int fopen_s(FILE **file, const char *path, const char *mode) {
    *file = fopen(path, mode);
    return *file != nullptr ? 0 : 1;
}

#endif /* !_MSC_VER */

#endif /* YDS_PLATFORM_H */
