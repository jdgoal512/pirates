/*
 * Mini preprocessor for the Firaxis SM1 assembly shader subset. See pp.h.
 */
#include "pp.h"

#include <ctype.h>
#include <libgen.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

void pp_ctx_init(struct pp_ctx *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->active = 1;
}

static int macro_find(struct pp_ctx *ctx, const char *name)
{
    int i;
    for (i = 0; i < ctx->num_macros; ++i)
        if (strcmp(ctx->macros[i].name, name) == 0)
            return i;
    return -1;
}

static void macro_set(struct pp_ctx *ctx, const char *name, const char *value)
{
    int i = macro_find(ctx, name);
    if (i < 0)
    {
        if (ctx->num_macros >= PP_MAX_MACROS)
            return;
        i = ctx->num_macros++;
    }
    strncpy(ctx->macros[i].name, name, sizeof(ctx->macros[i].name) - 1);
    ctx->macros[i].name[sizeof(ctx->macros[i].name) - 1] = '\0';
    strncpy(ctx->macros[i].value, value, sizeof(ctx->macros[i].value) - 1);
    ctx->macros[i].value[sizeof(ctx->macros[i].value) - 1] = '\0';
}

/* Emit `line` with whole-word macro expansion; a trailing // comment is copied through verbatim. */
static void emit_expanded(struct pp_ctx *ctx, FILE *out, const char *line)
{
    const char *comment = strstr(line, "//");
    size_t code_len = comment ? (size_t)(comment - line) : strlen(line);
    size_t i = 0;

    if (!ctx->active)
        return;

    while (i < code_len)
    {
        if (isalpha((unsigned char)line[i]) || line[i] == '_')
        {
            size_t start = i;
            char name[64];
            size_t len;
            int idx;
            while (i < code_len && (isalnum((unsigned char)line[i]) || line[i] == '_'))
                ++i;
            len = i - start;
            if (len >= sizeof(name))
                len = sizeof(name) - 1;
            memcpy(name, line + start, len);
            name[len] = '\0';
            idx = macro_find(ctx, name);
            if (idx >= 0)
                fputs(ctx->macros[idx].value, out);
            else
                fwrite(line + start, 1, len, out);
        }
        else
        {
            fputc(line[i], out);
            ++i;
        }
    }
    if (comment)
        fputs(comment, out);
    fputc('\n', out);
}

/* Strip a // comment from a #define's value text, then trim. */
static void define_value(const char *rest, char *out, size_t outsz)
{
    const char *comment = strstr(rest, "//");
    size_t len = comment ? (size_t)(comment - rest) : strlen(rest);
    size_t start = 0, end;

    while (start < len && isspace((unsigned char)rest[start]))
        ++start;
    end = len;
    while (end > start && isspace((unsigned char)rest[end - 1]))
        --end;

    len = end - start;
    if (len >= outsz)
        len = outsz - 1;
    memcpy(out, rest + start, len);
    out[len] = '\0';
}

int pp_preprocess_file(struct pp_ctx *ctx, const char *path, FILE *out)
{
    FILE *f;
    char line[4096];
    char dir[PATH_MAX];
    char *slash;

    if (ctx->depth >= PP_MAX_DEPTH)
    {
        fprintf(stderr, "pp: #include nesting too deep at %s\n", path);
        return -1;
    }

    f = fopen(path, "rb");
    if (!f)
    {
        fprintf(stderr, "pp: cannot open %s\n", path);
        return -1;
    }

    /* Directory of this file, for resolving its #include directives. */
    strncpy(dir, path, sizeof(dir) - 1);
    dir[sizeof(dir) - 1] = '\0';
    slash = strrchr(dir, '/');
    if (slash)
        *(slash + 1) = '\0';
    else
        dir[0] = '\0';

    ctx->depth++;
    while (fgets(line, sizeof(line), f))
    {
        char *p = line;
        char directive[64];
        char arg[PATH_MAX + 64];

        /* Strip trailing newline/CR. */
        p[strcspn(p, "\r\n")] = '\0';

        /* Skip leading whitespace. */
        while (*p == ' ' || *p == '\t')
            ++p;

        if (*p != '#')
        {
            emit_expanded(ctx, out, p);
            continue;
        }
        ++p;
        while (*p == ' ' || *p == '\t')
            ++p;

        /* Read the directive name. */
        {
            size_t n = 0;
            while (isalpha((unsigned char)*p) && n < sizeof(directive) - 1)
                directive[n++] = *p++;
            directive[n] = '\0';
        }
        while (*p == ' ' || *p == '\t')
            ++p;
        strncpy(arg, p, sizeof(arg) - 1);
        arg[sizeof(arg) - 1] = '\0';

        if (strcmp(directive, "define") == 0)
        {
            char name[64];
            char value[192];
            size_t n = 0;
            while ((isalnum((unsigned char)*p) || *p == '_') && n < sizeof(name) - 1)
                name[n++] = *p++;
            name[n] = '\0';
            define_value(p, value, sizeof(value));
            macro_set(ctx, name, value);
        }
        else if (strcmp(directive, "ifdef") == 0)
        {
            char name[64];
            size_t n = 0;
            while ((isalnum((unsigned char)*p) || *p == '_') && n < sizeof(name) - 1)
                name[n++] = *p++;
            name[n] = '\0';
            if (ctx->c_depth < PP_MAX_COND)
            {
                ctx->c_encl[ctx->c_depth] = ctx->active;
                ctx->c_taken[ctx->c_depth] = 0;
                ctx->c_depth++;
            }
            {
                int encl = (ctx->c_depth > 0) ? ctx->c_encl[ctx->c_depth - 1] : 1;
                int cond = macro_find(ctx, name) >= 0;
                if (ctx->c_depth > 0)
                    ctx->c_taken[ctx->c_depth - 1] = cond;
                ctx->active = encl && cond;
            }
        }
        else if (strcmp(directive, "ifndef") == 0)
        {
            char name[64];
            size_t n = 0;
            while ((isalnum((unsigned char)*p) || *p == '_') && n < sizeof(name) - 1)
                name[n++] = *p++;
            name[n] = '\0';
            if (ctx->c_depth < PP_MAX_COND)
            {
                ctx->c_encl[ctx->c_depth] = ctx->active;
                ctx->c_taken[ctx->c_depth] = 0;
                ctx->c_depth++;
            }
            {
                int encl = (ctx->c_depth > 0) ? ctx->c_encl[ctx->c_depth - 1] : 1;
                int cond = macro_find(ctx, name) < 0;
                if (ctx->c_depth > 0)
                    ctx->c_taken[ctx->c_depth - 1] = cond;
                ctx->active = encl && cond;
            }
        }
        else if (strcmp(directive, "else") == 0)
        {
            if (ctx->c_depth > 0)
            {
                int encl = ctx->c_encl[ctx->c_depth - 1];
                if (!ctx->c_taken[ctx->c_depth - 1])
                {
                    ctx->active = encl;
                    ctx->c_taken[ctx->c_depth - 1] = 1;
                }
                else
                    ctx->active = 0;
            }
        }
        else if (strcmp(directive, "endif") == 0)
        {
            if (ctx->c_depth > 0)
            {
                ctx->c_depth--;
                ctx->active = (ctx->c_depth > 0)
                    ? (ctx->c_encl[ctx->c_depth - 1] && ctx->c_taken[ctx->c_depth - 1])
                    : 1;
            }
        }
        else if (strcmp(directive, "include") == 0)
        {
            /* #include "file" — resolved against this file's directory. */
            char inc[PATH_MAX];
            char *q = arg;
            while (*q == ' ' || *q == '\t')
                ++q;
            if (*q == '"' || *q == '<')
            {
                char quote = *q == '"' ? '"' : '>';
                size_t n = 0;
                ++q;
                while (*q && *q != quote && n < sizeof(inc) - 1)
                    inc[n++] = *q++;
                inc[n] = '\0';
            }
            else
            {
                fprintf(stderr, "pp: malformed #include in %s\n", path);
                fclose(f);
                return -1;
            }
            {
                char full[PATH_MAX];
                if (dir[0])
                    snprintf(full, sizeof(full), "%s%s", dir, inc);
                else
                    snprintf(full, sizeof(full), "%s", inc);
                if (pp_preprocess_file(ctx, full, out) != 0)
                {
                    fclose(f);
                    return -1;
                }
            }
        }
        else if (strcmp(directive, "undef") == 0)
        {
            char name[64];
            size_t n = 0;
            while ((isalnum((unsigned char)*p) || *p == '_') && n < sizeof(name) - 1)
                name[n++] = *p++;
            name[n] = '\0';
            {
                int idx = macro_find(ctx, name);
                if (idx >= 0)
                {
                    memmove(&ctx->macros[idx], &ctx->macros[idx + 1],
                            (ctx->num_macros - idx - 1) * sizeof(ctx->macros[0]));
                    ctx->num_macros--;
                }
            }
        }
        /* Unknown directives (and pragma/line/etc.) are ignored, like a pass-through. */
    }

    ctx->depth--;
    fclose(f);
    return 0;
}