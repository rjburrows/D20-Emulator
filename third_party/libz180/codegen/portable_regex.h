#ifndef D20_OPCODE_PORTABLE_REGEX_H
#define D20_OPCODE_PORTABLE_REGEX_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { void* implementation; } regex_t;
typedef struct { int rm_so, rm_eo; } regmatch_t;
enum { REG_EXTENDED = 1 };

int regcomp(regex_t* pattern, const char* expression, int flags);
int regexec(const regex_t* pattern, const char* text, size_t count,
            regmatch_t* matches, int flags);
void regfree(regex_t* pattern);

#ifdef __cplusplus
}
#endif

#endif
