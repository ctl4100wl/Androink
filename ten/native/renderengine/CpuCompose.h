// PW5: the pixel work of CpuRenderEngine. No Android headers, so that it can be tested on a PC
// (see ../test/compose_test.cpp).
#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <vector>

namespace pw5 {

// Every pixel is worked on as 0xAABBGGRR, which is RGBA_8888 in memory.
// VIDEO is YV12 from a decoder, of which only the brightness is drawn: the panel shows no colors.
enum class Format { RGBA, RGBX, BGRA, RGB565, VIDEO, UNKNOWN };

struct Image {
    void* bits = nullptr;
    int width = 0, height = 0;
    int stride = 0;  // in pixels
    Format format = Format::UNKNOWN;
    int bytes() const { return format == Format::VIDEO ? 1 : format == Format::RGB565 ? 2 : 4; }
    uint8_t* row(int y) const {
        return static_cast<uint8_t*>(bits) + size_t(y) * size_t(stride) * size_t(bytes());
    }
};

// x' = a * x + c * y + e,   y' = b * x + d * y + f
struct Affine {
    float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    void map(float x, float y, float* ox, float* oy) const {
        *ox = a * x + c * y + e;
        *oy = b * x + d * y + f;
    }
    // this after other
    Affine operator*(const Affine& o) const {
        return {a * o.a + c * o.b,     b * o.a + d * o.b,    a * o.c + c * o.d, b * o.c + d * o.d,
                a * o.e + c * o.f + e, b * o.e + d * o.f + f};
    }
    bool invert(Affine* out) const {
        const float det = a * d - b * c;
        if (!(fabsf(det) > 1e-9f)) return false;
        const float i = 1 / det;
        *out = {d * i, -b * i, -c * i, a * i, (c * f - d * e) * i, (b * e - a * f) * i};
        return true;
    }
};

// formats without transparency
inline bool noAlpha(Format f) { return f == Format::RGBX || f == Format::RGB565 || f == Format::VIDEO; }

struct Clip {
    int left, top, right, bottom;
};

struct Layer {
    Affine unitToOut;          // the layer's (0,0)-(1,1) to output pixels
    const Image* image = nullptr;  // null: solid color
    Affine unitToImage;        // the layer's (0,0)-(1,1) to image pixels
    bool filter = false;
    bool opaque = false;       // ignore the image's alpha
    bool premultiplied = true;
    bool blend = true;
    float alpha = 1;
    float color[3] = {0, 0, 0};
    const float* colorMatrix = nullptr;  // 4x4, columns first; null: leave colors alone
};

inline uint32_t swapRB(uint32_t p) {
    return (p & 0xff00ff00u) | ((p >> 16) & 0xffu) | ((p & 0xffu) << 16);
}
inline uint32_t from565(uint16_t p) {
    const uint32_t r = p >> 11, g = (p >> 5) & 63u, b = p & 31u;
    return 0xff000000u | ((b << 3 | b >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (r << 3 | r >> 2);
}
inline uint16_t to565(uint32_t p) {
    return uint16_t(((p & 0xf8u) << 8) | ((p >> 5) & 0x7e0u) | ((p >> 19) & 0x1fu));
}

// video brightness runs from 16 to 235
inline uint32_t fromLuma(uint32_t y) {
    const int v = (int(y) - 16) * 298 + 128;
    return 0xff000000u | uint32_t(v < 0 ? 0 : v > (255 << 8) ? 255 : v >> 8) * 0x010101u;
}

// p * a / 255 for all four channels, rounded; exact for a = 0 and a = 255
inline uint32_t scale(uint32_t p, uint32_t a) {
    uint32_t rb = (p & 0xff00ffu) * a + 0x800080u;
    uint32_t ag = ((p >> 8) & 0xff00ffu) * a + 0x800080u;
    rb = ((rb + ((rb >> 8) & 0xff00ffu)) >> 8) & 0xff00ffu;
    ag = (ag + ((ag >> 8) & 0xff00ffu)) & 0xff00ff00u;
    return rb | ag;
}
inline uint32_t over(uint32_t s, uint32_t d) {
    return s + scale(d, 255u - (s >> 24));
}

inline uint32_t fetch(const Image& m, int x, int y) {
    x = std::min(std::max(x, 0), m.width - 1);
    y = std::min(std::max(y, 0), m.height - 1);
    const uint8_t* r = m.row(y);
    if (m.format == Format::VIDEO) return fromLuma(r[x]);
    if (m.format == Format::RGB565) return from565(reinterpret_cast<const uint16_t*>(r)[x]);
    const uint32_t p = reinterpret_cast<const uint32_t*>(r)[x];
    if (m.format == Format::BGRA) return swapRB(p);
    return m.format == Format::RGBX ? p | 0xff000000u : p;
}

inline uint32_t bilinear(const Image& m, float x, float y) {
    x -= 0.5f;
    y -= 0.5f;
    const float fx = floorf(x), fy = floorf(y);
    const int ix = int(fx), iy = int(fy);
    const uint32_t wx = uint32_t((x - fx) * 255 + 0.5f), wy = uint32_t((y - fy) * 255 + 0.5f);
    const uint32_t t = scale(fetch(m, ix, iy), 255 - wx) + scale(fetch(m, ix + 1, iy), wx);
    const uint32_t b = scale(fetch(m, ix, iy + 1), 255 - wx) + scale(fetch(m, ix + 1, iy + 1), wx);
    return scale(t, 255 - wy) + scale(b, wy);
}

inline uint32_t toByte(float v) {
    return uint32_t(std::min(std::max(v, 0.0f), 1.0f) * 255 + 0.5f);
}

// Accessibility color filters: slow, but only used when one is switched on. p is premultiplied.
inline uint32_t applyMatrix(uint32_t p, const float* m) {
    const uint32_t a = p >> 24;
    if (a == 0) return p;
    const float r = float(p & 255) / a, g = float((p >> 8) & 255) / a, b = float((p >> 16) & 255) / a;
    const uint32_t c = 0xff000000u | toByte(m[0] * r + m[4] * g + m[8] * b + m[12]) |
            toByte(m[1] * r + m[5] * g + m[9] * b + m[13]) << 8 |
            toByte(m[2] * r + m[6] * g + m[10] * b + m[14]) << 16;
    return scale(c, a);
}

inline void loadRow(const Image& m, int x, int y, int n, uint32_t* out) {
    const uint8_t* r = m.row(y) + size_t(x) * size_t(m.bytes());
    if (m.format == Format::VIDEO) {
        for (int i = 0; i < n; i++) out[i] = fromLuma(r[i]);
    } else if (m.format == Format::RGB565) {
        const uint16_t* s = reinterpret_cast<const uint16_t*>(r);
        for (int i = 0; i < n; i++) out[i] = from565(s[i]);
    } else if (m.format == Format::BGRA) {
        const uint32_t* s = reinterpret_cast<const uint32_t*>(r);
        for (int i = 0; i < n; i++) out[i] = swapRB(s[i]);
    } else if (m.format == Format::RGBX) {
        const uint32_t* s = reinterpret_cast<const uint32_t*>(r);
        for (int i = 0; i < n; i++) out[i] = s[i] | 0xff000000u;
    } else {
        memcpy(out, r, size_t(n) * 4);
    }
}

inline void storeRow(const Image& m, int x, int y, int n, const uint32_t* in) {
    uint8_t* r = m.row(y) + size_t(x) * size_t(m.bytes());
    if (m.format == Format::RGB565) {
        uint16_t* d = reinterpret_cast<uint16_t*>(r);
        for (int i = 0; i < n; i++) d[i] = to565(in[i]);
    } else if (m.format == Format::BGRA) {
        uint32_t* d = reinterpret_cast<uint32_t*>(r);
        for (int i = 0; i < n; i++) d[i] = swapRB(in[i]);
    } else {
        memcpy(r, in, size_t(n) * 4);
    }
}

inline bool nearInt(float v) { return fabsf(v - roundf(v)) < 0.02f; }
inline bool near(float a, float b) { return fabsf(a - b) < 1e-3f; }

inline bool axisAligned(const Affine& t) {
    return (near(t.b, 0) && near(t.c, 0)) || (near(t.a, 0) && near(t.d, 0));
}

// The pixels whose centers are inside the layer, as a GPU would choose them
inline Clip coverage(const Affine& t, const Clip& clip) {
    float x[4], y[4];
    for (int i = 0; i < 4; i++) t.map(float(i & 1), float(i >> 1), &x[i], &y[i]);
    const auto edge = [](float v, int lo, int hi) {
        if (!(v > float(lo))) return lo;
        if (!(v < float(hi))) return hi;
        return std::min(std::max(int(ceilf(v - 0.5f - 1e-3f)), lo), hi);
    };
    return {edge(*std::min_element(x, x + 4), clip.left, clip.right),
            edge(*std::min_element(y, y + 4), clip.top, clip.bottom),
            edge(*std::max_element(x, x + 4), clip.left, clip.right),
            edge(*std::max_element(y, y + 4), clip.top, clip.bottom)};
}

// Nothing below this layer can be seen inside clip
inline bool hidesAll(const Layer& l, const Clip& clip) {
    if (!axisAligned(l.unitToOut)) return false;
    if (l.blend && (l.alpha < 1 ||
            (l.image && !l.opaque && !noAlpha(l.image->format))))
        return false;
    const Clip c = coverage(l.unitToOut, clip);
    return c.left == clip.left && c.top == clip.top && c.right == clip.right && c.bottom == clip.bottom;
}

// Scales video, upright or turned by 90 degrees, with integers only. A frame covers the screen many
// times per second, and the general way above takes some 50 ms for that on the Kindle.
class VideoScaler {
public:
    // t: output pixels to image pixels. The first output pixel's center is at (sx, sy) there.
    VideoScaler(const Image& m, const Affine& t, int n) : mImage(m), mTurned(!near(t.b, 0)) {
        mStep = mTurned ? t.b : t.a;
        mLength = mTurned ? m.height : m.width;
        mAcross.resize(size_t(mLength) + 1);
        mAt.resize(size_t(n));
        mWeight.resize(size_t(n));
    }
    void row(float sx, float sy, bool filter, uint32_t* out) {
        const float along = mTurned ? sy : sx, side = mTurned ? sx : sy;
        if (!(fabsf(along - mFirst) < 0.004f)) {
            mFirst = along;
            for (size_t i = 0; i < mAt.size(); i++) {
                const float at = along + mStep * float(i) - (filter ? 0.5f : 0);
                const float lo = floorf(at);
                mAt[i] = uint16_t(std::min(std::max(int(lo), 0), mLength - 1));
                mWeight[i] = !filter || lo < 0 ? 0 : uint16_t((at - lo) * 256);
            }
        }
        const int limit = (mTurned ? mImage.width : mImage.height) - 1;
        const float at = side - (filter ? 0.5f : 0), lo = floorf(at);
        const int a = std::min(std::max(int(lo), 0), limit), b = std::min(a + 1, limit);
        const uint32_t w = !filter || lo < 0 ? 0 : uint32_t((at - lo) * 256);
        uint8_t* const across = mAcross.data();
        if (mTurned) {
            const uint8_t* p = mImage.row(0);
            for (int i = 0; i < mLength; i++, p += mImage.stride)
                across[i] = uint8_t((p[a] * (256 - w) + p[b] * w) >> 8);
        } else {
            const uint8_t *p = mImage.row(a), *q = mImage.row(b);
            const uint16_t w1 = uint16_t(w), w0 = uint16_t(256 - w);
            for (int i = 0; i < mLength; i++) across[i] = uint8_t(uint16_t(p[i] * w0 + q[i] * w1) >> 8);
        }
        across[mLength] = across[mLength - 1];
        for (size_t i = 0; i < mAt.size(); i++) {
            const uint32_t k = mWeight[i];
            const uint8_t* p = across + mAt[i];
            out[i] = fromLuma((p[0] * (256 - k) + p[1] * k) >> 8);
        }
    }

private:
    const Image& mImage;
    const bool mTurned;
    float mStep, mFirst = NAN;
    int mLength;
    std::vector<uint8_t> mAcross;
    std::vector<uint16_t> mAt, mWeight;
};

// line must hold 2 * out.width pixels
inline void drawLayer(const Image& out, const Clip& clip, const Layer& l, uint32_t* line) {
    const Clip box = coverage(l.unitToOut, clip);
    const int n = box.right - box.left;
    if (n <= 0 || box.bottom <= box.top) return;
    uint32_t* const back = line + out.width;
    const uint32_t alpha = toByte(l.alpha);
    const bool rect = axisAligned(l.unitToOut);

    if (!l.image) {
        uint32_t c = scale(0xff000000u | toByte(l.color[0]) | toByte(l.color[1]) << 8 |
                toByte(l.color[2]) << 16, alpha);
        if (l.colorMatrix) c = applyMatrix(c, l.colorMatrix);
        const uint32_t keep = 255u - (c >> 24);
        if (l.blend && c == 0) return;
        Affine toUnit;
        if (!l.unitToOut.invert(&toUnit)) return;
        const bool fill = rect && (!l.blend || keep == 0);
        if (fill) std::fill(line, line + n, c);
        for (int y = box.top; y < box.bottom; y++) {
            if (!fill) {
                loadRow(out, box.left, y, n, line);
                for (int i = 0; i < n; i++) {
                    if (!rect) {
                        float u, v;
                        toUnit.map(box.left + i + 0.5f, y + 0.5f, &u, &v);
                        if (u < 0 || v < 0 || u >= 1 || v >= 1) continue;
                    }
                    line[i] = l.blend ? c + scale(line[i], keep) : c;
                }
            }
            storeRow(out, box.left, y, n, line);
        }
        return;
    }

    const Image& m = *l.image;
    Affine toUnit;
    if (m.width <= 0 || m.height <= 0 || !l.unitToOut.invert(&toUnit)) return;
    const Affine toImage = l.unitToImage * toUnit;
    float sx, sy;
    toImage.map(box.left + 0.5f, box.top + 0.5f, &sx, &sy);
    const int ix = int(floorf(sx + 0.02f)), iy = int(floorf(sy + 0.02f));
    // pixel for pixel, the usual case: whole rows, no arithmetic per pixel. A scale that is off by
    // rounding errors must not add up to half a pixel over the row or column.
    const bool plain = rect && fabsf(toImage.a - 1) * n < 0.25f && fabsf(toImage.d - 1) * (box.bottom - box.top) < 0.25f &&
            nearInt(sx - 0.5f) && nearInt(sy - 0.5f) && ix >= 0 && iy >= 0 && ix + n <= m.width &&
            iy + box.bottom - box.top <= m.height;
    const bool solid = l.opaque || noAlpha(m.format);
    const bool replace = !l.blend || (solid && alpha == 255);
    const bool same = plain && replace && !l.colorMatrix && alpha == 255 &&
            m.format == out.format && (m.format != Format::RGBA || !l.opaque) && (solid || l.premultiplied);

    std::unique_ptr<VideoScaler> video;
    if (m.format == Format::VIDEO && !plain && rect && axisAligned(toImage) && m.width < 65536 && m.height < 65536)
        video.reset(new VideoScaler(m, toImage, n));

    for (int y = box.top; y < box.bottom; y++) {
        if (same) {
            memcpy(out.row(y) + size_t(box.left) * size_t(out.bytes()),
                   m.row(iy + y - box.top) + size_t(ix) * size_t(m.bytes()), size_t(n) * size_t(m.bytes()));
            continue;
        }
        if (plain) {
            loadRow(m, ix, iy + y - box.top, n, line);
        } else if (video) {
            toImage.map(box.left + 0.5f, y + 0.5f, &sx, &sy);
            video->row(sx, sy, l.filter, line);
        } else {
            toImage.map(box.left + 0.5f, y + 0.5f, &sx, &sy);
            for (int i = 0; i < n; i++) {
                const float px = sx + toImage.a * i, py = sy + toImage.b * i;
                line[i] = l.filter ? bilinear(m, px, py) : fetch(m, int(floorf(px)), int(floorf(py)));
            }
        }
        if (solid) {
            for (int i = 0; i < n; i++) line[i] |= 0xff000000u;
        } else if (!l.premultiplied) {
            for (int i = 0; i < n; i++) line[i] = scale(line[i] | 0xff000000u, line[i] >> 24);
        }
        if (l.colorMatrix) {
            for (int i = 0; i < n; i++) line[i] = applyMatrix(line[i], l.colorMatrix);
        }
        if (alpha != 255) {
            for (int i = 0; i < n; i++) line[i] = scale(line[i], alpha);
        }
        if (!replace || !rect) {
            loadRow(out, box.left, y, n, back);
            if (rect) {
                for (int i = 0; i < n; i++) line[i] = over(line[i], back[i]);
            } else {
                for (int i = 0; i < n; i++) {
                    float u, v;
                    toUnit.map(box.left + i + 0.5f, y + 0.5f, &u, &v);
                    if (u < 0 || v < 0 || u >= 1 || v >= 1) line[i] = back[i];
                    else if (!replace) line[i] = over(line[i], back[i]);
                }
            }
        }
        storeRow(out, box.left, y, n, line);
    }
}

} // namespace pw5
