#if GDM_DEBUG

#include <glutil/debug.hpp>
#include <glutil/inspector.hpp>
#include <glutil/logging.hpp>
#include <glutil/shader.hpp>

#include <sstream>
#include <string>
#include <string_view>
#include <stdarg.h>
#include <vector>

#include "hashing.hpp"

namespace glutil::debug {
namespace callbacks {

#if defined(GDM_HAS_GLAD) && defined(GLAD_OPTION_GL_DEBUG)
static void noopPreCallback(const char* name, GLADapiproc apiproc, int len_args, ...) {
    (void)name; (void)apiproc; (void)len_args;
}
static void noopPostCallback(void* ret, const char* name, GLADapiproc apiproc, int len_args, ...) {
    (void)ret; (void)name; (void)apiproc; (void)len_args;
}
static void checkGLErrorPostCallback(void* ret, const char* name, GLADapiproc apiproc, int len_args, ...) {
    (void)ret; (void)apiproc; (void)len_args;
    const GLenum err = glad_glGetError();
    if (err != GL_NO_ERROR) {
        std::stringstream ss;
        ss << "[GL Error] " << glErrorToString(err) << '(' << err << ')' << " in function " << name;
        printStackTrace(*glutil::Logger::errLogger().getOutput(), ss.str());
    }
}

enum class GLFunctions {
    GenBuffers, CreateBuffers,
    GenVertexArrays, CreateVertexArrays,
    GenTextures, CreateTextures,
    GenFramebuffers, CreateFramebuffers,
    CreateShader, CompileShader, CreateProgram, LinkProgram,
    DeleteBuffers, DeleteVertexArrays, DeleteTextures,
    DeleteFramebuffers, DeleteShader, DeleteProgram,
    BindBuffer, BindVertexArray, BindTexture, VertexArrayElementBuffer,
    BufferData, NamedBufferData, DrawArrays, DrawElements, TexImage2D, TexImage3D,
    VertexAttribPointer, VertexAttribIPointer, VertexAttribLPointer,
    EnableVertexAttribArray, EnableVertexArrayAttrib,
    ShaderSource,

    Unknown
};
static GLFunctions classifyGLFunctions(std::string_view fname) {
    if (fname == "glGenBuffers") return GLFunctions::GenBuffers;
    if (fname == "glCreateBuffers") return GLFunctions::CreateBuffers;
    if (fname == "glGenVertexArrays") return GLFunctions::GenVertexArrays;
    if (fname == "glCreateVertexArrays") return GLFunctions::CreateVertexArrays;
    if (fname == "glGenTextures") return GLFunctions::GenTextures;
    if (fname == "glCreateTextures") return GLFunctions::CreateTextures;
    if (fname == "glGenFramebuffers") return GLFunctions::GenFramebuffers;
    if (fname == "glCreateFramebuffers") return GLFunctions::CreateFramebuffers;
    if (fname == "glCreateShader") return GLFunctions::CreateShader;
    if (fname == "glCompileShader") return GLFunctions::CompileShader;
    if (fname == "glCreateProgram") return GLFunctions::CreateProgram;
    if (fname == "glLinkProgram") return GLFunctions::LinkProgram;
    if (fname == "glDeleteBuffers") return GLFunctions::DeleteBuffers;
    if (fname == "glDeleteVertexArrays") return GLFunctions::DeleteVertexArrays;
    if (fname == "glDeleteTextures") return GLFunctions::DeleteTextures;
    if (fname == "glDeleteFramebuffers") return GLFunctions::DeleteFramebuffers;
    if (fname == "glDeleteShader") return GLFunctions::DeleteShader;
    if (fname == "glDeleteProgram") return GLFunctions::DeleteProgram;
    if (fname == "glBindBuffer") return GLFunctions::BindBuffer;
    if (fname == "glBindVertexArray") return GLFunctions::BindVertexArray;
    if (fname == "glBindTexture") return GLFunctions::BindTexture;
    if (fname == "glBufferData") return GLFunctions::BufferData;
    if (fname == "glNamedBufferData") return GLFunctions::NamedBufferData;
    if (fname == "glTexImage2D") return GLFunctions::TexImage2D;
    if (fname == "glTexImage3D") return GLFunctions::TexImage3D;
    if (fname == "glDrawElements") return GLFunctions::DrawElements;
    if (fname == "glDrawArrays") return GLFunctions::DrawArrays;
    if (fname == "glVertexAttribPointer") return GLFunctions::VertexAttribPointer;
    if (fname == "glVertexAttribIPointer") return GLFunctions::VertexAttribIPointer;
    if (fname == "glVertexAttribLPointer") return GLFunctions::VertexAttribLPointer;
    if (fname == "glVertexArrayElementBuffer") return GLFunctions::VertexArrayElementBuffer;
    if (fname == "glEnableVertexArrayAttrib") return GLFunctions::EnableVertexArrayAttrib;
    if (fname == "glEnableVertexAttribArray") return GLFunctions::EnableVertexAttribArray;
    if (fname == "glShaderSource") return GLFunctions::ShaderSource;
    return GLFunctions::Unknown;
}
static GLenum normalizeTextureTarget(GLenum target) {
    switch (target) {
        // Cube faces are one texture
        case GL_TEXTURE_CUBE_MAP_POSITIVE_X:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_X:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Y:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Y:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Z:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Z: return GL_TEXTURE_CUBE_MAP;
        default: return target;
    }
}
// Aggregates a warning that can repeat every frame, as fullPostCallback does for GL errors.
// Returns false while repeats are being counted; otherwise sets suffix to the repeat count, if any.
static bool shouldLogRepeated(ErrorHash hash, std::string& suffix) {
    const ErrorReport report = logErrorOccurrence(hash, g_gladCallbackMap);
    if (report.count == 0) return false;
    if (report.intervalSec > 0)
        suffix = " occurred " + std::to_string(report.count) + " times in " + std::to_string(report.intervalSec) + " seconds.";
    return true;
}
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 6269)
#endif
static void trackGLFunctions(void* ret, const char* name, int len_args, va_list args) {
    (void)len_args;
    auto& tracker = GLStateTracker::instance();

    GLFunctions func = classifyGLFunctions(name);
    switch (func) {
        // ── Create ──
        case GLFunctions::GenBuffers:
        case GLFunctions::CreateBuffers:
        case GLFunctions::GenVertexArrays:
        case GLFunctions::CreateVertexArrays:
        case GLFunctions::GenTextures:
        case GLFunctions::GenFramebuffers:
        case GLFunctions::CreateFramebuffers: {
            GLsizei count = va_arg(args, GLsizei);
            GLuint* ids = va_arg(args, GLuint*);

            GLenum type = GL_NONE;
            if (func == GLFunctions::GenVertexArrays || func == GLFunctions::CreateVertexArrays)
                type = GL_VERTEX_ARRAY;
            else if (func == GLFunctions::GenTextures)
                type = GL_TEXTURE;
            else if (func == GLFunctions::GenFramebuffers || func == GLFunctions::CreateFramebuffers)
                type = GL_FRAMEBUFFER;

            for (GLsizei i = 0; i < count; i++) {
                if (func == GLFunctions::GenBuffers || func == GLFunctions::CreateBuffers)
                    tracker.buffers.create(ids[i]);
                else
                    tracker.objects.create(type, ids[i]);
            }
            break;
        }

        case GLFunctions::CreateShader: {
            GLuint id = *static_cast<GLuint*>(ret);
            tracker.objects.create(GL_SHADER, id);
            break;
        }

        case GLFunctions::CreateProgram: {
            GLuint id = *static_cast<GLuint*>(ret);
            tracker.objects.create(GL_PROGRAM, id);
            break;
        }

        case GLFunctions::CreateTextures: {
            va_arg(args, GLenum); // target ignored
            GLsizei count = va_arg(args, GLsizei);
            GLuint* ids = va_arg(args, GLuint*);
            for (GLsizei i = 0; i < count; i++)
                tracker.objects.create(GL_TEXTURE, ids[i]);
            break;
        }

        // ── Delete ──
        case GLFunctions::DeleteBuffers: {
            GLsizei count = va_arg(args, GLsizei);
            const GLuint* ids = va_arg(args, const GLuint*);
            for (GLsizei i = 0; i < count; i++) {
                GLuint id = ids[i];
                if (tracker.boundArrayBuffer == id) tracker.boundArrayBuffer = 0;
                if (tracker.boundElementArrayBuffer == id) tracker.boundElementArrayBuffer = 0;
                if(tracker.buffers.get(id)->targets.count(GL_ELEMENT_ARRAY_BUFFER))
                    for (auto& [vao, ebo] : tracker.vaoToElementBuffer) if (ebo == id) ebo = 0;
                tracker.buffers.destroy(id);
            }
            break;
        }

        case GLFunctions::DeleteVertexArrays: {
            GLsizei count = va_arg(args, GLsizei);
            const GLuint* ids = va_arg(args, const GLuint*);
            for (GLsizei i = 0; i < count; i++) {
                GLuint id = ids[i];
                if (tracker.boundVAO == id) tracker.boundVAO = 0;
                tracker.vaoToElementBuffer.erase(id);
                tracker.buffers.eraseAssociatedVao(id); // else the report names deleted VAOs
                tracker.objects.destroy(GL_VERTEX_ARRAY, id);
            }
            break;
        }

        case GLFunctions::DeleteTextures: {
            GLsizei count = va_arg(args, GLsizei);
            const GLuint* ids = va_arg(args, const GLuint*);
            for (GLsizei i = 0; i < count; i++) {
                const GLuint id = ids[i];
                tracker.objects.destroy(GL_TEXTURE, id);
                for (auto& [target, boundTex] : tracker.boundTextures) {
                    if (boundTex == id) boundTex = 0;
                }
            }

            break;
        }

        case GLFunctions::DeleteFramebuffers: {
            GLsizei count = va_arg(args, GLsizei);
            const GLuint* ids = va_arg(args, const GLuint*);
            for (GLsizei i = 0; i < count; i++)
                tracker.objects.destroy(GL_FRAMEBUFFER, ids[i]);
            break;
        }

        case GLFunctions::DeleteShader: {
            GLuint id = va_arg(args, GLuint);
            tracker.objects.destroy(GL_SHADER, id);
            break;
        }

        case GLFunctions::DeleteProgram: {
            GLuint id = va_arg(args, GLuint);
            tracker.objects.destroy(GL_PROGRAM, id);
            break;
        }

        // ── Bind ──
        case GLFunctions::BindBuffer: {
            GLenum target = va_arg(args, GLenum);
            GLuint id = va_arg(args, GLuint);
            if (target == GL_ARRAY_BUFFER)
                tracker.boundArrayBuffer = id;
            else if (target == GL_ELEMENT_ARRAY_BUFFER) {
                tracker.boundElementArrayBuffer = id;
                if (tracker.boundVAO != 0) tracker.vaoToElementBuffer[tracker.boundVAO] = id;
            }
            // Record whatever target was bound: the set, not a guessed role.
            if (auto* info = tracker.buffers.get(id))
                info->targets.insert(target);

            break;
        }

        case GLFunctions::BindVertexArray: {
            GLuint id = va_arg(args, GLuint);
            tracker.boundVAO = id;
            if (id == 0) {
                tracker.boundElementArrayBuffer = 0;
                break;
            }

            const auto it = tracker.vaoToElementBuffer.find(id);
            tracker.boundElementArrayBuffer = (it != tracker.vaoToElementBuffer.end()) ? it->second : 0;
            break;
        }

        case GLFunctions::BindTexture: {
            GLenum target = va_arg(args, GLenum);
            GLuint id = va_arg(args, GLuint);
            tracker.boundTextures[normalizeTextureTarget(target)] = id;
            break;
        }

        case GLFunctions::VertexArrayElementBuffer: {
            GLuint vao = va_arg(args, GLuint);
            GLuint ebo = va_arg(args, GLuint);
            tracker.vaoToElementBuffer[vao] = ebo;
            if (tracker.boundVAO == vao) tracker.boundElementArrayBuffer = ebo;
            break;
        }

        // ── Buffer MetaData ──
        case GLFunctions::BufferData: {
            GLenum target = va_arg(args, GLenum);
            GLsizeiptr size = va_arg(args, GLsizeiptr);

            GLuint id = 0;
            if (target == GL_ARRAY_BUFFER)
                id = tracker.boundArrayBuffer;
            else if (target == GL_ELEMENT_ARRAY_BUFFER)
                id = tracker.boundElementArrayBuffer;
            else {
                std::string repeated;
                if (shouldLogRepeated(hashError("glBufferData unknown target", target), repeated))
                    LOG_WARNING() << "[glBufferData] Unknown buffer binding target : " << glBufferTypeToString(target) << repeated;
                break;
            }
            if (auto* info = tracker.buffers.get(id)) {
                info->targets.insert(target);
                info->size = size;
            }
            break;
        }

        case GLFunctions::DrawElements: {
            va_arg(args, GLenum);  // mode ignore
            va_arg(args, GLsizei); // count ignore
            GLenum type = va_arg(args, GLenum);
            GLuint id = tracker.boundElementArrayBuffer;

            if (auto* info = tracker.buffers.get(id)) info->dataType = type;
            break;
        }

        case GLFunctions::VertexAttribPointer:
        case GLFunctions::VertexAttribIPointer:
        case GLFunctions::VertexAttribLPointer:
        {
            GLuint currentVao = tracker.boundVAO;
            GLuint currentVbo = tracker.boundArrayBuffer;
            if (currentVao != 0 && currentVbo != 0) {
                if (auto* vboInfo = tracker.buffers.get(currentVbo)) {
                    vboInfo->associatedVaos.insert(currentVao);
                }
            }
            break;
        }
        default: break;
    }
}
static void autoLabelGLObjects(void* ret, const char* name, int len_args, va_list args) {
    (void)len_args;
    if (config.disableAutoLabelGLObjects) return;

    auto& tracker = GLStateTracker::instance();
    GLFunctions func = classifyGLFunctions(name);
    // debug label auto generate in glCreate/Gen
    switch (func) {
        case GLFunctions::CreateShader: {
            GLenum type = va_arg(args, GLenum);
            GLuint id = *static_cast<GLuint*>(ret);
            labelGLobject(GL_SHADER, id,
                          std::string(glShaderTypeToShortString(type)) + '#' + std::to_string(id)
                            + '(' + getCalledGLfunctionName() + ')');
            break;
        }
        case GLFunctions::CreateProgram: {
            GLuint id = *static_cast<GLuint*>(ret);
            labelGLobject(GL_PROGRAM, id, "Program#" + std::to_string(id) + '(' + getCalledGLfunctionName() + ')');
            break;
        }
        case GLFunctions::CompileShader: {
            GLuint shader = va_arg(args, GLuint);
            GLint compileStatus = GL_FALSE;
            glGetShaderiv(shader, GL_COMPILE_STATUS, &compileStatus);

            std::string label = getGLobjectLabel(GL_SHADER, shader);
            if (label.empty()) {
                GLint shaderType = 0;
                glGetShaderiv(shader, GL_SHADER_TYPE, &shaderType);
                label = std::string(glShaderTypeToShortString(shaderType)) + '#' + std::to_string(shader)
                            + '(' + getCalledGLfunctionName() + ')';
            }
            label += std::string("[Compile: ") + (compileStatus == GL_TRUE ? "OK" : "FAILED") + ']';
            labelGLobject(GL_SHADER, shader, label);
            break;
        }
        case GLFunctions::LinkProgram: {
            GLuint program = va_arg(args, GLuint);
            GLint attachedCount = 0;
            glGetProgramiv(program, GL_ATTACHED_SHADERS, &attachedCount);

            std::ostringstream ss;
            ss << "Program#" << program << "(";
            if (attachedCount > 0) {
                std::vector<GLuint> attachedShaders(static_cast<size_t>(attachedCount));
                GLsizei shaderCount = 0;
                glGetAttachedShaders(program, attachedCount, &shaderCount, attachedShaders.data());

                std::vector<std::string> shaderLabels;
                shaderLabels.reserve(static_cast<size_t>(shaderCount));
                for (GLsizei i = 0; i < shaderCount; ++i) {
                    const GLuint shader = attachedShaders[static_cast<size_t>(i)];
                    GLint shaderType = 0;
                    glGetShaderiv(shader, GL_SHADER_TYPE, &shaderType);

                    std::string shaderLabel = getGLobjectLabel(GL_SHADER, shader);
                    if (shaderLabel.empty()) {
                        shaderLabel = std::string(glShaderTypeToShortString(static_cast<GLenum>(shaderType))) + '#' + std::to_string(shader);
                    }
                    shaderLabels.push_back(std::move(shaderLabel));
                }

                for (size_t i = 0; i < shaderLabels.size(); ++i) {
                    if (i != 0) ss << ", ";
                    ss << shaderLabels[i];
                }
            } else { ss << "attached=none"; }

            GLint linkStatus = GL_FALSE;
            glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
            ss << ")[Link: " << (linkStatus == GL_TRUE ? "OK" : "FAILED") << ']';
            labelGLobject(GL_PROGRAM, program, ss.str());
            break;
        }
        case GLFunctions::GenVertexArrays:
        case GLFunctions::GenBuffers:
        case GLFunctions::GenTextures: {
            GLsizei count = va_arg(args, GLsizei);
            GLuint* ids = va_arg(args, GLuint*);
            GLenum identifier = GL_NONE;
            std::string shortType = "Obj";
            if (func == GLFunctions::GenVertexArrays) {
                identifier = GL_VERTEX_ARRAY;
                shortType = "VAO";
            } else if (func == GLFunctions::GenBuffers) {
                identifier = GL_BUFFER;
                shortType = "Buffer";
            } else if (func == GLFunctions::GenTextures) {
                identifier = GL_TEXTURE;
                shortType = "Tex";
            }

            const std::string codeline = '(' + getCalledGLfunctionName() + ')';
            for (GLsizei i = 0; i < count; i++) {
                const bool labeled = labelGLobject(identifier, ids[i], shortType + '#' + std::to_string(ids[i]) + codeline);
                if (func == GLFunctions::GenVertexArrays && labeled)
                    tracker.objects.get(GL_VERTEX_ARRAY, ids[i])->autoLabeled = true;
            }
            break;
        }

        /** Some implementation does not create object before use, so we track glBind* too */
        case GLFunctions::BindBuffer: {
            GLenum target = va_arg(args, GLenum);
            GLuint id = va_arg(args, GLuint);
            if (id == 0) break;

            auto* info = tracker.buffers.get(id);
            if (info != nullptr && info->autoLabeled) break;

            (void)labelGLobject(GL_BUFFER, id, std::string(glBufferTypeToShortString(target)) + '#' + std::to_string(id)
                            + '(' + getCalledGLfunctionName() + ')');
            if (info != nullptr) info->autoLabeled = true;
            break;
        }
        case GLFunctions::BindVertexArray: {
            GLuint id = va_arg(args, GLuint);
            if (id == 0) break;

            auto* info = tracker.objects.get(GL_VERTEX_ARRAY, id);
            if (info != nullptr && info->autoLabeled) break;

            (void)labelGLobject(GL_VERTEX_ARRAY, id, "VAO#" + std::to_string(id) + '(' + getCalledGLfunctionName() + ')');
            if (info != nullptr) info->autoLabeled = true;
            break;
        }
        case GLFunctions::BindTexture: {
            GLenum target = va_arg(args, GLenum);
            GLuint id = va_arg(args, GLuint);
            if (id == 0) break;

            auto* info = tracker.objects.get(GL_TEXTURE, id);
            if (info != nullptr && info->autoLabeled) break;

            (void)labelGLobject(GL_TEXTURE, id, std::string(glTextureTargetToShortString(target)) + '#' + std::to_string(id)
                     + '(' + getCalledGLfunctionName() + ')');
            if (info != nullptr) info->autoLabeled = true;
            break;
        }

        case GLFunctions::TexImage2D: {
            GLenum target = va_arg(args, GLenum);
            va_arg(args, GLint);
            GLint internalFormat = va_arg(args, GLint);
            GLsizei width = va_arg(args, int);
            GLsizei height = va_arg(args, int);
            GLuint id = tracker.boundTextures[normalizeTextureTarget(target)];
            std::stringstream ss;
            ss << glTextureTargetToShortString(target) << '#' << std::to_string(id) << '[' << std::to_string(width)
               << 'x' << std::to_string(height) << ' ' << glTextureFormatToString(internalFormat) << ']';
            labelGLobject(GL_TEXTURE, id, ss.str());
            break;
        }
        case GLFunctions::TexImage3D: {
            GLenum target = va_arg(args, GLenum);
            va_arg(args, GLint); // level
            GLint internalFormat = va_arg(args, GLint);
            GLsizei width = va_arg(args, int);
            GLsizei height = va_arg(args, int);
            GLsizei depth = va_arg(args, int);
            GLuint id = tracker.boundTextures[normalizeTextureTarget(target)];
            std::stringstream ss;
            ss << glTextureTargetToShortString(target) << '#' << std::to_string(id) << '[' << std::to_string(width)
               << 'x' << std::to_string(height) << 'x' << std::to_string(depth) << ' '
               << glTextureFormatToString(internalFormat) << ']';
            labelGLobject(GL_TEXTURE, id,ss.str());
            break;
        }

        default: break;
    }    
}
static void autoPostInspector(void* ret, const char* name, int len_args, va_list args) {
    (void)len_args; (void)ret;
    if (config.disableAutoInspector) return;

    auto func = classifyGLFunctions(name);
    switch (func) {
        case GLFunctions::CompileShader: {
            GLuint shader = va_arg(args, GLuint);
            auto result = glutil::Inspector::shaderCompileResult(shader);

            if (!result.ok) {
                std::string label = getGLobjectLabel(GL_SHADER, shader);
                if (!label.empty()) label = '('+ label + ')';
                LOG_ERROR() << "[AutoPostInspector] Shader #" << shader << label << " compile failed :\n" << result.message;
                LOG_ERROR() << "[AutoPostInspector] End of compile error log for Shader #" << shader << " ----\n";
            }
            break;
        }
        case GLFunctions::LinkProgram: {
            GLuint program = va_arg(args, GLuint);
            auto result = glutil::Inspector::programLinkResult(program);

            if (!result.ok) {
                std::string label = getGLobjectLabel(GL_PROGRAM, program);
                if (!label.empty()) label = '('+ label + ')';
                LOG_ERROR() << "[AutoPostInspector] Program #" << program << label << " link failed :\n" << result.message;
                LOG_ERROR() << "[AutoPostInspector] End of link error log for Program #" << program << " ----\n";
            }
            break;
        }
        case GLFunctions::DrawArrays:
        case GLFunctions::DrawElements: {
            GLint currentVAO = GLStateTracker::instance().boundVAO;
            if (currentVAO == 0) {
                const std::string caller = getCalledGLfunctionName();
                std::string repeated;
                if (shouldLogRepeated(hashError("No VAO bound", name, caller), repeated))
                    LOG_ERROR() << "[AutoPostInspector] No VAO bound for " << name << " (called from " << caller << ")" << repeated;
            }

            GLint currentProgram = 0;
            glGetIntegerv(GL_CURRENT_PROGRAM, &currentProgram);
            if (currentProgram == 0) {
                const std::string caller = getCalledGLfunctionName();
                std::string repeated;
                if (shouldLogRepeated(hashError("No shader program bound", name, caller), repeated))
                    LOG_ERROR() << "[AutoPostInspector] No shader program bound for " << name << " (called from " << caller << ")" << repeated;
            }
            break;
        }
        default:
            break;
    }
}
static void autoPreInspector(const char* name, GLADapiproc apiproc, int len_args, ...) {
    (void)apiproc;
    if (config.disableAutoInspector) return;

    auto func = classifyGLFunctions(name);
    switch (func) {
        case GLFunctions::ShaderSource: {
            if (!ShaderLoader::checkEncoding) return;
            va_list args;
            va_start(args, len_args);
            GLuint shader = va_arg(args, GLuint);
            GLsizei count = va_arg(args, GLsizei);
            const char** strings = va_arg(args, const char**);
            (void)va_arg(args, const GLint*);
            va_end(args);

            if (!strings || count <= 0) break;
            for (GLsizei i = 0; i < count; ++i) {
                const char* src = strings[i];
                if (!src) continue;

                size_t len = strlen(src);
                if (hasNonASCII(src, len)) {
                    std::string label = getGLobjectLabel(GL_SHADER, shader);
                    if (!label.empty()) label = '('+ label + ')';
                    LOG_WARNING() << "[AutoPreInspector] Shader #" << shader << label << " : Source contains non-ASCII text (string[" << i << "])";
                    LOG_WARNING() << "[AutoPreInspector] Current GLSL version does " << (isGLSLSupportUTF8() ? "" : "NOT")
                                  << " allow non-ASCII characters in UTF-8 in comments.";
                }
            }
            break;
        }

        default: break;
    }
}
static void errorSnapshot(GLenum err, void* ret, const char* name, int len_args, va_list args) {
    (void)len_args; (void)ret;
    auto func = classifyGLFunctions(name);
    switch (func) {
        case GLFunctions::BindTexture: {
            GLenum target = va_arg(args, GLenum);
            GLuint texture = va_arg(args, GLuint);
            auto label = getGLobjectLabel(GL_TEXTURE, texture);
            std::cerr << '\n';
            LOG_ERROR() << "[ErrorSnapshot] You tried to bind texture #" << texture << ", Label : "
                        << (label.empty() ? "(none)" : label) << " to target " << glTextureTargetToString(target);
            LOG_ERROR() << "[ErrorSnapshot] Check following snapshot to see loaded/bound texture(s).";
            Snapshot(false).textureInfo(true, false).boundInfo(true).capture().wait();
            break;
        }
        case GLFunctions::EnableVertexArrayAttrib:
        case GLFunctions::EnableVertexAttribArray: {
            GLuint vaobj = GLStateTracker::instance().boundVAO;
            GLuint index = va_arg(args, GLuint);
            if (func == GLFunctions::EnableVertexArrayAttrib) {
                vaobj = index;
                index = va_arg(args, GLuint);
            }
            if (err == GL_INVALID_OPERATION) {
                std::cerr << '\n';
                { // block scope for logger
                    auto logger = LOG_ERROR();
                    logger << "[ErrorSnapshot] You tried to enable vertex attribute from ";
                    if (func == GLFunctions::EnableVertexArrayAttrib) {
                        auto label = getGLobjectLabel(GL_VERTEX_ARRAY, vaobj);
                        logger << "VAO #" << vaobj << ", Label : " << (label.empty() ? "(none)" : label);
                    } else logger << "the currently bound VAO.";
                }
                LOG_ERROR() << "[ErrorSnapshot] Check following snapshot to see all existing VAO(s).";
                Snapshot(false).bufferVAOInfo(true, true, true, true).boundInfo(true).capture().wait();
            } else {
                GLint maxAttributes;
                glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttributes);
                LOG_ERROR() << "[ErrorSnapshot] The index parameter " << index
                            << " is greater than or equal to GL_MAX_VERTEX_ATTRIBS(" << maxAttributes << ")!";
            }
            break;
        }
        case GLFunctions::BindBuffer: {
            GLenum target = va_arg(args, GLenum);
            GLuint buffer = va_arg(args, GLuint);
            auto label = getGLobjectLabel(GL_BUFFER, buffer);
            std::cerr << '\n';
            LOG_ERROR() << "[ErrorSnapshot] You tried to bind buffer #" << buffer
                        << ", Label : " << (label.empty() ? "(none)" : label) << " to target "
                        << glBufferTypeToString(target);
            LOG_ERROR() << "[ErrorSnapshot] Check following snapshot to see loaded/bound buffer(s).";
            Snapshot(false).allVBOInfo(true).capture().wait();
            break;
        }
        case GLFunctions::BufferData:
        case GLFunctions::NamedBufferData: {
            GLuint buffer = 0;
            if (func == GLFunctions::NamedBufferData) buffer = va_arg(args, GLuint);
            if (err == GL_INVALID_OPERATION) { // wrong buffer
                std::cerr << '\n';
                Snapshot ss = Snapshot(false).boundInfo(true);
                { // block scope for logger
                    auto logger = LOG_ERROR();
                    logger << "[ErrorSnapshot] You tried to upload buffer data to ";
                    if (func == GLFunctions::NamedBufferData) {
                        auto label = getGLobjectLabel(GL_BUFFER, buffer);
                        logger << "Buffer #" << buffer << ", Label : " << (label.empty() ? "(none)" : label);
                        ss.allVBOInfo(true);
                    } else logger << "the currently bound Buffer.";
                }
                LOG_ERROR() << "[ErrorSnapshot] Check following snapshot to see related info.";
                ss.capture().wait();
            }
            break;
        }
        default: break;
    }
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif

static void fullPostCallback(void* ret, const char* name, GLADapiproc apiproc, int len_args, ...) {
    (void)ret; (void)apiproc; (void)len_args;
    const GLenum err = glad_glGetError();

    if (err != GL_NO_ERROR) {
        const ErrorHash hash = hashError(err, name, getCalledGLfunctionName());
        const ErrorReport report = logErrorOccurrence(hash, g_gladCallbackMap);

        if (report.count == 0) return; // Multiple occurrence - accumulating.
        { // block scope for logger
            auto logger = LOG_ERROR();
            logger << "[GL Error] " << glErrorToString(err) << '(' << err << ")";
            if (report.intervalSec > 0)
                logger << " occurred " << report.count << " times in " << report.intervalSec << " seconds.";
        }
        printStackTrace(*glutil::Logger::errLogger().getOutput(), std::string("In function ") + name);
        va_list args;
        va_start(args, len_args);
        errorSnapshot(err, ret, name, len_args, args);
        LOG_ERROR() << "---- End of \"" << glErrorToString(err) << '(' << err << ')' << " in function " << name << "\"\n\n";
        
        return; // If error occurred, there's no use of traking or labeling the invalid object
    }

    setGladDebugCallbacks(GladDebugCallbacksMode::errorCheck);
    
    va_list args;
    va_start(args, len_args);
    va_list args_copy1;
    va_copy(args_copy1, args);
    va_list args_copy2;
    va_copy(args_copy2, args);
    trackGLFunctions(ret, name, len_args, args_copy1);
    autoLabelGLObjects(ret, name, len_args, args_copy2);
    autoPostInspector(ret, name, len_args, args);
    va_end(args_copy2);
    va_end(args_copy1);
    va_end(args);

    setGladDebugCallbacks(GladDebugCallbacksMode::full);
}
#endif
} // namespace callbacks

// Internal state; only exposed through setDebugCallbackSeverityThreshold().
static GLenum debugCallbackSeverityThreshold = GL_DEBUG_SEVERITY_LOW;
void setDebugCallbackSeverityThreshold(GLenum severityThreshold) { debugCallbackSeverityThreshold = severityThreshold; }
#if defined(GDM_HAS_GLEW) || defined(GDM_HAS_GLAD)
// Maps a GL debug severity to an ordered rank: HIGH > MEDIUM > LOW > NOTIFICATION.
// Unknown severities return -1 so they are never filtered out.
static constexpr int severityRank(GLenum severity) {
    switch (severity) {
        case GL_DEBUG_SEVERITY_NOTIFICATION: return 0;
        case GL_DEBUG_SEVERITY_LOW: return 1;
        case GL_DEBUG_SEVERITY_MEDIUM: return 2;
        case GL_DEBUG_SEVERITY_HIGH: return 3;
        default: return -1;
    }
}
static bool severityThresholdCheck(GLenum severity) {
    return severityRank(severity) < severityRank(debugCallbackSeverityThreshold);
}
static void printDebugType(std::ostream& os, GLenum type) {
    switch (type) {
        case GL_DEBUG_TYPE_ERROR: os << "ERROR"; break;
        case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: os << "DEPRECATED_BEHAVIOR"; break;
        case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: os << "UNDEFINED_BEHAVIOR"; break;
        case GL_DEBUG_TYPE_PORTABILITY: os << "PORTABILITY"; break;
        case GL_DEBUG_TYPE_PERFORMANCE: os << "PERFORMANCE"; break;
        case GL_DEBUG_TYPE_MARKER: os << "MARKER"; break;
        case GL_DEBUG_TYPE_PUSH_GROUP: os << "PUSH_GROUP"; break;
        case GL_DEBUG_TYPE_POP_GROUP: os << "POP_GROUP"; break;
        case GL_DEBUG_TYPE_OTHER: os << "OTHER"; break;
        default: os << "unknown type (" << type << ')'; break;
    }
}
static void printDebugSeverity(std::ostream& os, GLenum severity) {
    switch (severity) {
        case GL_DEBUG_SEVERITY_LOW: os << "LOW"; break;
        case GL_DEBUG_SEVERITY_MEDIUM: os << "MEDIUM"; break;
        case GL_DEBUG_SEVERITY_HIGH: os << "HIGH"; break;
        case GL_DEBUG_SEVERITY_NOTIFICATION: os << "NOTIFICATION"; break;
        default: os << "unknown severity (" << severity << ')'; break;
    }
}
static void noopDebugMessageCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length,
                                 const GLchar* message, const void* userParam) {
    (void)source; (void)type; (void)id; (void)severity; (void)length; (void)message; (void)length; (void)userParam;
}
static void debugMessageCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length,
                                 const GLchar* message, const void* userParam) {
    (void)length;
    (void)userParam;

    if (severityThresholdCheck(severity)) return;

    // compute hash based on stable identifiers; the message tells apart drivers that reuse one id
    // for different messages (e.g. NVIDIA uses the GL error code as the id)
    const ErrorHash hash = hashError(id, source, type, severity, message);
    const ErrorReport report = logErrorOccurrence(hash, g_glDebugMessageMap);

    // still accumulating -> skip logging
    if (report.count == 0) return;

    std::ostringstream ss;
    ss << "OpenGL debug message (";
    printDebugType(ss, type);
    ss << ", ";
    printDebugSeverity(ss, severity);
    ss << ")\n";
    if (report.intervalSec > 0) ss << "[Aggregated] Same error have been occurred " << report.count << " times in " << report.intervalSec << " seconds.\n";
    ss << "---------------------gldebugCallback-start----------------\n";
    ss << "Message: " << message << '\n';
    ss << "ID: " << id << '\n';
    ss << "Source: ";
    switch (source) {
        case GL_DEBUG_SOURCE_API: ss << "API"; break;
        case GL_DEBUG_SOURCE_WINDOW_SYSTEM: ss << "WINDOW_SYSTEM"; break;
        case GL_DEBUG_SOURCE_SHADER_COMPILER: ss << "SHADER_COMPILER"; break;
        case GL_DEBUG_SOURCE_THIRD_PARTY: ss << "THIRD_PARTY"; break;
        case GL_DEBUG_SOURCE_APPLICATION: ss << "APPLICATION"; break;
        case GL_DEBUG_SOURCE_OTHER: ss << "OTHER"; break;
        default: ss << "unknown source (" << source << ')'; break;
    }
    ss << '\n';
    ss << "Type: ";
    printDebugType(ss, type);
    ss << '\n';
    ss << "Severity: ";
    printDebugSeverity(ss, severity);
    ss << '\n';
    ss << "---------------------gldebugCallback-end------------------";

    // Log level follows the type, which KHR_debug defines consistently across drivers;
    // severity does not (e.g. Mesa reports GLSL warnings as HIGH and driver errors as MEDIUM).
    if (type == GL_DEBUG_TYPE_ERROR || type == GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR)
        LOG_ERROR() << ss.str();
    else if (severityRank(severity) >= severityRank(GL_DEBUG_SEVERITY_MEDIUM))
        LOG_WARNING() << ss.str();
    else
        LOG_INFO() << ss.str();
}
#endif

static GladDebugCallbacksMode current = GladDebugCallbacksMode::noop;
GladDebugCallbacksMode setGladDebugCallbacks(GladDebugCallbacksMode mode) {
    (void)mode; // suppress unused warning if GLAD hooks are not available
    GladDebugCallbacksMode ret = current;
#if defined(GDM_HAS_GLAD) && defined(GLAD_OPTION_GL_DEBUG)
    if (mode == GladDebugCallbacksMode::noop) {
        gladSetGLPreCallback(callbacks::noopPreCallback);
        gladSetGLPostCallback(callbacks::noopPostCallback);
    } else if (mode == GladDebugCallbacksMode::errorCheck) {
        gladSetGLPreCallback(callbacks::noopPreCallback);
        gladSetGLPostCallback(callbacks::checkGLErrorPostCallback);
    } else if (mode == GladDebugCallbacksMode::full) {
        gladSetGLPreCallback(callbacks::autoPreInspector);
        gladSetGLPostCallback(callbacks::fullPostCallback);
    } else {
        LOG_ERROR() << "Unknown GladDebugCallbacksMode: " << mode;
    }
    current = mode;
#endif
    return ret;
}

static void initGladCallbacks() {
    setGladDebugCallbacks(GladDebugCallbacksMode::full);
}

static bool initOpenGLDebugExtension() {
    // suppress unused warning if glDebugMessageCallback is not available
    (void)&noopDebugMessageCallback;

    const GL_KHR_DebugSupport support = isGL_KHR_debugSupported();
    if (!support.compiledIn) return false;
    
// this guard is needed in case the glDebugMessageCallback does not exist.
#if defined(GL_VERSION_4_3) || defined(GL_KHR_debug)
    if (support) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(debugMessageCallback, nullptr);
        return true;
    } else {
        return false;
    }
#endif
}

void initDebugCallbacks() {
    initOpenGLDebugExtension();
    initGladCallbacks();
}

void disableDebugCallbacks(bool disable) {
    (void)disable; // suppress unused warning if GLAD hooks are not available
#if defined(GDM_HAS_GLAD) && defined(GLAD_OPTION_GL_DEBUG)
    if (disable) {
        LOG_INFO() << "Disabling GLAD/OpenGL debug callbacks.";
        
        setGladDebugCallbacks(GladDebugCallbacksMode::noop);

        if (!isGL_KHR_debugSupported()) return;

// this guard is needed in case the glDebugMessageCallback does not exist.
    #if defined(GL_VERSION_4_3) || defined(GL_KHR_debug)
        // disable OpenGL debug output
        glDebugMessageCallback(noopDebugMessageCallback, nullptr);
        glDisable(GL_DEBUG_OUTPUT);
        glDisable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    #endif

    } else initDebugCallbacks();

#else
    LOG_INFO() << "GLAD post callback support is not available in this build.";
#endif
}

} // namespace glutil
#endif