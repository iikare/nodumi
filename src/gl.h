#pragma once

#include <GL/glcorearb.h>

// every gl entry point in use, loaded through SDL
#define GL_FUNCS(X)                                              \
  X(PFNGLACTIVETEXTUREPROC, glActiveTexture)                     \
  X(PFNGLATTACHSHADERPROC, glAttachShader)                       \
  X(PFNGLBINDBUFFERPROC, glBindBuffer)                           \
  X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                 \
  X(PFNGLBINDTEXTUREPROC, glBindTexture)                         \
  X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)                 \
  X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate)             \
  X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer)               \
  X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer)                 \
  X(PFNGLBUFFERDATAPROC, glBufferData)                           \
  X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus)   \
  X(PFNGLCLEARCOLORPROC, glClearColor)                           \
  X(PFNGLCLEARPROC, glClear)                                     \
  X(PFNGLCOMPILESHADERPROC, glCompileShader)                     \
  X(PFNGLCOPYTEXSUBIMAGE2DPROC, glCopyTexSubImage2D)             \
  X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                     \
  X(PFNGLCREATESHADERPROC, glCreateShader)                       \
  X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                     \
  X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers)           \
  X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                     \
  X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers)         \
  X(PFNGLDELETESHADERPROC, glDeleteShader)                       \
  X(PFNGLDELETETEXTURESPROC, glDeleteTextures)                   \
  X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays)           \
  X(PFNGLDISABLEPROC, glDisable)                                 \
  X(PFNGLDRAWELEMENTSPROC, glDrawElements)                       \
  X(PFNGLENABLEPROC, glEnable)                                   \
  X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
  X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
  X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D)       \
  X(PFNGLGENBUFFERSPROC, glGenBuffers)                           \
  X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers)                 \
  X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers)               \
  X(PFNGLGENTEXTURESPROC, glGenTextures)                         \
  X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                 \
  X(PFNGLGETINTEGERVPROC, glGetIntegerv)                         \
  X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)             \
  X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                       \
  X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)               \
  X(PFNGLGETSHADERIVPROC, glGetShaderiv)                         \
  X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)           \
  X(PFNGLLINKPROGRAMPROC, glLinkProgram)                         \
  X(PFNGLPIXELSTOREIPROC, glPixelStorei)                         \
  X(PFNGLMAPBUFFERRANGEPROC, glMapBufferRange)                   \
  X(PFNGLREADPIXELSPROC, glReadPixels)                           \
  X(PFNGLUNMAPBUFFERPROC, glUnmapBuffer)                         \
  X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) \
  X(PFNGLSCISSORPROC, glScissor)                                 \
  X(PFNGLSHADERSOURCEPROC, glShaderSource)                       \
  X(PFNGLTEXIMAGE2DPROC, glTexImage2D)                           \
  X(PFNGLTEXPARAMETERIPROC, glTexParameteri)                     \
  X(PFNGLTEXPARAMETERIVPROC, glTexParameteriv)                   \
  X(PFNGLTEXSUBIMAGE2DPROC, glTexSubImage2D)                     \
  X(PFNGLUNIFORM1FVPROC, glUniform1fv)                           \
  X(PFNGLUNIFORM1IPROC, glUniform1i)                             \
  X(PFNGLUNIFORM1IVPROC, glUniform1iv)                           \
  X(PFNGLUNIFORM2FPROC, glUniform2f)                             \
  X(PFNGLUNIFORM2FVPROC, glUniform2fv)                           \
  X(PFNGLUNIFORM3FVPROC, glUniform3fv)                           \
  X(PFNGLUSEPROGRAMPROC, glUseProgram)                           \
  X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)         \
  X(PFNGLVIEWPORTPROC, glViewport)

// only looked up when the context has them, see gl_has_compute
#define GL_COMPUTE_FUNCS(X)                                                      \
  X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase)                                   \
  X(PFNGLBUFFERSUBDATAPROC, glBufferSubData)                                     \
  X(PFNGLCLEARBUFFERDATAPROC, glClearBufferData)                                 \
  X(PFNGLDISPATCHCOMPUTEPROC, glDispatchCompute)                                 \
  X(PFNGLDRAWARRAYSINSTANCEDBASEINSTANCEPROC, glDrawArraysInstancedBaseInstance) \
  X(PFNGLMEMORYBARRIERPROC, glMemoryBarrier)                                     \
  X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor)

#define GL_DECLARE(type, name) extern type name;
GL_FUNCS(GL_DECLARE)
GL_COMPUTE_FUNCS(GL_DECLARE)
#undef GL_DECLARE

// needs a current context, returns false if an entry point is missing
bool gl_load();
// whether the context is gl 4.3 or newer
bool gl_has_compute();
