// SPDX-License-Identifier: GPL-2.0-or-later
// Renders a test desktop through a RetroArch preset on a headless EGL context
// (Mesa llvmpipe works), the same way the KWin effect does, and checks that the
// GL state survives the call.
//
//   slangtest <preset.slangp> <out.png> [pixel size] [input.png]
// Set SLANGTEST_GLES=1 to use an OpenGL ES 3 context, which is what KWin uses.
#include "../src/retroarch.h"

#include <epoxy/egl.h>
#include <epoxy/gl.h>

#include <QElapsedTimer>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>

#include <cstdio>

namespace
{

QImage testDesktop(const QSize &size)
{
    QImage image(size, QImage::Format_RGBA8888);
    image.fill(QColor(30, 60, 120));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    // A terminal window.
    const QRect term(size.width() / 8, size.height() / 6, size.width() / 2, size.height() / 2);
    p.fillRect(term.adjusted(0, -28, 0, 0), QColor(60, 60, 64));
    p.fillRect(term, QColor(20, 20, 22));
    QFont font(QStringLiteral("DejaVu Sans Mono"));
    font.setPixelSize(std::max(10, size.height() / 40));
    p.setFont(font);
    p.setPen(QColor(120, 230, 140));
    const char *lines[] = {"$ cmake --build build", "[100%] Built target kwin_effect_crt", "$ crt-glass shader crt-guest-advanced", "Shader: crt-guest-advanced"};
    int y = term.top() + font.pixelSize() * 2;
    for (const char *line : lines) {
        p.drawText(term.left() + 16, y, QString::fromLatin1(line));
        y += font.pixelSize() * 3 / 2;
    }
    // Colour bars and a marker for orientation.
    const QColor bars[] = {Qt::white, Qt::yellow, Qt::cyan, Qt::green, Qt::magenta, Qt::red, Qt::blue};
    const int bw = size.width() / 4 / 7;
    for (int i = 0; i < 7; ++i) {
        p.fillRect(size.width() * 2 / 3 + i * bw, size.height() / 5, bw, size.height() / 3, bars[i]);
    }
    font.setPixelSize(size.height() / 12);
    font.setBold(true);
    p.setFont(font);
    p.setPen(Qt::white);
    p.drawText(QRect(0, 0, size.width(), size.height() / 6), Qt::AlignCenter, QStringLiteral("TOP"));
    // Panel.
    p.fillRect(0, size.height() - size.height() / 18, size.width(), size.height() / 18, QColor(15, 15, 20));
    return image;
}

GLuint makeTexture(const QSize &size, const void *pixels)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size.width(), size.height());
    if (pixels) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

bool makeContext()
{
    EGLDisplay display = eglGetPlatformDisplayEXT(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) {
        return false;
    }
    if (qEnvironmentVariableIntValue("SLANGTEST_GLES")) {
        // Like KWin: ask for ES 2 and take whatever newer version the driver gives.
        const EGLint attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        if (!eglBindAPI(EGL_OPENGL_ES_API)) {
            return false;
        }
        EGLContext context = eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attribs);
        return context != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
    }
    if (!eglBindAPI(EGL_OPENGL_API)) {
        return false;
    }
    // Ask for 4.5 first, like KWin gets on Mesa, then fall back to 3.3.
    for (const EGLint minor : {5, 3}) {
        const EGLint major = minor == 5 ? 4 : 3;
        const EGLint attribs[] = {EGL_CONTEXT_MAJOR_VERSION, major, EGL_CONTEXT_MINOR_VERSION, minor,
                                  EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
        EGLContext context = eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attribs);
        if (context != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
            return true;
        }
    }
    return false;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <preset.slangp> <out.png> [pixel size] [input.png]\n", argv[0]);
        return 2;
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    const QString presetPath = QString::fromLocal8Bit(argv[1]);
    const int pixelSize = argc > 3 ? std::max(1, atoi(argv[3])) : 1;
    const QSize outputSize(1280, 720);

    QString error;
    if (!CrtGlass::SlangChain::runtimeAvailable(&error)) {
        fprintf(stderr, "librashader: %s\n", qPrintable(error));
        return 1;
    }
    if (!makeContext()) {
        fprintf(stderr, "could not create an EGL OpenGL context\n");
        return 1;
    }
    printf("GL: %s / %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    QImage desktop = argc > 4 ? QImage(QString::fromLocal8Bit(argv[4])) : testDesktop(outputSize);
    desktop = desktop.scaled(outputSize / pixelSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .convertToFormat(QImage::Format_RGBA8888);
    // KWin's offscreen textures are bottom-up, like any GL framebuffer.
    const QImage uploaded = desktop.flipped(Qt::Vertical);
    const GLuint input = makeTexture(uploaded.size(), uploaded.constBits());
    const GLuint output = makeTexture(outputSize, nullptr);

    // Some state KWin relies on, to check that it survives.
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    const GLuint marker = makeTexture(QSize(4, 4), nullptr);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, marker);
    glEnable(GL_BLEND);

    QElapsedTimer timer;
    timer.start();
    auto chain = CrtGlass::SlangChain::create(presetPath, &error);
    if (!chain) {
        fprintf(stderr, "create failed: %s\n", qPrintable(error));
        return 1;
    }
    printf("compiled in %lld ms\n", qint64(timer.elapsed()));

    timer.restart();
    const int frames = 3;
    for (int frame = 1; frame <= frames; ++frame) {
        if (!chain->render(input, uploaded.size(), output, outputSize, frame, &error)) {
            fprintf(stderr, "render failed: %s\n", qPrintable(error));
            return 1;
        }
    }
    glFinish();
    printf("%.1f ms per frame (software rendering)\n", double(timer.elapsed()) / frames);

    GLint boundVao = 0, boundTexture = 0, program = -1;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &boundVao);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &boundTexture);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    const bool stateOk = GLuint(boundVao) == vao && GLuint(boundTexture) == marker && program == 0 && glIsEnabled(GL_BLEND);
    printf("GL state restored: %s\n", stateOk ? "yes" : "NO");

    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, output, 0);
    QImage result(outputSize, QImage::Format_RGBA8888);
    glReadPixels(0, 0, outputSize.width(), outputSize.height(), GL_RGBA, GL_UNSIGNED_BYTE, result.bits());
    result = result.flipped(Qt::Vertical);
    result.save(QString::fromLocal8Bit(argv[2]));
    desktop.save(QString::fromLocal8Bit(argv[2]).replace(QLatin1String(".png"), QLatin1String("-input.png")));

    chain.reset();
    return stateOk ? 0 : 1;
}
