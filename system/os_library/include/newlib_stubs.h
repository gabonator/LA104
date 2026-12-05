#pragma once
// Include this header in exactly ONE source file of an application.
//
// Since newlib 4.x (arm-none-eabi-gcc 14), anything touching newlib's
// reentrancy structure (_impure_ptr) - e.g. rand()/srand(), or errno set by
// libm functions such as powf()/logf() - pulls in the whole stdio + malloc
// machinery, which needs _sbrk/_read/_write/_close/_lseek syscalls that
// LA104 applications do not have. These replacements avoid that.

#include <stdlib.h>

#if defined(__arm__) && defined(__NEWLIB__)

#ifdef __cplusplus
extern "C" {
#endif

static unsigned long long _app_rand_next = 1;

// Same generator as newlib's rand(): 64-bit LCG, RAND_MAX = 0x7fffffff
void srand(unsigned int seed)
{
    _app_rand_next = seed;
}

int rand(void)
{
    _app_rand_next = _app_rand_next * 6364136223846793005ULL + 1;
    return (int)((_app_rand_next >> 32) & 0x7fffffff);
}

int* __errno(void)
{
    static int _app_errno = 0;
    return &_app_errno;
}

#ifdef __cplusplus
}
#endif

#endif
