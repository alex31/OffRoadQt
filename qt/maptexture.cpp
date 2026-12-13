// SPDX-License-Identifier: GPL-3.0-or-later
#define GL_GLEXT_PROTOTYPES
#include "maptexture.h"
#include <GL/gl.h>
#include <QVersionNumber>

namespace offroad {
namespace {
// Les sommets sont constants. Le zoom et le déplacement ne changent que les
// coordonnées du centre et les demi-dimensions dans l’espace normalisé OpenGL.
constexpr const char *vertex = R"(#version 150
uniform vec4 placement;
out vec2 uv;
const vec2 corners[6] = vec2[6](
    vec2(0,0), vec2(1,0), vec2(0,1),
    vec2(0,1), vec2(1,0), vec2(1,1)
);
void main() {
    uv = corners[gl_VertexID];
    gl_Position = vec4(placement.xy + (uv * 2.0 - 1.0) * placement.zw, 0.0, 1.0);
}
)";

constexpr const char *fragment = R"(#version 150
uniform sampler2D source;
uniform float opacity;
in vec2 uv;
out vec4 color;
void main() {
    color = texture(source, uv) * opacity;
}
)";

QString attach(GLuint program, GLenum kind, const char *source) {
    const GLuint shader = glCreateShader(kind);
    if (!shader)
        return "Impossible de créer le shader OpenGL.";
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        glDeleteShader(shader);
        return "Compilation du shader OpenGL impossible · " + QString::fromUtf8(log);
    }
    glAttachShader(program, shader);
    glDeleteShader(shader);
    return {};
}

QString check(const char *action) {
    auto code = glGetError();
    if (code == GL_NO_ERROR)
        return {};
    return QString("%1 (OpenGL 0x%2)").arg(QString::fromUtf8(action)).arg(code, 0, 16);
}
} // namespace

QString MapTexture::initialize() {
    if (program)
        return {};
    auto version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    if (!version || QVersionNumber::fromString(QString::fromLatin1(version)) < QVersionNumber(3, 2))
        return "La carte nécessite un contexte OpenGL 3.2 ou ultérieur.";
    program = glCreateProgram();
    if (!program)
        return "Impossible de créer le programme OpenGL de la carte.";
    QString error = attach(program, GL_VERTEX_SHADER, vertex);
    if (error.isEmpty())
        error = attach(program, GL_FRAGMENT_SHADER, fragment);
    if (!error.isEmpty()) {
        release();
        return error;
    }
    glLinkProgram(program);
    GLint success = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (!success) {
        char log[1024]{};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        release();
        return "Édition des liens du programme OpenGL impossible · " + QString::fromUtf8(log);
    }
    placement = glGetUniformLocation(program, "placement");
    alpha = glGetUniformLocation(program, "opacity");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "source"), 0);
    glUseProgram(0);
    glGenVertexArrays(1, &vao);
    glActiveTexture(GL_TEXTURE0);
    for (auto &layer : layers) {
        glGenTextures(1, &layer.texture);
        glBindTexture(GL_TEXTURE_2D, layer.texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    error = check("Initialisation des textures impossible");
    if (!error.isEmpty())
        release();
    return error;
}

void MapTexture::release() {
    for (auto &layer : layers) {
        if (layer.texture)
            glDeleteTextures(1, &layer.texture);
        layer = {};
    }
    if (vao)
        glDeleteVertexArrays(1, &vao);
    if (program)
        glDeleteProgram(program);
    vao = program = 0;
    uploads = 0;
}

QString MapTexture::paint(const View &camera, const MapImage &frame, qint64 keep, float opacity) {
    const QImage &image = frame.image;
    if (image.isNull() || opacity <= 0)
        return {};
    const double ratio = std::exp2(camera.zoom - frame.view.zoom);
    const auto center = camera.screen(frame.view.center);
    const auto half = frame.view.middle() * ratio;
    if (!QRectF(center - half, center + half).intersects(QRectF(QPointF(), camera.size)))
        return {};
    // Garder en tête la couche utilisée en dernier. Sur un défaut de cache,
    // remplacer la plus ancienne, sauf si l’autre couche doit encore la lire.
    const auto key = image.cacheKey();
    if (layers[0].key != key && (layers[1].key == key || !keep || layers[1].key != keep))
        std::swap(layers[0], layers[1]);
    Layer &layer = layers[0];
    glBindTexture(GL_TEXTURE_2D, layer.texture);
    if (layer.key != key) {
        if (image.format() != QImage::Format_ARGB32_Premultiplied && image.format() != QImage::Format_RGB32)
            return "Format de texture de carte incompatible.";
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, image.bytesPerLine() / 4);
        if (layer.size == image.size())
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image.width(), image.height(), GL_BGRA,
                            GL_UNSIGNED_INT_8_8_8_8_REV, image.constBits());
        else
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0, GL_BGRA,
                         GL_UNSIGNED_INT_8_8_8_8_REV, image.constBits());
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        auto error = check("Chargement de la texture de carte impossible");
        if (!error.isEmpty())
            return error;
        layer.key = key;
        layer.size = image.size();
        ++uploads;
    }
    const auto middle = camera.middle();
    glUniform4f(placement, center.x() / middle.x() - 1., 1. - center.y() / middle.y(), half.x() / middle.x(),
                -half.y() / middle.y());
    glUniform1f(alpha, std::clamp(opacity, 0.f, 1.f));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    return {};
}

QString MapTexture::draw(const View &camera, const MapImage &base, const MapImage &detail, float opacity) {
    if (!program)
        return "Le programme OpenGL de la carte n’est pas initialisé.";
    if (camera.size.isEmpty())
        return "Taille de la vue OpenGL invalide.";
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(243.f / 255, 242.f / 255, 233.f / 255, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(vao);
    glUseProgram(program);
    glActiveTexture(GL_TEXTURE0);
    QString error = paint(camera, base, detail.image.cacheKey(), 1.f);
    if (error.isEmpty())
        error = paint(camera, detail, base.image.cacheKey(), opacity);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    return error.isEmpty() ? check("Affichage de la carte impossible") : error;
}
} // namespace offroad
