/*
 * Link-time stubs for the host SM1 assembler tool.
 *
 * Wine's asmshader sources log through the wine/debug.h stand-in (TRACE/ERR/...), which bottoms out
 * in three functions the d3dx port normally provides. The host tool never turns debug on, so these
 * are inert; wine_dbg_sprintf is only reached if something logs, and returns an empty string.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

int d3dx_port_debug_level(void)
{
    return 0;
}

void d3dx_port_debug_log(const char *level, const char *function, const char *format, ...)
{
    (void)level; (void)function; (void)format;
}

const char *wine_dbg_sprintf(const char *format, ...)
{
    static char buf[512];
    va_list args;
    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    return buf;
}