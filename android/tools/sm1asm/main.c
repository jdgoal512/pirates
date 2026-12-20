/*
 * Host tool: precompile the Firaxis SM1 assembly shaders (.vsh/.psh) to D3D bytecode.
 *
 * Usage: sm1asm <shader_dir> <out_dir>
 *   shader_dir  directory holding the .vsh/.psh sources (the game's Assets/Shaders/FX/DX9)
 *   out_dir     receives one <name>.bc per assembled shader, plus sm1_bytecode.c / sm1_bytecode.h
 *
 * Each file is preprocessed (pp.c: #define/#include/#ifdef) and assembled with Wine's own asm
 * assembler (SlAssembleShader + shader_write_bytecode) — the same code the native Linux/macOS d3dx
 * uses — so the bytecode is exactly what those ports feed their SM1 translator. Files that are only
 * ever #include-d (the VSTerrain_Base_* partials) fail to stand alone; they are reported and skipped.
 */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <limits.h>

#include "pp.h"
#include "d3dcompiler_private.h"

/* Wine's winbase.h turns strncpy into an "error" macro; this tool is host-side and uses plain strncpy. */
#undef strncpy

struct file_entry
{
    char name[128];
};

struct tab_entry
{
    char name[128];
    unsigned char *data;
    unsigned int size;
};

static int cmp_name(const void *a, const void *b)
{
    return strcmp(((const struct file_entry *)a)->name, ((const struct file_entry *)b)->name);
}

static int has_ext(const char *name, const char *ext)
{
    size_t nl = strlen(name), el = strlen(ext);
    return nl > el && strcmp(name + nl - el, ext) == 0;
}

/* Files that are only ever pulled in by #include (the VSTerrain_Base_* partials) cannot be
 * assembled standalone — COLOR_REG/ALPHA_REG are undefined outside an includer — and the game never
 * requests them by name. Collect those targets so the batch skips them. */
#define MAX_INCLUDE_TARGETS 64
static char g_include_targets[MAX_INCLUDE_TARGETS][128];
static int g_num_include_targets = 0;

static void collect_includes(const char *path)
{
    FILE *f = fopen(path, "rb");
    char line[4096];
    if (!f)
        return;
    while (fgets(line, sizeof(line), f))
    {
        char *p = strstr(line, "#include");
        char *q;
        if (!p)
            continue;
        q = p + 8;
        while (*q == ' ' || *q == '\t')
            ++q;
        if (*q == '"' || *q == '<')
        {
            char quote = *q == '"' ? '"' : '>';
            char target[128];
            size_t n = 0;
            ++q;
            while (*q && *q != quote && n < sizeof(target) - 1)
                target[n++] = *q++;
            target[n] = '\0';
            if (g_num_include_targets < MAX_INCLUDE_TARGETS)
            {
                strncpy(g_include_targets[g_num_include_targets], target,
                        sizeof(g_include_targets[0]) - 1);
                g_include_targets[g_num_include_targets][sizeof(g_include_targets[0]) - 1] = '\0';
                g_num_include_targets++;
            }
        }
    }
    fclose(f);
}

static int is_include_target(const char *name)
{
    int i;
    for (i = 0; i < g_num_include_targets; ++i)
        if (strcmp(g_include_targets[i], name) == 0)
            return 1;
    return 0;
}

/* VSTerrain_1BP1_11.vsh -> bc_VSTerrain_1BP1_11_vsh */
static void c_ident(const char *name, char *out, size_t outsz)
{
    size_t i, n = 0;
    out[n++] = 'b';
    out[n++] = 'c';
    out[n++] = '_';
    for (i = 0; name[i] && n < outsz - 1; ++i)
    {
        char c = name[i];
        out[n++] = (isalnum((unsigned char)c) || c == '_') ? c : '_';
    }
    out[n] = '\0';
}

int main(int argc, char **argv)
{
    const char *shader_dir, *out_dir;
    struct file_entry files[512];
    int nfiles = 0, i;
    struct tab_entry table[512];
    int ntable = 0;
    int ok = 0, fail = 0;
    DIR *d;
    struct dirent *de;

    if (argc != 3)
    {
        fprintf(stderr, "usage: %s <shader_dir> <out_dir>\n", argv[0]);
        return 2;
    }
    shader_dir = argv[1];
    out_dir = argv[2];

    setvbuf(stdout, NULL, _IONBF, 0);
    mkdir(out_dir, 0755);

    d = opendir(shader_dir);
    if (!d)
    {
        fprintf(stderr, "cannot open shader dir %s\n", shader_dir);
        return 2;
    }
    while ((de = readdir(d)) != NULL)
    {
        if (nfiles >= (int)(sizeof(files) / sizeof(files[0])))
            break;
        if (has_ext(de->d_name, ".vsh") || has_ext(de->d_name, ".psh"))
        {
            strncpy(files[nfiles].name, de->d_name, sizeof(files[nfiles].name) - 1);
            files[nfiles].name[sizeof(files[nfiles].name) - 1] = '\0';
            nfiles++;
        }
    }
    closedir(d);
    qsort(files, nfiles, sizeof(files[0]), cmp_name);

    /* Pre-pass: find include-only partials so we skip them below. */
    for (i = 0; i < nfiles; ++i)
    {
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", shader_dir, files[i].name);
        collect_includes(path);
    }

    printf("== %d shader source files ==\n", nfiles);

    for (i = 0; i < nfiles; ++i)
    {
        char path[PATH_MAX];
        char bcpath[PATH_MAX];
        char *pp_text = NULL;
        size_t pp_size = 0;
        FILE *mem;
        struct pp_ctx ctx;
        char *messages = NULL;
        struct bwriter_shader *sh;
        uint32_t *code = NULL;
        uint32_t size = 0;
        HRESULT hr;
        FILE *bc;

        if (is_include_target(files[i].name))
        {
            printf("skip %-32s (include-only partial)\n", files[i].name);
            continue;
        }

        snprintf(path, sizeof(path), "%s/%s", shader_dir, files[i].name);
        fprintf(stderr, "proc %s\n", files[i].name);

        mem = open_memstream(&pp_text, &pp_size);
        if (!mem)
        {
            fprintf(stderr, "open_memstream failed\n");
            return 2;
        }
        pp_ctx_init(&ctx);
        if (pp_preprocess_file(&ctx, path, mem) != 0)
        {
            fclose(mem);
            fprintf(stderr, "FAIL %-32s (preprocess)\n", files[i].name);
            fail++;
            free(pp_text);
            continue;
        }
        fclose(mem);

        messages = NULL;
        sh = SlAssembleShader(pp_text, &messages);
        if (!sh)
        {
            fclose(mem);
            fprintf(stderr, "FAIL %-32s (assemble): %s\n", files[i].name,
                    messages ? messages : "no detail");
            if (messages)
                free(messages);
            free(pp_text);
            fail++;
            continue;
        }

        hr = shader_write_bytecode(sh, &code, &size);
        SlDeleteShader(sh);
        free(pp_text);

        if (FAILED(hr) || !code || size == 0)
        {
            fprintf(stderr, "FAIL %-32s (bytecode): hr=0x%08x\n", files[i].name, (unsigned)hr);
            if (code)
                free(code);
            if (messages)
                free(messages);
            fail++;
            continue;
        }

        snprintf(bcpath, sizeof(bcpath), "%s/%s.bc", out_dir, files[i].name);
        bc = fopen(bcpath, "wb");
        if (!bc)
        {
            fprintf(stderr, "cannot write %s\n", bcpath);
            free(code);
            if (messages)
                free(messages);
            fail++;
            continue;
        }
        fwrite(code, 1, size, bc);
        fclose(bc);

        if (ntable < (int)(sizeof(table) / sizeof(table[0])))
        {
            strncpy(table[ntable].name, files[i].name, sizeof(table[ntable].name) - 1);
            table[ntable].name[sizeof(table[ntable].name) - 1] = '\0';
            table[ntable].data = (unsigned char *)code;
            table[ntable].size = size;
            ntable++;
        }
        ok++;
        printf("ok   %-32s %6u bytes%s%s\n", files[i].name, size,
               messages ? "  [warn]" : "", "");
        if (messages)
        {
            fprintf(stderr, "  warn %s: %s\n", files[i].name, messages);
            free(messages);
        }
    }

    /* Generate the C table. */
    {
        char cpath[PATH_MAX], hpath[PATH_MAX];
        FILE *cf;
        snprintf(cpath, sizeof(cpath), "%s/sm1_bytecode.c", out_dir);
        snprintf(hpath, sizeof(hpath), "%s/sm1_bytecode.h", out_dir);
        cf = fopen(cpath, "wb");
        if (!cf)
        {
            fprintf(stderr, "cannot write %s\n", cpath);
            return 2;
        }
        fprintf(cf, "/* Generated by android/tools/sm1asm — do not edit. Regenerate with its build.sh.\n");
        fprintf(cf, " * SM1 assembly shader bytecode (Wine d3dcompiler_43 assembler), keyed by file name.\n");
        fprintf(cf, " * Source: Assets/Shaders/FX/DX9. Feeding D3DXAssembleShaderFromFileA on Android. */\n");
        fprintf(cf, "#include \"sm1_bytecode.h\"\n\n");
        for (i = 0; i < ntable; ++i)
        {
            char ident[160];
            unsigned int j;
            c_ident(table[i].name, ident, sizeof(ident));
            fprintf(cf, "static const unsigned char %s[] = {\n", ident);
            for (j = 0; j < table[i].size; ++j)
            {
                fprintf(cf, "0x%02x,", table[i].data[j]);
                if ((j & 15) == 15)
                    fprintf(cf, "\n");
                else if (j + 1 < table[i].size)
                    fprintf(cf, " ");
            }
            if (table[i].size % 16)
                fprintf(cf, "\n");
            fprintf(cf, "};\n\n");
        }
        fprintf(cf, "const struct sm1_shader_entry sm1_shader_table[] = {\n");
        for (i = 0; i < ntable; ++i)
        {
            char ident[160];
            c_ident(table[i].name, ident, sizeof(ident));
            fprintf(cf, "    { \"%s\", %s, sizeof(%s) },\n", table[i].name, ident, ident);
        }
        fprintf(cf, "};\n\nconst int sm1_shader_table_count = %d;\n", ntable);
        fclose(cf);

        FILE *hf = fopen(hpath, "wb");
        if (hf)
        {
            fprintf(hf, "/* Generated by android/tools/sm1asm — do not edit. */\n");
            fprintf(hf, "#ifndef SM1_BYTECODE_H\n#define SM1_BYTECODE_H\n\n");
            fprintf(hf, "struct sm1_shader_entry\n{\n");
            fprintf(hf, "    const char *name;\n");
            fprintf(hf, "    const unsigned char *data;\n");
            fprintf(hf, "    unsigned int size;\n");
            fprintf(hf, "};\n\n");
            fprintf(hf, "extern const struct sm1_shader_entry sm1_shader_table[];\n");
            fprintf(hf, "extern const int sm1_shader_table_count;\n\n");
            fprintf(hf, "#endif\n");
            fclose(hf);
        }
    }

    for (i = 0; i < ntable; ++i)
        free(table[i].data);

    printf("\n== assembled %d, failed %d ==\n", ok, fail);
    return fail && !ok ? 1 : 0;
}