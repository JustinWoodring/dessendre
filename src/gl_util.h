// gl_util.h — the little GL a renderer needs: programs, buffers for the mesh builder, texture upload.
#pragma once
#include "eng.h"
#include "tex.h"
#include <GLES3/gl3.h>
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef EM_LOG_SHADER
#define EM_LOG_SHADER(src) ((void)(src))
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

struct MeshBuf { GLuint vao = 0, vbo = 0; int count = 0; };
// a buffer of MeshBuilder vertices (pos3 normal3 uv2 mat1); dynamic = streamed every frame
inline MeshBuf meshUpload(const MeshBuilder& mb, bool dynamic = false, int capacity = 0){
    MeshBuf b; b.count = (int)mb.v.size();
    int n = dynamic ? std::max(capacity, b.count) : b.count;
    if (!n) return b;
    glGenVertexArrays(1, &b.vao); glGenBuffers(1, &b.vbo);
    glBindVertexArray(b.vao); glBindBuffer(GL_ARRAY_BUFFER, b.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * sizeof(Vert), n == b.count ? mb.v.data() : nullptr, dynamic ? GL_STREAM_DRAW : GL_STATIC_DRAW);
    GLsizei st = sizeof(Vert);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, st, (void*)32);
    glBindVertexArray(0);
    return b;
}
inline void meshStream(const MeshBuf& b, const MeshBuilder& mb){
    if (!b.vbo || mb.v.empty()) return;
    glBindBuffer(GL_ARRAY_BUFFER, b.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)std::min((size_t)b.count, mb.v.size()) * sizeof(Vert), mb.v.data());
}
inline void meshFree(MeshBuf& b){ if (b.vbo) glDeleteBuffers(1, &b.vbo); if (b.vao) glDeleteVertexArrays(1, &b.vao); b = MeshBuf{}; }

inline GLuint gl_compile(GLenum type, const char* src){
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok){
        char log[2048]; glGetShaderInfoLog(s,sizeof log,nullptr,log);
        printf("SHADER ERR: %s\n",log); EM_LOG_SHADER(src); glDeleteShader(s); return 0;
    }
    return s;
}
inline GLuint gl_program(const char* vs, const char* fs){
    const GLuint v=gl_compile(GL_VERTEX_SHADER,vs), f=gl_compile(GL_FRAGMENT_SHADER,fs);
    if (!v || !f){ if (v) glDeleteShader(v); if (f) glDeleteShader(f); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p,v); glAttachShader(p,f);
    glLinkProgram(p);
    glDetachShader(p,v); glDetachShader(p,f); glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok){ char log[2048]; glGetProgramInfoLog(p,sizeof log,nullptr,log); printf("LINK ERR: %s\n",log); glDeleteProgram(p); return 0; }
    return p;
}
// a CPU texture → GL. Colour maps go up as sRGB so the GPU hands the shader linear values.
inline GLuint texUpload(const CpuTex& t, bool srgb, bool aniso, GLenum* internalOut = nullptr){
    if (!t.w) return 0;
    GLuint tex = 0; glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    GLenum internal = srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    glTexImage2D(GL_TEXTURE_2D, 0, internal, t.w, t.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, t.px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, t.wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, t.wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
    if (aniso) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8);
    if (internalOut) *internalOut = internal;
    return tex;
}
inline GLuint texFlat(float r, float g, float b, float a = 1.f){
    CpuTex t = makeFlat(r, g, b, a);
    GLuint tex = 0; glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, t.px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return tex;
}
