/* nx_gles.c — реализация моста кадров → OpenGL ES (dlopen-путь). */
#include "nx_gles.h"

#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ——— минимальные типы/прототипы GLES2 (без заголовков NDK: работает и на хосте) ——— */
typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef char GLchar;
typedef void GLvoid;
typedef unsigned int GLbitfield;

#define GL_TEXTURE_2D          0x0DE1
#define GL_TEXTURE0            0x84C0
#define GL_RGBA                0x1908
#define GL_UNSIGNED_BYTE       0x1401
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_LINEAR              0x2601
#define GL_CLAMP_TO_EDGE       0x812F
#define GL_TEXTURE_MIN_FILTER  0x2801
#define GL_TEXTURE_MAG_FILTER  0x2800
#define GL_TEXTURE_WRAP_S      0x2802
#define GL_TEXTURE_WRAP_T      0x2803
#define GL_COLOR_BUFFER_BIT    0x00004000
#define GL_BLEND               0x0BE2
#define GL_SRC_ALPHA           0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_TRIANGLES           0x0004
#define GL_FLOAT               0x1406
#define GL_FALSE               0
#define GL_TRUE                1
#define GL_NO_ERROR            0
#define GL_FRAGMENT_SHADER     0x8B30
#define GL_VERTEX_SHADER       0x8B31
#define GL_COMPILE_STATUS      0x8B81
#define GL_LINK_STATUS         0x8B82
#define GL_ARRAY_BUFFER        0x8892
#define GL_DYNAMIC_DRAW        0x88E8

typedef void (*PFN_glClear)(GLbitfield);
typedef void (*PFN_glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (*PFN_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void (*PFN_glGenTextures)(GLsizei, GLuint *);
typedef void (*PFN_glBindTexture)(GLenum, GLuint);
typedef void (*PFN_glTexParameteri)(GLenum, GLenum, GLint);
typedef void (*PFN_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint,
                                 GLenum, GLenum, const void *);
typedef void (*PFN_glTexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei,
                                    GLenum, GLenum, const void *);
typedef void (*PFN_glActiveTexture)(GLenum);
typedef void (*PFN_glDeleteTextures)(GLsizei, const GLuint *);
typedef GLuint (*PFN_glCreateShader)(GLenum);
typedef void (*PFN_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void (*PFN_glCompileShader)(GLuint);
typedef void (*PFN_glGetShaderiv)(GLuint, GLenum, GLint *);
typedef void (*PFN_glDeleteShader)(GLuint);
typedef GLuint (*PFN_glCreateProgram)(void);
typedef void (*PFN_glAttachShader)(GLuint, GLuint);
typedef void (*PFN_glBindAttribLocation)(GLuint, GLuint, const GLchar *);
typedef void (*PFN_glLinkProgram)(GLuint);
typedef void (*PFN_glGetProgramiv)(GLuint, GLenum, GLint *);
typedef void (*PFN_glUseProgram)(GLuint);
typedef void (*PFN_glDeleteProgram)(GLuint);
typedef GLint (*PFN_glGetUniformLocation)(GLuint, const GLchar *);
typedef void (*PFN_glUniform1i)(GLint, GLint);
typedef void (*PFN_glUniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (*PFN_glEnableVertexAttribArray)(GLuint);
typedef void (*PFN_glDisableVertexAttribArray)(GLuint);
typedef void (*PFN_glVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
typedef void (*PFN_glDrawArrays)(GLenum, GLint, GLsizei);
typedef void (*PFN_glGenBuffers)(GLsizei, GLuint *);
typedef void (*PFN_glBindBuffer)(GLenum, GLuint);
typedef void (*PFN_glBufferData)(GLenum, ptrdiff_t, const void *, GLenum);
typedef void (*PFN_glDeleteBuffers)(GLsizei, const GLuint *);
typedef GLenum (*PFN_glGetError)(void);

static struct {
    void *lib;
    PFN_glClear              Clear;
    PFN_glClearColor         ClearColor;
    PFN_glViewport           Viewport;
    PFN_glGenTextures        GenTextures;
    PFN_glBindTexture        BindTexture;
    PFN_glTexParameteri      TexParameteri;
    PFN_glTexImage2D         TexImage2D;
    PFN_glTexSubImage2D      TexSubImage2D;
    PFN_glActiveTexture      ActiveTexture;
    PFN_glDeleteTextures     DeleteTextures;
    PFN_glCreateShader       CreateShader;
    PFN_glShaderSource       ShaderSource;
    PFN_glCompileShader      CompileShader;
    PFN_glGetShaderiv        GetShaderiv;
    PFN_glDeleteShader       DeleteShader;
    PFN_glCreateProgram      CreateProgram;
    PFN_glAttachShader       AttachShader;
    PFN_glBindAttribLocation BindAttribLocation;
    PFN_glLinkProgram        LinkProgram;
    PFN_glGetProgramiv       GetProgramiv;
    PFN_glUseProgram         UseProgram;
    PFN_glDeleteProgram      DeleteProgram;
    PFN_glGetUniformLocation GetUniformLocation;
    PFN_glUniform1i          Uniform1i;
    PFN_glUniform4f          Uniform4f;
    PFN_glEnableVertexAttribArray  EnableVertexAttribArray;
    PFN_glDisableVertexAttribArray DisableVertexAttribArray;
    PFN_glVertexAttribPointer      VertexAttribPointer;
    PFN_glDrawArrays          DrawArrays;
    PFN_glGenBuffers         GenBuffers;
    PFN_glBindBuffer         BindBuffer;
    PFN_glBufferData         BufferData;
    PFN_glDeleteBuffers      DeleteBuffers;
    PFN_glGetError           GetError;
} G;

static ncx_gles_state_t S;

static const char *VS =
    "attribute vec2 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main(){\n"
    "  v_uv = a_uv;\n"
    "  gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";
static const char *FS =
    "precision mediump float;\n"
    "varying vec2 v_uv;\n"
    "uniform sampler2D u_tex;\n"
    "uniform vec4 u_clear;\n"
    "uniform int u_mode;\n"     /* 0 — текстура, 1 — заливка u_clear */
    "void main(){\n"
    "  if (u_mode == 1) gl_FragColor = u_clear;\n"
    "  else gl_FragColor = texture2D(u_tex, v_uv);\n"
    "}\n";

/* полноэкранный квад + UV */
static const float QUAD[] = {
    -1.f, -1.f, 0.f, 1.f,
     1.f, -1.f, 1.f, 1.f,
    -1.f,  1.f, 0.f, 0.f,
    -1.f,  1.f, 0.f, 0.f,
     1.f, -1.f, 1.f, 1.f,
     1.f,  1.f, 1.f, 0.f,
};
static GLuint g_vbo;

static int load_syms(void) {
#define SYM(x) do { G.x = (void *)dlsym(G.lib, "gl" #x); if (!G.x) return -1; } while (0)
    SYM(Clear); SYM(ClearColor); SYM(Viewport);
    SYM(GenTextures); SYM(BindTexture); SYM(TexParameteri);
    SYM(TexImage2D); SYM(TexSubImage2D); SYM(ActiveTexture); SYM(DeleteTextures);
    SYM(CreateShader); SYM(ShaderSource); SYM(CompileShader); SYM(GetShaderiv);
    SYM(DeleteShader); SYM(CreateProgram); SYM(AttachShader); SYM(BindAttribLocation);
    SYM(LinkProgram); SYM(GetProgramiv); SYM(UseProgram); SYM(DeleteProgram);
    SYM(GetUniformLocation); SYM(Uniform1i); SYM(Uniform4f);
    SYM(EnableVertexAttribArray); SYM(DisableVertexAttribArray);
    SYM(VertexAttribPointer); SYM(DrawArrays);
    SYM(GenBuffers); SYM(BindBuffer); SYM(BufferData); SYM(DeleteBuffers);
    SYM(GetError);
#undef SYM
    return 0;
}

static GLuint compile(GLenum type, const char *src) {
    GLuint sh = G.CreateShader(type);
    G.ShaderSource(sh, 1, &src, NULL);
    G.CompileShader(sh);
    GLint ok = 0;
    G.GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) { G.DeleteShader(sh); return 0; }
    return sh;
}

int ncx_gles_init(void) {
    if (S.inited) return 0;
    memset(&G, 0, sizeof(G));
    G.lib = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
    if (!G.lib) G.lib = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!G.lib) return -1;
    if (load_syms() != 0) { dlclose(G.lib); G.lib = NULL; return -1; }

    GLuint vs = compile(GL_VERTEX_SHADER, VS);
    GLuint fs = compile(GL_FRAGMENT_SHADER, FS);
    if (!vs || !fs) { if (vs) G.DeleteShader(vs); if (fs) G.DeleteShader(fs); return -1; }
    GLuint prog = G.CreateProgram();
    G.AttachShader(prog, vs);
    G.AttachShader(prog, fs);
    G.BindAttribLocation(prog, 0, "a_pos");
    G.BindAttribLocation(prog, 1, "a_uv");
    G.LinkProgram(prog);
    GLint linked = 0;
    G.GetProgramiv(prog, GL_LINK_STATUS, &linked);
    G.DeleteShader(vs);
    G.DeleteShader(fs);
    if (!linked) { G.DeleteProgram(prog); return -1; }
    S.prog = (int)prog;

    G.GenBuffers(1, &g_vbo);
    G.BindBuffer(GL_ARRAY_BUFFER, g_vbo);
    G.BufferData(GL_ARRAY_BUFFER, (ptrdiff_t)sizeof(QUAD), QUAD, GL_DYNAMIC_DRAW);

    G.GenTextures(1, (GLuint *)&S.tex);
    G.BindTexture(GL_TEXTURE_2D, (GLuint)S.tex);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    S.inited = 1;
    S.last_error = 0;
    return 0;
}

void ncx_gles_shutdown(void) {
    if (!S.inited) return;
    if (S.tex) G.DeleteTextures(1, (const GLuint *)&S.tex);
    if (S.prog) G.DeleteProgram((GLuint)S.prog);
    if (g_vbo) G.DeleteBuffers(1, &g_vbo);
    memset(&G, 0, sizeof(G));
    memset(&S, 0, sizeof(S));
    /* lib оставляем загруженной — контекст приложения может ещё использовать GLES */
}

static void draw(int mode, const void *px, int w, int h) {
    G.Viewport(0, 0, w, h);
    G.UseProgram((GLuint)S.prog);
    GLint loc_tex = G.GetUniformLocation((GLuint)S.prog, "u_tex");
    GLint loc_mode = G.GetUniformLocation((GLuint)S.prog, "u_mode");
    GLint loc_clear = G.GetUniformLocation((GLuint)S.prog, "u_clear");
    G.Uniform1i(loc_mode, mode);
    if (mode == 1) G.Uniform4f(loc_clear, 0.f, 0.f, 0.f, 1.f);
    if (mode == 0 && px) {
        G.ActiveTexture(GL_TEXTURE0);
        G.BindTexture(GL_TEXTURE_2D, (GLuint)S.tex);
        G.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0,
                     GL_RGBA, GL_UNSIGNED_SHORT_5_6_5, px);
        G.Uniform1i(loc_tex, 0);
    }
    G.BindBuffer(GL_ARRAY_BUFFER, g_vbo);
    G.EnableVertexAttribArray(0);
    G.EnableVertexAttribArray(1);
    G.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (const void *)0);
    G.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          (const void *)(2 * sizeof(float)));
    G.DrawArrays(GL_TRIANGLES, 0, 6);
    G.DisableVertexAttribArray(0);
    G.DisableVertexAttribArray(1);
    S.last_error = G.GetError();
}

int ncx_gles_present(const void *rgb565, int w, int h) {
    if (!S.inited && ncx_gles_init() != 0) return -1;
    if (!rgb565 || w <= 0 || h <= 0) return -1;
    S.w = w;
    S.h = h;
    draw(0, rgb565, w, h);
    return 0;
}

int ncx_gles_fill(int x, int y, int w, int h, uint32_t rgb) {
    (void)x; (void)y; (void)w; (void)h; (void)rgb;
    if (!S.inited && ncx_gles_init() != 0) return -1;
    /* заливка всего экрана цветом (гостевые clear-прямоугольники small-редко) */
    float r = ((rgb >> 16) & 255) / 255.f;
    float g = ((rgb >> 8) & 255) / 255.f;
    float b = (rgb & 255) / 255.f;
    G.Viewport(0, 0, S.w ? S.w : 1, S.h ? S.h : 1);
    G.UseProgram((GLuint)S.prog);
    GLint loc_mode = G.GetUniformLocation((GLuint)S.prog, "u_mode");
    GLint loc_clear = G.GetUniformLocation((GLuint)S.prog, "u_clear");
    G.Uniform1i(loc_mode, 1);
    G.Uniform4f(loc_clear, r, g, b, 1.f);
    G.BindBuffer(GL_ARRAY_BUFFER, g_vbo);
    G.EnableVertexAttribArray(0);
    G.EnableVertexAttribArray(1);
    G.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (const void *)0);
    G.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          (const void *)(2 * sizeof(float)));
    G.DrawArrays(GL_TRIANGLES, 0, 6);
    G.DisableVertexAttribArray(0);
    G.DisableVertexAttribArray(1);
    return 0;
}

int ncx_gles_blit(const void *rgb565, int sw, int sh, int dx, int dy, int dw, int dh) {
    (void)dx; (void)dy; (void)dw; (void)dh;
    /* упрощённый блит: кадр целиком (масштаб — задача следующей итерации) */
    return ncx_gles_present(rgb565, sw, sh);
}

const ncx_gles_state_t *ncx_gles_state(void) { return &S; }
