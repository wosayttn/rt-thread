/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stddef.h>
#include "re.h"

enum
{
    RE_UNUSED = 0,
    RE_DOT,
    RE_BEGIN,
    RE_END,
    RE_QUESTIONMARK,
    RE_STAR,
    RE_PLUS,
    RE_CHAR,
    RE_CHAR_CLASS,
    RE_INV_CHAR_CLASS,
    RE_DIGIT,
    RE_NOT_DIGIT,
    RE_ALPHA,
    RE_NOT_ALPHA,
    RE_WHITESPACE,
    RE_NOT_WHITESPACE
};

static int matchpattern(struct regex_t *pattern, const char *text);

static int matchdigit(char c)
{
    return (c >= '0') && (c <= '9');
}

static int matchalpha(char c)
{
    return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z'));
}

static int matchwhitespace(char c)
{
    return (c == ' ') || (c == '\t') || (c == '\n') ||
           (c == '\r') || (c == '\f') || (c == '\v');
}

static int matchalphanum(char c)
{
    return (c == '_') || matchalpha(c) || matchdigit(c);
}

static int matchrange(char c, const char *str)
{
    return (c != '-') && (str[0] != '\0') && (str[0] != '-') &&
           (str[1] == '-') && (str[2] != '\0') &&
           (c >= str[0]) && (c <= str[2]);
}

static int ismetachar(char c)
{
    return (c == 's') || (c == 'S') || (c == 'w') ||
           (c == 'W') || (c == 'd') || (c == 'D');
}

static int matchmetachar(char c, const char *str)
{
    switch (str[0])
    {
    case 'd': return matchdigit(c);
    case 'D': return !matchdigit(c);
    case 'w': return matchalphanum(c);
    case 'W': return !matchalphanum(c);
    case 's': return matchwhitespace(c);
    case 'S': return !matchwhitespace(c);
    default:  return (c == str[0]);
    }
}

static int matchcharclass(char c, const char *str)
{
    const char *start = str;

    do
    {
        if (matchrange(c, str))
        {
            return 1;
        }
        if (str[0] == '\\')
        {
            str++;
            if (matchmetachar(c, str))
            {
                return 1;
            }
            if ((c == str[0]) && !ismetachar(c))
            {
                return 1;
            }
        }
        else if (c == str[0])
        {
            if (c == '-')
            {
                return (str == start) || (str[1] == '\0');
            }
            return 1;
        }
    }
    while (*str++ != '\0');

    return 0;
}

static int matchone(struct regex_t p, char c)
{
    switch (p.type)
    {
    case RE_DOT:            return 1;
    case RE_CHAR_CLASS:     return matchcharclass(c, (const char *)p.u.ccl);
    case RE_INV_CHAR_CLASS: return !matchcharclass(c, (const char *)p.u.ccl);
    case RE_DIGIT:          return matchdigit(c);
    case RE_NOT_DIGIT:      return !matchdigit(c);
    case RE_ALPHA:          return matchalphanum(c);
    case RE_NOT_ALPHA:      return !matchalphanum(c);
    case RE_WHITESPACE:     return matchwhitespace(c);
    case RE_NOT_WHITESPACE: return !matchwhitespace(c);
    default:                return ((char)p.u.ch == c);
    }
}

static int matchstar(struct regex_t p, struct regex_t *pattern, const char *text)
{
    do
    {
        if (matchpattern(pattern, text))
        {
            return 1;
        }
    }
    while ((*text != '\0') && matchone(p, *text++));

    return 0;
}

static int matchplus(struct regex_t p, struct regex_t *pattern, const char *text)
{
    while ((*text != '\0') && matchone(p, *text++))
    {
        if (matchpattern(pattern, text))
        {
            return 1;
        }
    }
    return 0;
}

static int matchquestion(struct regex_t p, struct regex_t *pattern, const char *text)
{
    if (p.type == RE_UNUSED)
    {
        return 1;
    }
    if (matchpattern(pattern, text))
    {
        return 1;
    }
    if ((*text != '\0') && matchone(p, *text++))
    {
        return matchpattern(pattern, text);
    }
    return 0;
}

static int matchpattern(struct regex_t *pattern, const char *text)
{
    do
    {
        if ((pattern[0].type == RE_UNUSED) || (pattern[1].type == RE_QUESTIONMARK))
        {
            return matchquestion(pattern[0], &pattern[2], text);
        }
        if (pattern[1].type == RE_STAR)
        {
            return matchstar(pattern[0], &pattern[2], text);
        }
        if (pattern[1].type == RE_PLUS)
        {
            return matchplus(pattern[0], &pattern[2], text);
        }
        if ((pattern[0].type == RE_END) && (pattern[1].type == RE_UNUSED))
        {
            return (text[0] == '\0');
        }
    }
    while ((*text != '\0') && matchone(*pattern++, *text++));

    return 0;
}

static int compile_char_class(const char *pattern,
                              int *pi,
                              struct regex_t *out_tok,
                              unsigned char *ccl_buf,
                              int *pccl_idx)
{
    int i = *pi;
    int buf_begin = *pccl_idx;

    if (pattern[i + 1] == '^')
    {
        out_tok->type = RE_INV_CHAR_CLASS;
        i++;
    }
    else
    {
        out_tok->type = RE_CHAR_CLASS;
    }

    while ((pattern[++i] != ']') && (pattern[i] != '\0'))
    {
        if (pattern[i] == '\\')
        {
            if (*pccl_idx >= (RE_MAX_CHAR_CLASS_LEN - 1))
            {
                return -1;
            }
            ccl_buf[(*pccl_idx)++] = (unsigned char)pattern[i++];
        }
        else if (*pccl_idx >= RE_MAX_CHAR_CLASS_LEN)
        {
            return -1;
        }
        ccl_buf[(*pccl_idx)++] = (unsigned char)pattern[i];
    }

    if ((pattern[i] == '\0') || (*pccl_idx >= RE_MAX_CHAR_CLASS_LEN))
    {
        return -1;
    }

    ccl_buf[(*pccl_idx)++] = 0U;
    out_tok->u.ccl = &ccl_buf[buf_begin];
    *pi = i;
    return 0;
}

static void compile_escape(const char *pattern, int *pi, struct regex_t *out_tok)
{
    int i = *pi;

    if (pattern[i + 1] == '\0')
    {
        out_tok->type = RE_CHAR;
        out_tok->u.ch = (unsigned char)pattern[i];
        return;
    }

    i++;
    switch (pattern[i])
    {
    case 'd': out_tok->type = RE_DIGIT;          break;
    case 'D': out_tok->type = RE_NOT_DIGIT;      break;
    case 'w': out_tok->type = RE_ALPHA;          break;
    case 'W': out_tok->type = RE_NOT_ALPHA;      break;
    case 's': out_tok->type = RE_WHITESPACE;     break;
    case 'S': out_tok->type = RE_NOT_WHITESPACE; break;
    default:
        out_tok->type = RE_CHAR;
        out_tok->u.ch = (unsigned char)pattern[i];
        break;
    }
    *pi = i;
}

re_t re_compile_prog(struct re_prog *prog, const char *pattern)
{
    int ccl_bufidx = 0;
    int i = 0;
    int j = 0;

    if ((prog == NULL) || (pattern == NULL))
    {
        return NULL;
    }

    while ((pattern[i] != '\0') && ((j + 1) < RE_MAX_REGEXP_OBJECTS))
    {
        char c = pattern[i];

        switch (c)
        {
        case '^': prog->tokens[j].type = RE_BEGIN;        break;
        case '$': prog->tokens[j].type = RE_END;          break;
        case '.': prog->tokens[j].type = RE_DOT;          break;
        case '*': prog->tokens[j].type = RE_STAR;         break;
        case '+': prog->tokens[j].type = RE_PLUS;         break;
        case '?': prog->tokens[j].type = RE_QUESTIONMARK; break;
        case '\\':
            compile_escape(pattern, &i, &prog->tokens[j]);
            break;
        case '[':
            if (compile_char_class(pattern, &i, &prog->tokens[j], prog->ccl_buf, &ccl_bufidx) != 0)
            {
                return NULL;
            }
            break;
        default:
            prog->tokens[j].type = RE_CHAR;
            prog->tokens[j].u.ch = (unsigned char)c;
            break;
        }
        i++;
        j++;
    }

    prog->tokens[j].type = RE_UNUSED;
    return prog->tokens;
}

int re_matchp(re_t pattern, const char *text)
{
    int idx = -1;

    if ((pattern == NULL) || (text == NULL))
    {
        return -1;
    }

    if (pattern[0].type == RE_BEGIN)
    {
        return matchpattern(&pattern[1], text) ? 0 : -1;
    }

    do
    {
        idx++;
        if (matchpattern(pattern, text))
        {
            return (text[0] == '\0') ? -1 : idx;
        }
    }
    while (*text++ != '\0');

    return -1;
}

int re_match(const char *pattern, const char *text)
{
    struct re_prog prog;

    return re_matchp(re_compile_prog(&prog, pattern), text);
}
