// SPDX-License-Identifier: GPL-2.0-or-later
#include "retroarch.h"

#define LIBRA_RUNTIME_OPENGL
#include "../third_party/librashader/librashader.h"

#include <epoxy/egl.h>
#include <epoxy/gl.h>

#include <dlfcn.h>

#include <array>

namespace CrtGlass
{

namespace
{

// The few librashader entry points we use, resolved with dlsym.
struct Api
{
    bool loaded = false;
    QString error;

    decltype(&libra_instance_abi_version) abiVersion = nullptr;
    decltype(&libra_instance_api_version) apiVersion = nullptr;
    decltype(&libra_error_write) errorWrite = nullptr;
    decltype(&libra_error_free_string) errorFreeString = nullptr;
    decltype(&libra_error_free) errorFree = nullptr;
    decltype(&libra_preset_create) presetCreate = nullptr;
    decltype(&libra_preset_free) presetFree = nullptr;
    decltype(&libra_gl_filter_chain_create) chainCreate = nullptr;
    decltype(&libra_gl_filter_chain_frame) chainFrame = nullptr;
    decltype(&libra_gl_filter_chain_free) chainFree = nullptr;
};

template<typename T>
bool resolve(void *lib, const char *name, T &target)
{
    target = reinterpret_cast<T>(dlsym(lib, name));
    return target != nullptr;
}

const Api &api()
{
    static const Api instance = [] {
        Api a;
        void *lib = nullptr;
        // Arch and most distros ship an unversioned librashader.so in the runtime package.
        for (const char *name : {"librashader.so", "librashader.so.0", "librashader.so.1"}) {
            lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (lib) {
                break;
            }
        }
        if (!lib) {
            a.error = QStringLiteral("librashader is not installed");
            return a;
        }
        const bool ok = resolve(lib, "libra_instance_abi_version", a.abiVersion)
            && resolve(lib, "libra_instance_api_version", a.apiVersion)
            && resolve(lib, "libra_error_write", a.errorWrite)
            && resolve(lib, "libra_error_free_string", a.errorFreeString)
            && resolve(lib, "libra_error_free", a.errorFree)
            && resolve(lib, "libra_preset_create", a.presetCreate)
            && resolve(lib, "libra_preset_free", a.presetFree)
            && resolve(lib, "libra_gl_filter_chain_create", a.chainCreate)
            && resolve(lib, "libra_gl_filter_chain_frame", a.chainFrame)
            && resolve(lib, "libra_gl_filter_chain_free", a.chainFree);
        if (!ok) {
            a.error = QStringLiteral("librashader was built without OpenGL support");
            return a;
        }
        if (a.abiVersion() != LIBRASHADER_CURRENT_ABI || a.apiVersion() < LIBRASHADER_CURRENT_VERSION) {
            a.error = QStringLiteral("unsupported librashader version (ABI %1, API %2; need ABI %3, API %4+)")
                          .arg(a.abiVersion())
                          .arg(a.apiVersion())
                          .arg(LIBRASHADER_CURRENT_ABI)
                          .arg(LIBRASHADER_CURRENT_VERSION);
            return a;
        }
        a.loaded = true;
        return a;
    }();
    return instance;
}

// Turns a librashader error into a message and frees it.
QString takeError(libra_error_t error)
{
    const Api &a = api();
    QString message = QStringLiteral("unknown librashader error");
    char *text = nullptr;
    if (a.errorWrite(error, &text) == 0 && text) {
        message = QString::fromUtf8(text).trimmed();
        a.errorFreeString(&text);
    }
    a.errorFree(&error);
    return message;
}

const void *glLoader(const char *name)
{
    return reinterpret_cast<const void *>(eglGetProcAddress(name));
}

// librashader binds its own programs, vertex arrays, framebuffers, textures and
// samplers. KWin caches some of that state, so put back everything it may touch.
class GlStateGuard
{
public:
    GlStateGuard()
    {
        glGetIntegerv(GL_ACTIVE_TEXTURE, &m_activeTexture);
        for (int unit = 0; unit < kUnits; ++unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_textures[unit]);
            glGetIntegerv(GL_SAMPLER_BINDING, &m_samplers[unit]);
        }
        glGetIntegerv(GL_CURRENT_PROGRAM, &m_program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vertexArray);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &m_arrayBuffer);
        glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &m_uniformBuffer);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &m_unpackBuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_drawFramebuffer);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_readFramebuffer);
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &m_renderbuffer);
        glGetIntegerv(GL_VIEWPORT, m_viewport.data());
        glGetIntegerv(GL_SCISSOR_BOX, m_scissor.data());
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &m_unpackAlignment);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &m_unpackRowLength);
        glGetIntegerv(GL_BLEND_SRC_RGB, &m_blend[0]);
        glGetIntegerv(GL_BLEND_DST_RGB, &m_blend[1]);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_blend[2]);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &m_blend[3]);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &m_blendEquation[0]);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &m_blendEquation[1]);
        glGetBooleanv(GL_COLOR_WRITEMASK, m_colorMask.data());
        // GL_FRAMEBUFFER_SRGB only exists on desktop OpenGL; KWin itself uses OpenGL ES.
        m_capCount = epoxy_is_desktop_gl() ? kCaps.size() : kCaps.size() - 1;
        for (size_t i = 0; i < m_capCount; ++i) {
            m_capEnabled[i] = glIsEnabled(kCaps[i]);
        }
    }

    ~GlStateGuard()
    {
        for (int unit = 0; unit < kUnits; ++unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, m_textures[unit]);
            glBindSampler(unit, m_samplers[unit]);
        }
        glActiveTexture(m_activeTexture);
        glUseProgram(m_program);
        glBindVertexArray(m_vertexArray);
        glBindBuffer(GL_ARRAY_BUFFER, m_arrayBuffer);
        glBindBuffer(GL_UNIFORM_BUFFER, m_uniformBuffer);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_unpackBuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFramebuffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_readFramebuffer);
        glBindRenderbuffer(GL_RENDERBUFFER, m_renderbuffer);
        glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
        glScissor(m_scissor[0], m_scissor[1], m_scissor[2], m_scissor[3]);
        glPixelStorei(GL_UNPACK_ALIGNMENT, m_unpackAlignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, m_unpackRowLength);
        glBlendFuncSeparate(m_blend[0], m_blend[1], m_blend[2], m_blend[3]);
        glBlendEquationSeparate(m_blendEquation[0], m_blendEquation[1]);
        glColorMask(m_colorMask[0], m_colorMask[1], m_colorMask[2], m_colorMask[3]);
        for (size_t i = 0; i < m_capCount; ++i) {
            if (m_capEnabled[i]) {
                glEnable(kCaps[i]);
            } else {
                glDisable(kCaps[i]);
            }
        }
    }

private:
    static constexpr int kUnits = 16;
    static constexpr std::array<GLenum, 6> kCaps{GL_BLEND, GL_SCISSOR_TEST, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_FRAMEBUFFER_SRGB};

    GLint m_activeTexture = 0;
    std::array<GLint, kUnits> m_textures{};
    std::array<GLint, kUnits> m_samplers{};
    GLint m_program = 0;
    GLint m_vertexArray = 0;
    GLint m_arrayBuffer = 0;
    GLint m_uniformBuffer = 0;
    GLint m_unpackBuffer = 0;
    GLint m_drawFramebuffer = 0;
    GLint m_readFramebuffer = 0;
    GLint m_renderbuffer = 0;
    std::array<GLint, 4> m_viewport{};
    std::array<GLint, 4> m_scissor{};
    GLint m_unpackAlignment = 4;
    GLint m_unpackRowLength = 0;
    std::array<GLint, 4> m_blend{};
    std::array<GLint, 2> m_blendEquation{};
    std::array<GLboolean, 4> m_colorMask{};
    std::array<GLboolean, kCaps.size()> m_capEnabled{};
    size_t m_capCount = 0;
};

} // namespace

SlangChain::~SlangChain()
{
    if (m_chain) {
        auto chain = static_cast<libra_gl_filter_chain_t>(m_chain);
        GlStateGuard guard;
        if (libra_error_t error = api().chainFree(&chain)) {
            takeError(error);
        }
    }
}

bool SlangChain::runtimeAvailable(QString *error)
{
    const Api &a = api();
    if (!a.loaded && error) {
        *error = a.error;
    }
    return a.loaded;
}

bool SlangChain::validatePreset(const QString &presetPath, QString *error)
{
    if (!runtimeAvailable(error)) {
        return false;
    }
    libra_shader_preset_t preset = nullptr;
    if (libra_error_t e = api().presetCreate(presetPath.toUtf8().constData(), &preset)) {
        if (error) {
            *error = takeError(e);
        } else {
            takeError(e);
        }
        return false;
    }
    api().presetFree(&preset);
    return true;
}

std::unique_ptr<SlangChain> SlangChain::create(const QString &presetPath, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return std::unique_ptr<SlangChain>();
    };
    if (!runtimeAvailable(error)) {
        return {};
    }
    // KWin renders with OpenGL ES 3.x on Wayland; desktop GL is what other hosts use.
    const bool desktop = epoxy_is_desktop_gl();
    if (desktop ? epoxy_gl_version() < 33 : epoxy_gl_version() < 30) {
        return fail(QStringLiteral("RetroArch shaders need OpenGL 3.3 or OpenGL ES 3.0 (have %1 %2.%3)")
                        .arg(desktop ? QStringLiteral("OpenGL") : QStringLiteral("OpenGL ES"))
                        .arg(epoxy_gl_version() / 10)
                        .arg(epoxy_gl_version() % 10));
    }

    libra_shader_preset_t preset = nullptr;
    if (libra_error_t e = api().presetCreate(presetPath.toUtf8().constData(), &preset)) {
        return fail(takeError(e));
    }

    filter_chain_gl_opt_t options{};
    options.version = LIBRASHADER_CURRENT_VERSION;
    // 0 lets librashader pick the GLSL dialect from the context: "300 es" and up on
    // OpenGL ES, the matching core version on desktop GL.
    options.glsl_version = 0;
    // DSA is needed for librashader's shader cache, which makes later loads fast.
    // It is desktop-only.
    options.use_dsa = desktop && epoxy_gl_version() >= 45;
    options.force_no_mipmaps = false;
    options.disable_cache = false;

    libra_gl_filter_chain_t chain = nullptr;
    libra_error_t e = nullptr;
    {
        GlStateGuard guard;
        // Consumes the preset.
        e = api().chainCreate(&preset, &glLoader, &options, &chain);
    }
    if (e) {
        return fail(takeError(e));
    }

    std::unique_ptr<SlangChain> result(new SlangChain);
    result->m_chain = chain;
    return result;
}

bool SlangChain::render(unsigned input, const QSize &inputSize, unsigned output, const QSize &outputSize, uint64_t frame, QString *error)
{
    auto chain = static_cast<libra_gl_filter_chain_t>(m_chain);
    const libra_image_gl_t source{input, GL_RGBA8, uint32_t(inputSize.width()), uint32_t(inputSize.height())};
    const libra_image_gl_t target{output, GL_RGBA8, uint32_t(outputSize.width()), uint32_t(outputSize.height())};
    const libra_viewport_t viewport{0.0f, 0.0f, uint32_t(outputSize.width()), uint32_t(outputSize.height())};

    frame_gl_opt_t options{};
    options.version = LIBRASHADER_CURRENT_VERSION;
    options.frame_direction = 1;
    options.total_subframes = 1;
    options.current_subframe = 1;
    options.frames_per_second = 60.0f;
    options.brightness_nits = 200.0f;

    libra_error_t e = nullptr;
    {
        GlStateGuard guard;
        e = api().chainFrame(&chain, size_t(frame), source, target, &viewport, nullptr, &options);
    }
    m_chain = chain;
    if (e) {
        const QString message = takeError(e);
        if (error) {
            *error = message;
        }
        return false;
    }
    return true;
}

} // namespace CrtGlass
