// Host validation of the SM1.x translator's GLSL ES 3.00 dialect (macos/d3d9metal/sm1_translate.cpp),
// the spelling android/d3d9gles compiles on the phone. No device and no GPU are involved: the shader
// byte code comes from Wine's assembler (linux/d3dx/wine/d3dcompiler_43, the same sources the native
// d3dx library builds), and the generated source is checked with glslangValidator.
//
//   sm1glslcheck [game folder]
//
// Env: GLSLANG_VALIDATOR  the validator (default: glslangValidator on PATH)
//      SM1GLSLCHECK_CPP   the C preprocessor for the shaders' # directives (default: "g++ -E -P")
//
//  1. every opcode and modifier: the snippets of macos/tests/sm1check.cpp, which checks the same
//     snippets against MSL and Metal -- assembled, translated with Sm1Dialect::GlslEs300 and
//     validated;
//  2. reflection and the rejected cases: constCount (256 with a0-relative reads, else the highest
//     constant read + 1), the entry point and the version line, ssaa with the GLSL dialect, versions
//     above 1.x;
//  3. with a game folder (read only, nothing of it is copied or written anywhere): every
//     Assets/Shaders/FX/DX9/*.vsh|*.psh -- the terrain shaders' #define/#include through the C
//     preprocessor, as the device's D3DAssemble does through vkd3d-shader -- and the inline "asm"
//     blocks of Assets/Shaders/FX/**/*.fx. The effects' HLSL vertex entries need vkd3d-shader, which
//     this test does not link: they are counted, not checked.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "sm1_translate.h"

namespace fs = std::filesystem;

#undef printf

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) \
    do { \
        ++g_checks; \
        if (!(cond)) { \
            ++g_failures; \
            std::printf("  FAIL: "); \
            std::printf(__VA_ARGS__); \
            std::printf("\n"); \
        } \
    } while (0)

// Wine's assembler core (linux/d3dx/wine/d3dcompiler_43), declared here instead of through
// d3dcompiler_private.h so that this test needs no Windows headers. The signatures are the ones
// there (struct bwriter_shader is opaque; HRESULT is int on this platform's headers, winnt.h's
// LP64 branch; the messages buffer is malloc'd). SlAssembleShader is the lexer's own front
// (asmshader.l): it scans the text and parses it. C linkage, as the C sources define them.
struct bwriter_shader;
extern "C" {
struct bwriter_shader *SlAssembleShader(const char *text, char **messages);
int shader_write_bytecode(const struct bwriter_shader *shader, uint32_t **result, uint32_t *size);
void SlDeleteShader(struct bwriter_shader *shader);
}

// ---- helpers ----------------------------------------------------------------------------------------------------

static std::string Lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static bool ReadFile(const fs::path& p, std::string* out) {
    FILE* fp = fopen(p.c_str(), "rb");
    if (!fp) return false;
    out->clear();
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, fp)) > 0) out->append(buf, n);
    fclose(fp);
    return true;
}

static bool WriteFile(const fs::path& p, const std::string& text) {
    FILE* fp = fopen(p.c_str(), "wb");
    if (!fp) return false;
    fwrite(text.data(), 1, text.size(), fp);
    fclose(fp);
    return true;
}

// Runs cmd, capturing its standard output (and error); returns false when it exits nonzero.
static bool Capture(const std::string& cmd, std::string* out) {
    out->clear();
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) {
        *out = "popen failed: " + cmd;
        return false;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, p)) > 0) out->append(buf, n);
    int rc = pclose(p);
    if (rc != 0) {
        if (out->empty()) *out = "exit " + std::to_string(rc) + ": " + cmd;
        return false;
    }
    return true;
}

// Single-quotes a path for the shell (the game folder has spaces and an apostrophe in it).
static std::string Quote(const std::string& s) {
    std::string q = "'";
    for (char c : s) {
        if (c == '\'') q += "'\\''";
        else q += c;
    }
    return q + "'";
}

static std::string Sanitize(const std::string& name) {
    std::string s;
    for (char c : name) s += (isalnum((unsigned char)c) || c == '_' || c == '.' || c == '-') ? c : '_';
    return s;
}

static const fs::path& TempDir() {
    static fs::path dir = fs::temp_directory_path() / "sm1glslcheck";
    fs::create_directories(dir);
    return dir;
}

// ---- assembly ---------------------------------------------------------------------------------------------------

// Whether any line starts with a '#' directive (the terrain shaders' #define/#include/#ifdef).
static bool HasDirectives(const std::string& text) {
    size_t at = 0;
    while ((at = text.find('#', at)) != std::string::npos) {
        size_t line = text.rfind('\n', at);
        line = line == std::string::npos ? 0 : line + 1;
        bool blank = true;
        for (size_t i = line; i < at; ++i)
            if (!isspace((unsigned char)text[i])) { blank = false; break; }
        if (blank) return true;
        ++at;
    }
    return false;
}

// The # directives through the C preprocessor: -P drops the line markers, -x c++ keeps the asm text
// itself untouched (only the directives are acted on). The device's D3DAssemble does this with
// vkd3d-shader's preprocessor; here the host's C preprocessor stands in.
static bool Preprocess(const std::string& text, const fs::path& includeDir, std::string* out, std::string* error) {
    fs::path in = TempDir() / "preprocess.vsh";
    fs::path proc = TempDir() / "preprocess.i";
    if (!WriteFile(in, text)) {
        *error = "cannot write " + in.string();
        return false;
    }
    const char* cpp = getenv("SM1GLSLCHECK_CPP");
    std::string cmd = std::string(cpp && *cpp ? cpp : "g++ -E -P") + " -x c++ -I" + Quote(includeDir.string()) + " " +
                      Quote(in.string()) + " > " + Quote(proc.string()) + " 2>&1";
    std::string output;
    if (!Capture(cmd, &output) || !ReadFile(proc, out)) {
        *error = output.empty() ? "preprocessor produced nothing" : output;
        return false;
    }
    fs::remove(proc);
    return true;
}

// Copies a shader's tokens up to and including D3DSIO_END, comment blocks and all -- what the device
// hands Sm1Translate (macos/d3d9metal/resources.cpp's CopyTokens). Clears 'into' first: the test
// reuses one vector across shaders, and a stale prefix would be translated instead of this shader.
static void CopyTokens(const uint32_t* tokens, size_t count, std::vector<uint32_t>* into) {
    into->clear();
    into->push_back(tokens[0]);
    for (size_t i = 1; i < count; ++i) {
        uint32_t token = tokens[i];
        into->push_back(token);
        if (token == 0x0000ffffu) return;
        if ((token & 0xffffu) == 0xfffeu) {
            uint32_t words = (token >> 16) & 0x7fff;
            for (uint32_t w = 0; w < words && i + 1 < count; ++w) into->push_back(tokens[++i]);
        }
    }
}

static bool Assemble(const std::string& text, std::vector<uint32_t>* out, std::string* error) {
    char* messages = nullptr;
    struct bwriter_shader* shader = SlAssembleShader(text.c_str(), &messages);
    if (messages) {
        if (!shader) *error = messages;   // warnings on success are not failures
        free(messages);
    }
    if (!shader) {
        if (error->empty()) *error = "assemble failed";
        return false;
    }
    uint32_t* code = nullptr;
    uint32_t size = 0;
    int hr = shader_write_bytecode(shader, &code, &size);
    SlDeleteShader(shader);
    if (hr != 0 || !code || size < 4) {
        *error = "byte code: " + std::to_string(hr);
        if (code) free(code);
        return false;
    }
    CopyTokens(code, size / 4, out);
    free(code);
    return true;
}

// ---- validation -----------------------------------------------------------------------------------------------

// Writes the generated source and runs glslangValidator over it. The stage follows the extension
// (.vert / .frag); ESSL 3.00 is declared by the source's own "#version 300 es" line. Files that pass
// are removed; what fails stays in the temp folder for inspection.
static bool Validate(const std::string& name, const std::string& source, bool pixel, std::string* error) {
    fs::path file = TempDir() / (Sanitize(name) + (pixel ? ".frag" : ".vert"));
    if (!WriteFile(file, source)) {
        *error = "cannot write " + file.string();
        return false;
    }
    const char* validator = getenv("GLSLANG_VALIDATOR");
    std::string cmd = std::string(validator && *validator ? validator : "glslangValidator") + " " + Quote(file.string()) + " 2>&1";
    std::string output;
    bool ok = Capture(cmd, &output);
    if (!ok) {
        *error = output + "\n  (source kept at " + file.string() + ")";
        return false;
    }
    fs::remove(file);
    return true;
}

// Writes a generated vertex stage and pixel stage and links them into one program, the way the device
// does (one gl program per vs/ps pair): the stages' interfaces match by name, and the per-stage uniform
// names (cVs/cPs, exVs/exPs) must not collide. Files that pass are removed; failures stay for inspection.
static bool LinkPair(const std::string& name, const std::string& vsSource, const std::string& psSource,
                     std::string* error) {
    fs::path vsFile = TempDir() / (Sanitize(name) + ".vert");
    fs::path psFile = TempDir() / (Sanitize(name) + ".frag");
    if (!WriteFile(vsFile, vsSource) || !WriteFile(psFile, psSource)) {
        *error = "cannot write the pair's sources";
        return false;
    }
    const char* validator = getenv("GLSLANG_VALIDATOR");
    std::string cmd = std::string(validator && *validator ? validator : "glslangValidator") + " -l " +
                      Quote(vsFile.string()) + " " + Quote(psFile.string()) + " 2>&1";
    std::string output;
    bool ok = Capture(cmd, &output);
    if (!ok) {
        *error = output + "\n  (sources kept at " + vsFile.string() + " and " + psFile.string() + ")";
        return false;
    }
    fs::remove(vsFile);
    fs::remove(psFile);
    return true;
}

// The invariants every generated source has, whatever the shader: the version line, the entry point,
// the c[] array sized to Sm1Result::constCount.
static void CheckSource(const std::string& name, const Sm1Result& r) {
    CHECK(r.entry == "main", "%s: entry is '%s'", name.c_str(), r.entry.c_str());
    CHECK(r.msl.compare(0, 16, "#version 300 es\n") == 0, "%s: the source does not start with the version line", name.c_str());
    // The constant arrays carry per-stage names (cVs/cPs): one program links both stages, and a shared
    // name at two sizes is a link error. The body's c[...] reads are aliased by "#define c <name>".
    std::string decl = "uniform vec4 c" + std::string(r.stage == Sm1Stage::Vertex ? "Vs" : "Ps") + "[" +
                       std::to_string(r.constCount) + "];";
    CHECK(r.msl.find(decl) != std::string::npos, "%s: no '%s' in the source", name.c_str(), decl.c_str());
    CHECK(r.constCount >= 1 && r.constCount <= 256, "%s: constCount %u", name.c_str(), r.constCount);
    if (r.stage == Sm1Stage::Vertex) {
        // GL window space is Y-up with clip z in [-w, w], and the targets are stored top-first with
        // Direct3D's clip z in [0, w]: the vertex stage writes gl_Position with clip Y inverted and clip z
        // remapped (the half-pixel shift stays in Direct3D's orientation, before it; sm1o_pos keeps the
        // Direct3D values for the pixel stage's fog reads).
        CHECK(r.msl.find("gl_Position = vec4(sm1o_pos.x, -sm1o_pos.y, sm1o_pos.z * 2.0 - sm1o_pos.w, "
                         "sm1o_pos.w);") != std::string::npos,
              "%s: the vertex source does not write gl_Position with the Y inversion and the z remap", name.c_str());
    }
    if (r.stage == Sm1Stage::Pixel) {
        for (uint32_t n = 0; n < kSm1MaxStages; ++n) {
            if (!(r.samplerMask & (1u << n))) continue;
            std::string sampler = "uniform sampler2D tex" + std::to_string(n) + ";";
            CHECK(r.msl.find(sampler) != std::string::npos, "%s: no '%s' in the source", name.c_str(), sampler.c_str());
        }
    }
}

static bool TranslateAndValidate(const std::string& name, const std::vector<uint32_t>& tokens, std::string* error,
                                 std::string* generated = nullptr) {
    Sm1Options options;
    options.dialect = Sm1Dialect::GlslEs300;
    Sm1Result r;
    if (!Sm1Translate(tokens.data(), tokens.size(), options, &r, error)) return false;
    CheckSource(name, r);
    if (generated) *generated = r.msl;
    return Validate(name, r.msl, r.stage == Sm1Stage::Pixel, error);
}

// ---- 1. snippets (the same ones macos/tests/sm1check.cpp checks against MSL and Metal) --------------------------

struct Snippet {
    const char* name;
    const char* source;
};

static const Snippet kVsSnippets[] = {
    {"vs mov/add/sub/mul/mad", "vs_1_1\ndcl_position v0\ndcl_texcoord0 v1\nmov r0, v0\nadd r1, r0, v1\nmul r2, r1, c4\nmad r3, r2, c5, r1\nsub r4, r3, c6\nmov oPos, r4\n"},
    {"vs dp3 dp4 min max", "vs_1_1\ndcl_position v0\ndp3 r0.x, v0, c0\ndp4 r0.y, v0, c1\nmin r1, r0, c2\nmax r1.xy, r1, c3\nmov oPos, r1\n"},
    {"vs slt sge frc", "vs_1_1\ndcl_position v0\nslt r0, v0, c0\nsge r1, v0, c1\nfrc r2, v0\nadd r0, r0, r1\nadd oPos, r0, r2\n"},
    {"vs rcp rsq", "vs_1_1\ndcl_position v0\nrcp r0, v0.w\nrsq r1, v0.x\nmul oPos, r0, r1\n"},
    {"vs exp log expp logp", "vs_1_1\ndcl_position v0\nexp r0, v0.x\nlog r1, v0.y\nexpp r2, v0.z\nlogp r3, v0.w\nadd r0, r0, r1\nadd r2, r2, r3\nadd oPos, r0, r2\n"},
    {"vs lit dst", "vs_1_1\ndcl_position v0\nlit r0, v0\ndst r1, v0, c0\nadd oPos, r0, r1\n"},
    {"vs matrices", "vs_1_1\ndcl_position v0\nm4x4 r0, v0, c0\nm3x3 r1.xyz, v0, c4\nm3x4 r2, v0, c8\nm3x3 r3.xyz, v0, c12\nm3x2 r4.xy, v0, c16\nadd r0, r0, r1\nadd r0, r0, r2\nadd r0, r0, r3\nadd oPos, r0, r4\n"},
    {"vs outputs", "vs_1_1\ndcl_position v0\ndcl_color v1\ndcl_texcoord0 v2\nmov oPos, v0\nmov oD0, v1\nmov oD1, v1.wzyx\nmov oT0, v2\nmov oT1.xy, v2\nmov oT2, c0\nmov oT3, c1\nmov oT4, c2\nmov oT5, c3\nmov oT6, c4\nmov oT7, c5\nmov oFog, c6.x\nmov oPts, c6.y\n"},
    {"vs relative", "vs_1_1\ndcl_position v0\ndcl_color v1\nmov a0.x, v1.x\nmov r0, c[a0.x + 10]\nmov r1, c[a0.x]\nadd oPos, r0, r1\n"},
    {"vs def source modifiers", "vs_1_1\ndef c10, 0.5, -1, 2, 1000000.0\ndcl_position v0\nmov r0, -c10\nmov r1, c10.wzyx\nadd oPos, r0, r1\nadd oD0, -v0, c10\n"},
    {"vs nop and masks", "vs_1_1\ndcl_position v0\nnop\nmov r0, v0\nmov r0.yw, c0\nmov oPos.xyz, r0\nmov oPos.w, c1.x\n"},
    {"vs no dcl", "vs_1_1\nmov oPos, v0\nmov oD0, v3\n"},
};

static const Snippet kPsSnippets[] = {
    {"ps mov add sub mul mad", "ps_1_1\nmov r0, v0\nadd r1, r0, v1\nsub r1, r1, c0\nmul r1, r1, c1\nmad r0, r1, v0, c2\n"},
    {"ps dest shifts", "ps_1_1\nmul_x2 r0, v0, v1\nmul_x4 r1, v0, v1\nmul_d2 r0.rgb, r0, r1\nadd_x2 r1, r0, v0\nmov r0, r1\n"},
    {"ps sat", "ps_1_1\nadd_sat r0, v0, v1\nmul_sat r1, r0, c0\nmov_sat r0, r1\n"},
    {"ps source modifiers", "ps_1_1\nmov r0, v0_bias\nmov r1, -v0_bias\nadd r0, r0, v1_bx2\nadd r1, r1, -v1_bx2\nmul r0, r0, 1-v0\nmul r1, r1, v1_x2\nadd r0, r0, r1\n"},
    {"ps lrp cnd", "ps_1_1\nmov r0, v0\nlrp r1, v0, v1, c0\ncnd r0.rgb, r0.a, r1, c1\n+mov r0.a, c0.a\n"},
    {"ps cnd alpha only", "ps_1_1\nmov r0, v0\ncnd r0.a, r0.a, v1, c0\n"},
    {"ps dp3 dp4", "ps_1_1\ndp3 r0.rgb, v0_bx2, v1_bx2\ndp3_sat r1, v0, c0\nmad r0, r0, r1, c1\n"},
    {"ps co-issue", "ps_1_1\nmov r0.rgb, v0\n+mov r0.a, c0.a\nmul r1.rgb, c0, v1\n+add r1.a, r0.a, c0.a\nadd r0, r0, r1\n"},
    {"ps tex", "ps_1_1\ntex t0\ntex t1\nmul r0, t0, t1\n"},
    {"ps texcoord", "ps_1_1\ntexcoord t0\nmov r0, t0\n"},
    {"ps texkill", "ps_1_1\ntexkill t0\ntex t1\nmul r0, t1, v0\n"},
    {"ps texbem", "ps_1_1\ntex t0\ntexbem t1, t0\ntex t2\nadd r0, t1, t2\nmul r0.rgb, r0, v0\n+mov r0.a, v1.a\n"},
    {"ps texbeml", "ps_1_1\ntex t0\ntexbeml t1, t0\nmov r0, t1\n"},
    {"ps texture register arithmetic", "ps_1_1\ntex t0\ntex t1\ntex t2\ntex t3\nadd t0, t0, t1\nmul t2, t2, t3\nmad r0, t0, t2, c1\n"},
    {"ps def", "ps_1_1\ndef c0, 2.0, -2.0, 0.25, 0.75\ntex t0\nmul r0, t0, c0\nadd r0, r0, c1\n"},
};

static void TestSnippets(const char* label, const Snippet* snippets, size_t count) {
    std::printf("== 1. snippets: %s (%zu)\n", label, count);
    int ok = 0;
    for (size_t i = 0; i < count; ++i) {
        std::vector<uint32_t> tokens;
        std::string error;
        bool assembled = Assemble(snippets[i].source, &tokens, &error);
        CHECK(assembled, "%s: %s", snippets[i].name, error.c_str());
        if (!assembled) continue;
        bool good = TranslateAndValidate(snippets[i].name, tokens, &error);
        CHECK(good, "%s: %s", snippets[i].name, error.c_str());
        if (good) ++ok;
    }
    std::printf("  %d of %zu translated and validated\n", ok, count);
}

// ---- 2. reflection and the rejected cases -----------------------------------------------------------------------

static void TestReflection() {
    std::printf("== 2. reflection and errors\n");
    std::vector<uint32_t> tokens;
    std::string error;
    Sm1Result r;

    // The reflection macos/tests/sm1check.cpp checks (the front end is shared), with the GLSL side's
    // own on top: the entry point, the version line and c[] sized to constCount.
    CHECK(Assemble("vs_1_1\ndcl_position v0\ndcl_normal v3\ndcl_color1 v7\ndef c9, 1,2,3,4\nmov r0, c9\nmov r1, c20\nmov r2, c21\nmov r3, c23\nmov oPos, v0\nmov oD0, v7\nmov oD1, v3\nmov oFog, c20.x\nmov oT2, r0\nmov oT5, r1\nadd oPts, r2, r3\n", &tokens, &error), "assemble: %s", error.c_str());
    Sm1Options glsl;
    glsl.dialect = Sm1Dialect::GlslEs300;
    CHECK(Sm1Translate(tokens.data(), tokens.size(), glsl, &r, &error), "translate: %s", error.c_str());
    CHECK(r.inputs.size() == 3 && r.inputs[0].reg == 0 && r.inputs[0].usage == 0 && r.inputs[1].reg == 3 &&
          r.inputs[1].usage == 3 && r.inputs[2].reg == 7 && r.inputs[2].usage == 10 && r.inputs[2].usageIndex == 1,
          "inputs");
    CHECK(r.constRanges.size() == 2 && r.constRanges[0].first == 20 && r.constRanges[0].count == 2 &&
          r.constRanges[1].first == 23 && r.constRanges[1].count == 1, "const ranges (%zu)", r.constRanges.size());
    CHECK(r.defs.size() == 1 && r.defs[0].reg == 9 && r.defs[0].value[2] == 3.0f, "defs");
    CHECK(r.writesFog && r.writesPts && r.writesD0 && r.writesD1 && r.texcoordOutMask == ((1u << 2) | (1u << 5)),
          "outputs");
    CheckSource("reflection vs", r);
    CHECK(r.constCount == 24, "constCount is %u, expected 24 (c23 read, the def'd c9 is a literal)", r.constCount);
    CHECK(Validate("reflection-vs", r.msl, false, &error), "validate: %s", error.c_str());

    // Relative addressing: cVs[] grows to the full 256 (the vertex stage's name for c) and the reads go
    // through sm1_rel, whose c argument the "#define c cVs" aliases.
    CHECK(Assemble("vs_1_1\ndcl_position v0\nmov a0.x, v0.x\nmov oPos, c[a0.x + 40]\n", &tokens, &error),
          "assemble: %s", error.c_str());
    CHECK(Sm1Translate(tokens.data(), tokens.size(), glsl, &r, &error), "translate: %s", error.c_str());
    CHECK(r.relativeConstants && r.constCount == kSm1VsConstCount, "relative: constCount %u", r.constCount);
    CHECK(r.msl.find("uniform vec4 cVs[256];") != std::string::npos && r.msl.find("#define c cVs") != std::string::npos &&
              r.msl.find("sm1_rel(c, a0 + 40)") != std::string::npos,
          "relative: no cVs[256] / #define c / sm1_rel in the source");
    CHECK(Validate("reflection-vs-relative", r.msl, false, &error), "validate: %s", error.c_str());

    // The pixel shader's reflection is the same as the MSL dialect's (the front end decides it).
    CHECK(Assemble("ps_1_1\ntex t0\ntexbem t1, t0\ntexkill t3\nmov r0, t1\n", &tokens, &error), "assemble: %s", error.c_str());
    CHECK(Sm1Translate(tokens.data(), tokens.size(), glsl, &r, &error), "translate: %s", error.c_str());
    CHECK(r.stage == Sm1Stage::Pixel && r.samplerMask == 3 && r.bumpMask == 2 && r.lumMask == 0 && r.usesTexkill &&
          r.coordMask == 0xB, "ps reflection: samplers %x bump %x coords %x", r.samplerMask, r.bumpMask, r.coordMask);
    CHECK(r.constCount == 1, "ps constCount %u, expected 1 (no constant read)", r.constCount);
    CHECK(Validate("reflection-ps", r.msl, true, &error), "validate: %s", error.c_str());

    // ps_1_x constants are read clamped to [-1, 1] (opt.clampPsConstants, as on the device).
    CHECK(Assemble("ps_1_1\ndef c0, 5.0, -5.0, 0.5, 0.5\nmov r0, c1\n", &tokens, &error), "assemble: %s", error.c_str());
    CHECK(Sm1Translate(tokens.data(), tokens.size(), glsl, &r, &error), "translate: %s", error.c_str());
    CHECK(r.msl.find("clamp(c[1], -1.0f, 1.0f)") != std::string::npos, "no clamped c[1] read in the source");

    // The same front end through the MSL dialect (the default): the GLSL work must not have changed
    // what the macOS path emits -- its text is the compiled cache's, and the translator's version
    // stays 5. There the stage-input variable is still 'in' (InVar()), and constCount stays 0: it
    // describes the GLSL source's c[] array, and MSL's constants are a fixed-size buffer.
    CHECK(Assemble("vs_1_1\ndcl_position v0\ndcl_color1 v7\nmov r0, c20\nmov oPos, v0\nmov oD0, v7\n", &tokens, &error),
          "assemble: %s", error.c_str());
    Sm1Options msl;
    CHECK(Sm1Translate(tokens.data(), tokens.size(), msl, &r, &error), "msl translate: %s", error.c_str());
    CHECK(r.stage == Sm1Stage::Vertex && r.constCount == 0 && r.msl.find("in.v0") != std::string::npos &&
              r.msl.find("sm1_in") == std::string::npos,
          "msl: the stage-input variable is not 'in' (stage %d, constCount %u)", int(r.stage), r.constCount);

    // errors: garbage, versions above 1.x, empty, and ssaa (the GLSL dialect has no per-sample variant).
    uint32_t bad[] = {0x12345678, 0xFFFF};
    CHECK(!Sm1Translate(bad, 2, glsl, &r, &error) && !error.empty(), "bad version token is rejected");
    uint32_t vs20[] = {0xFFFE0200, 0xFFFF};
    CHECK(!Sm1Translate(vs20, 2, glsl, &r, &error), "vs_2_0 is rejected: %s", error.c_str());
    CHECK(!Sm1Translate(nullptr, 0, glsl, &r, &error), "empty is rejected");
    CHECK(Assemble("ps_1_1\nmov r0, v0\n", &tokens, &error), "assemble: %s", error.c_str());
    Sm1Options ssaa = glsl;
    ssaa.ssaa = true;
    CHECK(!Sm1Translate(tokens.data(), tokens.size(), ssaa, &r, &error) && error.find("ssaa") != std::string::npos,
          "ssaa with the GLSL dialect is rejected: %s", error.c_str());

    // The device links one vertex stage with one pixel stage into a single program. The pair with the
    // widest spread of constant counts (an a0-relative vertex stage: cVs[256]; a pixel stage reading one
    // constant: cPs[1]) must link: the per-stage uniform names and the different ex struct types cannot
    // collide, and the sm1o_* interfaces match.
    {
        std::vector<uint32_t> vsTokens, psTokens;
        Sm1Result vsR, psR;
        CHECK(Assemble("vs_1_1\ndcl_position v0\ndcl_color v1\nmov a0.x, v1.x\nmov r0, c[a0.x + 10]\nmov oPos, r0\n",
                       &vsTokens, &error),
              "assemble link vs: %s", error.c_str());
        CHECK(Sm1Translate(vsTokens.data(), vsTokens.size(), glsl, &vsR, &error), "translate link vs: %s", error.c_str());
        CHECK(Assemble("ps_1_1\nmov r0, v0\nmul r0, r0, c0\n", &psTokens, &error), "assemble link ps: %s", error.c_str());
        CHECK(Sm1Translate(psTokens.data(), psTokens.size(), glsl, &psR, &error), "translate link ps: %s", error.c_str());
        CHECK(vsR.constCount == 256 && psR.constCount == 1, "link pair const counts: %u / %u", vsR.constCount,
              psR.constCount);
        CHECK(LinkPair("link-vs-relative-ps", vsR.msl, psR.msl, &error), "link: %s", error.c_str());
    }

    // The BGRA vertex-colour variant: the colour register's declaration becomes sm1_attr1_src and
    // sm1_attr1 is aliased to it swizzled .bgra; the other registers are untouched; the variant still
    // compiles and still links with a pixel stage.
    {
        std::vector<uint32_t> vsTokens;
        Sm1Result r2;
        CHECK(Assemble("vs_1_1\ndcl_position v0\ndcl_color v1\nmov oPos, v0\nmov oD0, v1\n", &vsTokens, &error),
              "assemble swizzle vs: %s", error.c_str());
        CHECK(Sm1Translate(vsTokens.data(), vsTokens.size(), glsl, &r2, &error), "translate swizzle vs: %s", error.c_str());
        std::string swizzled;
        Sm1VsColorSwizzle(r2.msl, 1u << 1, &swizzled);
        CHECK(swizzled.find("layout(location = 1) in vec4 sm1_attr1_src;") != std::string::npos &&
                  swizzled.find("#define sm1_attr1 sm1_attr1_src.bgra") != std::string::npos &&
                  swizzled.find("layout(location = 0) in vec4 sm1_attr0;") != std::string::npos,
              "swizzle: the colour register is not renamed and aliased, or another register was touched");
        CHECK(Validate("swizzle-vs", swizzled, false, &error), "validate swizzle: %s", error.c_str());
        std::vector<uint32_t> psTokens;
        Sm1Result psR;
        CHECK(Assemble("ps_1_1\nmov r0, v0\n", &psTokens, &error), "assemble swizzle ps: %s", error.c_str());
        CHECK(Sm1Translate(psTokens.data(), psTokens.size(), glsl, &psR, &error), "translate swizzle ps: %s", error.c_str());
        CHECK(LinkPair("link-swizzle-vs-ps", swizzled, psR.msl, &error), "swizzle link: %s", error.c_str());
    }
}

// ---- 3. the game's shaders --------------------------------------------------------------------------------------

static int g_gamePass = 0, g_gameFail = 0, g_gameSkip = 0;

static void GameResult(const std::string& name, const std::string& text, const fs::path& includeDir,
                       std::string* generated = nullptr) {
    std::string source = text, error;
    if (HasDirectives(text) && !Preprocess(text, includeDir, &source, &error)) {
        ++g_gameFail;
        std::printf("  FAIL %s: preprocess: %s\n", name.c_str(), error.c_str());
        return;
    }
    std::vector<uint32_t> tokens;
    if (!Assemble(source, &tokens, &error)) {
        ++g_gameFail;
        std::printf("  FAIL %s: assemble: %s\n", name.c_str(), error.c_str());
        return;
    }
    if (TranslateAndValidate(name, tokens, &error, generated)) {
        ++g_gamePass;
    } else {
        ++g_gameFail;
        std::printf("  FAIL %s: %s\n", name.c_str(), error.c_str());
    }
}

static void FindFiles(const fs::path& dir, const std::vector<std::string>& exts, std::vector<fs::path>* out) {
    for (const fs::directory_entry& e : fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied)) {
        if (!e.is_regular_file()) continue;
        std::string ext = Lower(e.path().extension().string());
        for (const std::string& x : exts)
            if (ext == x) { out->push_back(e.path()); break; }
    }
}

static void TestGameShaders(const fs::path& root) {
    std::printf("== 3. the game's shaders in %s\n", root.c_str());
    fs::path dx9 = root / "Assets" / "Shaders" / "FX" / "DX9";
    fs::path fxDir = root / "Assets" / "Shaders" / "FX";
    if (!fs::is_directory(dx9)) {
        std::printf("  Assets/Shaders/FX/DX9 not found: skipped\n");
        return;
    }
    // .vsh/.psh. Files that other shaders #include are not shaders of their own.
    std::vector<fs::path> files;
    FindFiles(dx9, {".vsh", ".psh"}, &files);
    std::sort(files.begin(), files.end());
    std::vector<std::string> included;
    for (const fs::path& f : files) {
        std::string text;
        if (!ReadFile(f, &text)) continue;
        for (size_t at = text.find("#include"); at != std::string::npos; at = text.find("#include", at + 1)) {
            size_t open = text.find('"', at), close = open == std::string::npos ? open : text.find('"', open + 1);
            if (close != std::string::npos) included.push_back(Lower(text.substr(open + 1, close - open - 1)));
        }
    }
    // Stems of the shaders with both halves generated, for the link pass below.
    struct PairSources {
        std::string vs, ps;
    };
    std::unordered_map<std::string, PairSources> byStem;
    for (const fs::path& f : files) {
        std::string name = f.filename().string();
        if (std::find(included.begin(), included.end(), Lower(name)) != included.end()) {
            ++g_gameSkip;
            std::printf("  --   %s (an include file)\n", name.c_str());
            continue;
        }
        std::string text;
        if (!ReadFile(f, &text)) continue;
        std::string generated;
        GameResult(name, text, dx9, &generated);
        // Pairs by file stem (VSOceanWaterEMBM.vsh with PSOceanWaterEMBM.psh). The device pairs shaders
        // by effect, but the generated interface is universal -- every VS writes the sm1o_* the every PS
        // reads -- so a stem pair checks the link; stems without both halves are skipped.
        std::string stem = f.stem().string();
        if (stem.size() > 2 && stem.compare(0, 2, "VS") == 0) {
            byStem[stem.substr(2)].vs = generated;
        } else if (stem.size() > 2 && stem.compare(0, 2, "PS") == 0) {
            byStem[stem.substr(2)].ps = generated;
        }
    }
    int linked = 0, linkFail = 0;
    for (const auto& e : byStem) {
        if (e.second.vs.empty() || e.second.ps.empty()) continue;
        std::string error;
        if (LinkPair("link-" + e.first, e.second.vs, e.second.ps, &error)) {
            ++linked;
        } else {
            ++linkFail;
            std::printf("  FAIL link %s: %s\n", e.first.c_str(), error.c_str());
        }
    }
    std::printf("  stem pairs linked as one program: %d, failed: %d\n", linked, linkFail);
    g_checks += linked + linkFail;
    g_failures += linkFail;
    // .fx: the inline "asm" blocks. Their HLSL vertex entries need vkd3d-shader (the device's
    // D3DAssemble compiles them), which this host test does not link -- counted, not checked.
    std::vector<fs::path> fxFiles;
    FindFiles(fxDir, {".fx"}, &fxFiles);
    std::sort(fxFiles.begin(), fxFiles.end());
    int blocks = 0;
    for (const fs::path& f : fxFiles) {
        std::string text;
        if (!ReadFile(f, &text)) continue;
        int block = 0;
        for (size_t at = text.find("asm"); at != std::string::npos; at = text.find("asm", at + 1)) {
            size_t brace = text.find_first_not_of(" \t\r\n", at + 3);
            if (brace == std::string::npos || text[brace] != '{') continue;
            int depth = 0;
            size_t end = brace;
            for (; end < text.size(); ++end) {
                if (text[end] == '{') ++depth;
                else if (text[end] == '}' && --depth == 0) break;
            }
            std::string source = text.substr(brace + 1, end - brace - 1);
            std::string label = f.filename().string() + " asm #" + std::to_string(++block);
            ++blocks;
            GameResult(label, source, f.parent_path());
        }
    }
    std::printf("  game shaders: %d translated and validated, %d failed, %d include files skipped; %zu .fx files, %d inline asm blocks checked (their HLSL entries skipped: vkd3d-shader is not linked here)\n",
                g_gamePass, g_gameFail, g_gameSkip, fxFiles.size(), blocks);
    g_checks += g_gamePass + g_gameFail;
    g_failures += g_gameFail;
}

int main(int argc, char** argv) {
    std::printf("sm1glslcheck: the SM1.x translator's GLSL ES 3.00 dialect (android/d3d9gles)\n");
    const char* validator = getenv("GLSLANG_VALIDATOR");
    std::printf("  validator: %s\n", validator && *validator ? validator : "glslangValidator (PATH)");
    std::printf("  output kept on failure in %s\n", TempDir().c_str());
    TestSnippets("vertex", kVsSnippets, sizeof kVsSnippets / sizeof *kVsSnippets);
    TestSnippets("pixel", kPsSnippets, sizeof kPsSnippets / sizeof *kPsSnippets);
    TestReflection();
    if (argc > 1) TestGameShaders(fs::absolute(argv[1]));
    else std::printf("== 3. the game's shaders: no game folder given, skipped\n");
    std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}