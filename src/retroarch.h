// SPDX-License-Identifier: GPL-2.0-or-later
// Runs RetroArch "slang" shader presets (.slangp) through librashader.
// librashader is loaded at runtime, so it stays an optional dependency, and this
// file has no KWin dependency so it can be tested on its own.
#pragma once

#include <QSize>
#include <QString>

#include <cstdint>
#include <memory>

namespace CrtGlass
{

class SlangChain
{
public:
    ~SlangChain();
    SlangChain(const SlangChain &) = delete;
    SlangChain &operator=(const SlangChain &) = delete;

    // Whether librashader can be loaded and has a compatible ABI.
    static bool runtimeAvailable(QString *error = nullptr);

    // Parses a preset without compiling it, so no GL context is needed.
    static bool validatePreset(const QString &presetPath, QString *error = nullptr);

    // Loads and compiles a preset for the current OpenGL context (desktop GL 3.3+).
    // Compiling a large preset can take a moment.
    static std::unique_ptr<SlangChain> create(const QString &presetPath, QString *error = nullptr);

    // Renders the GL_RGBA8 texture `input` into the GL_RGBA8 texture `output`.
    // The GL state librashader touches is saved and restored around the call.
    bool render(unsigned input, const QSize &inputSize, unsigned output, const QSize &outputSize, uint64_t frame, QString *error = nullptr);

private:
    SlangChain() = default;

    void *m_chain = nullptr; // libra_gl_filter_chain_t
};

} // namespace CrtGlass
