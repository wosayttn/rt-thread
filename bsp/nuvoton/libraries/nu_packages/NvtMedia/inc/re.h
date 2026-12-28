/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NM_TINY_REGEX_H__
#define __NM_TINY_REGEX_H__

#ifdef __cplusplus
extern "C" {
#endif

#define RE_MAX_REGEXP_OBJECTS   30
#define RE_MAX_CHAR_CLASS_LEN   40

struct regex_t
{
    unsigned char type;
    union
    {
        unsigned char  ch;
        unsigned char *ccl;
    } u;
};

struct re_prog
{
    struct regex_t tokens[RE_MAX_REGEXP_OBJECTS];
    unsigned char  ccl_buf[RE_MAX_CHAR_CLASS_LEN];
};

typedef struct regex_t *re_t;

re_t re_compile_prog(struct re_prog *prog, const char *pattern);
int re_matchp(re_t pattern, const char *text);
int re_match(const char *pattern, const char *text);

#ifdef __cplusplus
}
#endif

#endif /* __NM_TINY_REGEX_H__ */
