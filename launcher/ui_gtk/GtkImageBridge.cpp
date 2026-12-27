// SPDX-License-Identifier: GPL-3.0-only
#include "GtkImageBridge.h"

#include "Application.h"
#include "icons/IconList.h"

#include <QFile>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <qrencode.h>
#include <vector>

namespace PrismGtk {

namespace {

struct Vec3 {
    float x, y, z;
};

Vec3 rotateYX(const Vec3& v, float yawRad, float pitchRad)
{
    const float cy = std::cos(yawRad);
    const float sy = std::sin(yawRad);
    const float cp = std::cos(pitchRad);
    const float sp = std::sin(pitchRad);

    // Yaw around Y
    float x1 = v.x * cy + v.z * sy;
    float y1 = v.y;
    float z1 = -v.x * sy + v.z * cy;

    // Pitch around X
    float x2 = x1;
    float y2 = y1 * cp - z1 * sp;
    float z2 = y1 * sp + z1 * cp;
    return { x2, y2, z2 };
}

QImage normalizeMinecraftSkin(const QByteArray& pngData)
{
    QImage skin;
    if (!pngData.isEmpty()) {
        skin.loadFromData(pngData, "PNG");
    }
    if (skin.isNull() || skin.width() < 64 || (skin.height() != 32 && skin.height() != 64)) {
        // Synthesize a clean classic Steve-inspired fallback texture
        skin = QImage(64, 64, QImage::Format_RGBA8888);
        skin.fill(Qt::transparent);
        QPainter p(&skin);
        // Head skin tone
        p.fillRect(0, 0, 32, 16, QColor(0xC6, 0x96, 0x74));
        // Hair top & sides
        p.fillRect(8, 0, 8, 8, QColor(0x3B, 0x26, 0x16));
        p.fillRect(8, 8, 8, 2, QColor(0x3B, 0x26, 0x16));
        p.fillRect(0, 8, 8, 3, QColor(0x3B, 0x26, 0x16));
        p.fillRect(16, 8, 8, 3, QColor(0x3B, 0x26, 0x16));
        p.fillRect(24, 8, 8, 5, QColor(0x3B, 0x26, 0x16));
        // Eyes
        p.fillRect(9, 11, 1, 1, QColor(0xFF, 0xFF, 0xFF));
        p.fillRect(10, 11, 1, 1, QColor(0x49, 0x46, 0x97));
        p.fillRect(13, 11, 1, 1, QColor(0x49, 0x46, 0x97));
        p.fillRect(14, 11, 1, 1, QColor(0xFF, 0xFF, 0xFF));
        // Nose & mouth
        p.fillRect(11, 12, 2, 1, QColor(0xA6, 0x76, 0x58));
        p.fillRect(10, 13, 4, 2, QColor(0x7B, 0x4E, 0x35));
        // Torso (teal shirt)
        p.fillRect(16, 16, 24, 16, QColor(0x28, 0x9C, 0xA8));
        p.fillRect(22, 20, 4, 2, QColor(0xC6, 0x96, 0x74));
        // Arms (sleeves + hands)
        p.fillRect(40, 16, 16, 16, QColor(0x28, 0x9C, 0xA8));
        p.fillRect(40, 25, 16, 7, QColor(0xC6, 0x96, 0x74));
        p.fillRect(32, 48, 16, 16, QColor(0x28, 0x9C, 0xA8));
        p.fillRect(32, 57, 16, 7, QColor(0xC6, 0x96, 0x74));
        return skin;
    }

    skin = skin.convertToFormat(QImage::Format_RGBA8888);
    if (skin.height() == 32) {
        QImage upgraded(64, 64, QImage::Format_RGBA8888);
        upgraded.fill(Qt::transparent);
        QPainter p(&upgraded);
        p.drawImage(0, 0, skin);
        // Copy right arm to left arm for 64x32 legacy skins
        p.drawImage(32, 48, skin.copy(40, 16, 16, 16).mirrored(true, false));
        skin = upgraded;
    }
    return skin;
}

struct Quad {
    std::array<Vec3, 4> verts;  // TL, TR, BR, BL in model space
    int u0, v0, uw, vh;         // texel rect in 64x64 skin
    float shade;
    bool isOverlay;
};

void addBoxQuads(std::vector<Quad>& quads,
                 float cx,
                 float cy,
                 float cz,
                 float sx,
                 float sy,
                 float sz,
                 int tx,
                 int ty,
                 int tw,
                 int th,
                 int td,
                 bool overlay)
{
    const float x0 = cx - sx * 0.5f;
    const float x1 = cx + sx * 0.5f;
    const float y0 = cy - sy * 0.5f;  // bottom
    const float y1 = cy + sy * 0.5f;  // top
    const float z0 = cz - sz * 0.5f;  // back
    const float z1 = cz + sz * 0.5f;  // front

    // Front (+Z)
    quads.push_back({ { { { x0, y1, z1 }, { x1, y1, z1 }, { x1, y0, z1 }, { x0, y0, z1 } } }, tx + td, ty + td, tw, th, 1.00f, overlay });
    // Top (+Y)
    quads.push_back({ { { { x0, y1, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 } } }, tx + td, ty, tw, td, 1.08f, overlay });
    // Right side (+X, character's left)
    quads.push_back({ { { { x1, y1, z1 }, { x1, y1, z0 }, { x1, y0, z0 }, { x1, y0, z1 } } }, tx + td + tw, ty + td, td, th, 0.78f, overlay });
    // Left side (-X, character's right)
    quads.push_back({ { { { x0, y1, z0 }, { x0, y1, z1 }, { x0, y0, z1 }, { x0, y0, z0 } } }, tx, ty + td, td, th, 0.85f, overlay });
    // Bottom (-Y)
    quads.push_back({ { { { x0, y0, z1 }, { x1, y0, z1 }, { x1, y0, z0 }, { x0, y0, z0 } } }, tx + td + tw, ty, tw, td, 0.65f, overlay });
    // Back (-Z)
    quads.push_back({ { { { x1, y1, z0 }, { x0, y1, z0 }, { x0, y0, z0 }, { x1, y0, z0 } } }, tx + td + tw + td, ty + td, tw, th, 0.72f, overlay });
}

void rasterizeQuad(const Quad& q,
                   const QImage& skin,
                   QImage& out,
                   std::vector<float>& zbuf,
                   float yaw,
                   float pitch,
                   float scale,
                   float cx,
                   float cy)
{
    struct ProjV {
        float x, y, z;
        float u, v;
    };

    const float camDist = 36.0f;
    std::array<ProjV, 4> pv;
    const std::array<std::pair<float, float>, 4> uvs = { { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } } };

    for (int i = 0; i < 4; ++i) {
        Vec3 r = rotateYX(q.verts[i], yaw, pitch);
        float persp = camDist / (camDist - r.z);
        pv[i] = { cx + r.x * scale * persp, cy - r.y * scale * persp, r.z, uvs[i].first, uvs[i].second };
    }

    auto rasterTri = [&](const ProjV& a, const ProjV& b, const ProjV& c) {
        // Backface cull in screen space (Y down)
        float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (area <= 0.001f) {
            return;
        }
        int minX = std::max(0, static_cast<int>(std::floor(std::min({ a.x, b.x, c.x }))));
        int maxX = std::min(out.width() - 1, static_cast<int>(std::ceil(std::max({ a.x, b.x, c.x }))));
        int minY = std::max(0, static_cast<int>(std::floor(std::min({ a.y, b.y, c.y }))));
        int maxY = std::min(out.height() - 1, static_cast<int>(std::ceil(std::max({ a.y, b.y, c.y }))));

        const float invArea = 1.0f / area;
        for (int y = minY; y <= maxY; ++y) {
            uchar* row = out.scanLine(y);
            for (int x = minX; x <= maxX; ++x) {
                float px = x + 0.5f;
                float py = y + 0.5f;
                float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * invArea;
                float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * invArea;
                float w2 = 1.0f - w0 - w1;
                if (w0 < -0.0005f || w1 < -0.0005f || w2 < -0.0005f) {
                    continue;
                }
                float z = w0 * a.z + w1 * b.z + w2 * c.z;
                size_t idx = static_cast<size_t>(y) * static_cast<size_t>(out.width()) + static_cast<size_t>(x);
                if (z <= zbuf[idx]) {
                    continue;
                }
                float u = std::clamp(w0 * a.u + w1 * b.u + w2 * c.u, 0.0f, 0.9999f);
                float v = std::clamp(w0 * a.v + w1 * b.v + w2 * c.v, 0.0f, 0.9999f);

                int tx = std::clamp(q.u0 + static_cast<int>(u * q.uw), 0, skin.width() - 1);
                int ty = std::clamp(q.v0 + static_cast<int>(v * q.vh), 0, skin.height() - 1);
                const uchar* tex = skin.constScanLine(ty) + tx * 4;
                uint8_t ta = tex[3];
                if (q.isOverlay) {
                    if (ta < 16) {
                        continue;
                    }
                } else {
                    ta = 255;
                }

                int sr = std::clamp(static_cast<int>(tex[0] * q.shade), 0, 255);
                int sg = std::clamp(static_cast<int>(tex[1] * q.shade), 0, 255);
                int sb = std::clamp(static_cast<int>(tex[2] * q.shade), 0, 255);

                uchar* dst = row + x * 4;
                if (ta == 255 || dst[3] == 0) {
                    dst[0] = static_cast<uchar>(sr);
                    dst[1] = static_cast<uchar>(sg);
                    dst[2] = static_cast<uchar>(sb);
                    dst[3] = ta;
                    zbuf[idx] = z;
                } else {
                    float aF = ta / 255.0f;
                    dst[0] = static_cast<uchar>(sr * aF + dst[0] * (1.0f - aF));
                    dst[1] = static_cast<uchar>(sg * aF + dst[1] * (1.0f - aF));
                    dst[2] = static_cast<uchar>(sb * aF + dst[2] * (1.0f - aF));
                    dst[3] = static_cast<uchar>(std::min(255, static_cast<int>(ta + dst[3] * (1.0f - aF))));
                    zbuf[idx] = z;
                }
            }
        }
    };

    rasterTri(pv[0], pv[1], pv[2]);
    rasterTri(pv[0], pv[2], pv[3]);
}

}  // namespace

GdkTexture* textureFromQImage(const QImage& image)
{
    if (image.isNull()) {
        return nullptr;
    }
    QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    const size_t stride = static_cast<size_t>(rgba.bytesPerLine());
    const size_t total = stride * static_cast<size_t>(rgba.height());
    GBytes* bytes = g_bytes_new(rgba.constBits(), total);
    GdkTexture* tex = gdk_memory_texture_new(rgba.width(), rgba.height(), GDK_MEMORY_R8G8B8A8, bytes, stride);
    g_bytes_unref(bytes);
    return tex;
}

GdkTexture* textureFromQIcon(const QIcon& icon, int size, int cornerRadius)
{
    if (icon.isNull() || size <= 0) {
        return nullptr;
    }
    QPixmap pm = icon.pixmap(size, size);
    if (pm.isNull()) {
        return nullptr;
    }
    QImage img = pm.toImage().convertToFormat(QImage::Format_RGBA8888);
    if (img.width() != size || img.height() != size) {
        Qt::TransformationMode mode = (img.width() <= 32 && img.height() <= 32) ? Qt::FastTransformation : Qt::SmoothTransformation;
        img = img.scaled(size, size, Qt::KeepAspectRatio, mode);
    }

    QImage canvas(size, size, QImage::Format_RGBA8888);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (cornerRadius > 0) {
        QPainterPath path;
        path.addRoundedRect(QRectF(0, 0, size, size), cornerRadius, cornerRadius);
        painter.setClipPath(path);
    }
    int dx = (size - img.width()) / 2;
    int dy = (size - img.height()) / 2;
    painter.drawImage(dx, dy, img);
    painter.end();

    return textureFromQImage(canvas);
}

namespace {

QImage loadSvgBytesWithPixbuf(const QByteArray& svgBytes, int size)
{
    if (svgBytes.isEmpty() || size <= 0) {
        return {};
    }
    GError* err = nullptr;
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new_with_mime_type("image/svg+xml", &err);
    if (err) {
        g_error_free(err);
        err = nullptr;
    }
    if (!loader) {
        return {};
    }
    gdk_pixbuf_loader_set_size(loader, size, size);
    QImage out;
    if (gdk_pixbuf_loader_write(loader, reinterpret_cast<const guchar*>(svgBytes.constData()),
                                static_cast<gsize>(svgBytes.size()), &err) &&
        gdk_pixbuf_loader_close(loader, &err)) {
        if (GdkPixbuf* pb = gdk_pixbuf_loader_get_pixbuf(loader)) {
            int w = gdk_pixbuf_get_width(pb);
            int h = gdk_pixbuf_get_height(pb);
            int stride = gdk_pixbuf_get_rowstride(pb);
            int nch = gdk_pixbuf_get_n_channels(pb);
            const guchar* pixels = gdk_pixbuf_get_pixels(pb);
            if (w > 0 && h > 0 && (nch == 4 || nch == 3)) {
                out = QImage(w, h, QImage::Format_RGBA8888);
                if (nch == 4) {
                    for (int y = 0; y < h; ++y) {
                        std::memcpy(out.scanLine(y), pixels + y * stride, static_cast<size_t>(w) * 4);
                    }
                } else {
                    for (int y = 0; y < h; ++y) {
                        uchar* dst = out.scanLine(y);
                        const guchar* src = pixels + y * stride;
                        for (int x = 0; x < w; ++x) {
                            dst[x * 4 + 0] = src[x * 3 + 0];
                            dst[x * 4 + 1] = src[x * 3 + 1];
                            dst[x * 4 + 2] = src[x * 3 + 2];
                            dst[x * 4 + 3] = 255;
                        }
                    }
                }
            }
        }
    }
    if (err) {
        g_error_free(err);
    }
    g_object_unref(loader);
    return out;
}

GdkTexture* roundAndWrapImage(QImage img, int size, int cornerRadius)
{
    if (img.isNull() || size <= 0) {
        return nullptr;
    }
    img = img.convertToFormat(QImage::Format_RGBA8888);
    if (img.width() != size || img.height() != size) {
        Qt::TransformationMode mode = (img.width() <= 32 && img.height() <= 32) ? Qt::FastTransformation : Qt::SmoothTransformation;
        img = img.scaled(size, size, Qt::KeepAspectRatio, mode);
    }
    QImage canvas(size, size, QImage::Format_RGBA8888);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (cornerRadius > 0) {
        QPainterPath path;
        path.addRoundedRect(QRectF(0, 0, size, size), cornerRadius, cornerRadius);
        painter.setClipPath(path);
    }
    int dx = (size - img.width()) / 2;
    int dy = (size - img.height()) / 2;
    painter.drawImage(dx, dy, img);
    painter.end();
    return textureFromQImage(canvas);
}

}  // namespace

GdkTexture* textureForInstanceIcon(const QString& iconKey, int size, int cornerRadius)
{
    const QString key = (iconKey.isEmpty() || iconKey == QStringLiteral("default")) ? QStringLiteral("grass") : iconKey;

    // 1. Try IconList (handles user custom icons, transient modpack icons, and theme icons)
    if (APPLICATION_DYN && APPLICATION->icons()) {
        QIcon icon = APPLICATION->icons()->getIcon(key);
        if (!icon.isNull()) {
            QPixmap pm = icon.pixmap(size, size);
            if (!pm.isNull()) {
                return roundAndWrapImage(pm.toImage(), size, cornerRadius);
            }
        }
        // If file-based icon exists on disk (e.g. user SVG/PNG/WebP), load directly
        const MMCIcon* mmcIcon = APPLICATION->icons()->icon(key);
        const QString filePath = mmcIcon ? mmcIcon->getFilePath() : QString();
        if (!filePath.isEmpty() && QFile::exists(filePath)) {
            if (filePath.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
                QFile f(filePath);
                if (f.open(QIODevice::ReadOnly)) {
                    if (QImage svgImg = loadSvgBytesWithPixbuf(f.readAll(), size); !svgImg.isNull()) {
                        return roundAndWrapImage(svgImg, size, cornerRadius);
                    }
                }
            }
            QImage diskImg(filePath);
            if (!diskImg.isNull()) {
                return roundAndWrapImage(diskImg, size, cornerRadius);
            }
        }
    }

    // 2. Direct Qt resource lookup for Prism's built-in multimc instance icons (PNG & SVG)
    const QStringList resCandidates = {
        QStringLiteral(":/icons/multimc/128x128/instances/%1.png").arg(key),
        QStringLiteral(":/icons/multimc/scalable/instances/%1.svg").arg(key),
        QStringLiteral(":/icons/multimc/64x64/%1.png").arg(key),
        QStringLiteral(":/icons/multimc/scalable/%1.svg").arg(key),
    };
    for (const QString& res : resCandidates) {
        if (!QFile::exists(res)) {
            continue;
        }
        if (res.endsWith(QStringLiteral(".svg"))) {
            QFile f(res);
            if (f.open(QIODevice::ReadOnly)) {
                if (QImage svgImg = loadSvgBytesWithPixbuf(f.readAll(), size); !svgImg.isNull()) {
                    return roundAndWrapImage(svgImg, size, cornerRadius);
                }
            }
        } else {
            QImage resImg(res);
            if (!resImg.isNull()) {
                return roundAndWrapImage(resImg, size, cornerRadius);
            }
        }
    }

    // 3. Final fallback to Prism application logo
    return textureFromQIcon(Application::logo(), size, cornerRadius);
}

GdkTexture* textureForAccountFace(const MinecraftAccountPtr& account, int size)
{
    QImage face;
    if (account) {
        QPixmap pm = account->getFace(size, size);
        if (!pm.isNull()) {
            face = pm.toImage();
        }
    }
    if (face.isNull()) {
        QImage skin = normalizeMinecraftSkin({});
        face = QImage(8, 8, QImage::Format_RGBA8888);
        face.fill(Qt::transparent);
        QPainter p(&face);
        p.drawImage(0, 0, skin.copy(8, 8, 8, 8));
        p.drawImage(0, 0, skin.copy(40, 8, 8, 8));
    }
    face = face.scaled(size, size, Qt::KeepAspectRatio, Qt::FastTransformation);
    QImage rounded(size, size, QImage::Format_RGBA8888);
    rounded.fill(Qt::transparent);
    QPainter p(&rounded);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, size, size), size * 0.22, size * 0.22);
    p.setClipPath(path);
    p.drawImage(0, 0, face);
    return textureFromQImage(rounded);
}

GdkTexture* renderSkinBustTexture(const QByteArray& skinPng, bool slim, int size)
{
    const int renderSize = size * 2;  // 2x supersampling for clean edges
    QImage skin = normalizeMinecraftSkin(skinPng);

    QImage img(renderSize, renderSize, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    std::vector<float> zbuf(static_cast<size_t>(renderSize) * static_cast<size_t>(renderSize),
                            -std::numeric_limits<float>::infinity());

    std::vector<Quad> baseQuads;
    std::vector<Quad> overlayQuads;

    // Head (8x8x8) centered at y = +5.0
    addBoxQuads(baseQuads, 0.0f, 5.0f, 0.0f, 8.0f, 8.0f, 8.0f, 0, 0, 8, 8, 8, false);
    // Hat overlay (8.8x8.8x8.8)
    addBoxQuads(overlayQuads, 0.0f, 5.0f, 0.0f, 8.8f, 8.8f, 8.8f, 32, 0, 8, 8, 8, true);

    // Torso (8x12x4) centered at y = -5.0
    addBoxQuads(baseQuads, 0.0f, -5.0f, 0.0f, 8.0f, 12.0f, 4.0f, 16, 16, 8, 12, 4, false);
    addBoxQuads(overlayQuads, 0.0f, -5.0f, 0.0f, 8.5f, 12.4f, 4.5f, 16, 32, 8, 12, 4, true);

    const int armW = slim ? 3 : 4;
    const float armWf = static_cast<float>(armW);
    const float armCx = 4.0f + armWf * 0.5f;

    // Right arm (-X) & Left arm (+X)
    addBoxQuads(baseQuads, -armCx, -5.0f, 0.0f, armWf, 12.0f, 4.0f, 40, 16, armW, 12, 4, false);
    addBoxQuads(overlayQuads, -armCx, -5.0f, 0.0f, armWf + 0.5f, 12.4f, 4.5f, 40, 32, armW, 12, 4, true);

    addBoxQuads(baseQuads, armCx, -5.0f, 0.0f, armWf, 12.0f, 4.0f, 32, 48, armW, 12, 4, false);
    addBoxQuads(overlayQuads, armCx, -5.0f, 0.0f, armWf + 0.5f, 12.4f, 4.5f, 48, 48, armW, 12, 4, true);

    // Subtle 3/4 character bust angle matching the reference mockup
    const float yaw = 0.28f;
    const float pitch = 0.14f;
    const float scale = renderSize / 19.5f;
    const float cx = renderSize * 0.5f;
    const float cy = renderSize * 0.62f;

    for (const auto& q : baseQuads) {
        rasterizeQuad(q, skin, img, zbuf, yaw, pitch, scale, cx, cy);
    }
    for (const auto& q : overlayQuads) {
        rasterizeQuad(q, skin, img, zbuf, yaw, pitch, scale, cx, cy);
    }

    // Soft circular/rounded vignette fade at the very bottom so the bust merges smoothly into the account pill
    for (int y = static_cast<int>(renderSize * 0.80f); y < renderSize; ++y) {
        float t = (y - renderSize * 0.80f) / (renderSize * 0.20f);
        float fade = std::clamp(1.0f - t, 0.0f, 1.0f);
        uchar* row = img.scanLine(y);
        for (int x = 0; x < renderSize; ++x) {
            row[x * 4 + 3] = static_cast<uchar>(row[x * 4 + 3] * fade);
        }
    }

    QImage finalImg = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return textureFromQImage(finalImg);
}

GdkTexture* renderQrCodeTexture(const QString& data, int size)
{
    if (data.isEmpty()) {
        return nullptr;
    }
    const QByteArray utf8 = data.toUtf8();
    QRcode* qr = QRcode_encodeString(utf8.constData(), 0, QR_ECLEVEL_M, QR_MODE_8, 1);
    if (!qr) {
        return nullptr;
    }

    const int margin = 2;
    const int dim = qr->width + margin * 2;
    QImage raw(dim, dim, QImage::Format_RGBA8888);
    raw.fill(Qt::white);

    for (int y = 0; y < qr->width; ++y) {
        for (int x = 0; x < qr->width; ++x) {
            if (qr->data[y * qr->width + x] & 1) {
                raw.setPixelColor(x + margin, y + margin, QColor(0x13, 0x16, 0x1C));
            }
        }
    }
    QRcode_free(qr);

    QImage scaled = raw.scaled(size, size, Qt::KeepAspectRatio, Qt::FastTransformation);
    QImage rounded(size, size, QImage::Format_RGBA8888);
    rounded.fill(Qt::transparent);
    QPainter p(&rounded);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, size, size), 14, 14);
    p.setClipPath(path);
    p.drawImage(0, 0, scaled);
    return textureFromQImage(rounded);
}

}  // namespace PrismGtk
