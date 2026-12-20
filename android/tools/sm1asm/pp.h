/*
 * Mini preprocessor for the Firaxis SM1 assembly shader subset.
 *
 * The .vsh/.psh shaders use exactly four directives (verified across all 55 files):
 *   #define NAME [value]   object-like macros; value may be empty (#define TEXTURE_1)
 *   #include "file"        textual inclusion, resolved against the including file's directory
 *   #ifdef NAME            nestable conditional compilation
 *   #endif
 * On device these are expanded by vkd3d's preprocessor inside D3DAssemble; this reproduces that for
 * the host precompile tool so the flat asm can be fed straight to Wine's SlAssembleShader.
 *
 * Macro expansion is whole-word and skips // comments; C-style block comments do not occur here.
 */
#ifndef PP_H
#define PP_H

#include <stddef.h>
#include <stdio.h>

#define PP_MAX_MACROS 512
#define PP_MAX_COND   64
#define PP_MAX_DEPTH  16

struct pp_macro
{
    char name[64];
    char value[192];
};

struct pp_ctx
{
    struct pp_macro macros[PP_MAX_MACROS];
    int num_macros;

    /* Conditional stack: enclosing active state + whether a branch has been taken, per open level. */
    int c_encl[PP_MAX_COND];
    int c_taken[PP_MAX_COND];
    int c_depth;
    int active;   /* is the current line emitted? */

    int depth;    /* #include nesting */
};

void pp_ctx_init(struct pp_ctx *ctx);

/* Preprocess `path` into `out`. Returns 0 on success, -1 on error (missing include, etc.). */
int pp_preprocess_file(struct pp_ctx *ctx, const char *path, FILE *out);

#endif