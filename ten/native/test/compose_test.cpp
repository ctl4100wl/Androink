// Tests CpuCompose.h on the PC:  g++ -std=c++17 -O2 -fsanitize=address,undefined compose_test.cpp && ./a.out
#include "../renderengine/CpuCompose.h"
#include <chrono>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
using namespace pw5;
static int fails, passes;
#define CHECK(c) do { if (c) passes++; else { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
struct Buf {
    std::vector<uint32_t> d; Image m;
    Buf(int w, int h, Format f, uint32_t fill = 0, int pad = 3) : d(size_t(w + pad) * h, fill) {
        m = {d.data(), w, h, w + pad, f};
        if (f == Format::RGB565) m.stride = (w + pad) * 2;
    }
    uint32_t at(int x, int y) { return fetch(m, x, y); }
};
static void draw(Buf& o, const Layer& l) {
    std::vector<uint32_t> line(size_t(o.m.width) * 2);
    drawLayer(o.m, {0, 0, o.m.width, o.m.height}, l, line.data());
}
static uint32_t pat(int x, int y) { return 0xff000000u | uint32_t(x * 7 % 256) | uint32_t(y * 5 % 256) << 8 | uint32_t((x + y) % 256) << 16; }
static Layer place(const Image& m, float x, float y, float w, float h) {
    Layer l; l.image = &m; l.unitToOut = {w, 0, 0, h, x, y};
    l.unitToImage = {float(m.width), 0, 0, float(m.height), 0, 0}; return l;
}
int main() {
    // arithmetic against exact rounding
    bool ok = true;
    for (uint32_t v = 0; v < 256; v++) for (uint32_t a = 0; a < 256; a++) {
        const uint32_t want = (v * a * 2 + 255) / 510;
        if (scale(v * 0x01010101u, a) != want * 0x01010101u) ok = false;
    }
    CHECK(ok);
    ok = true;
    for (uint32_t p = 0; p < 65536; p++) if (to565(from565(uint16_t(p))) != p) ok = false;
    CHECK(ok);

    Buf src(20, 10, Format::RGBA);
    for (int y = 0; y < 10; y++) for (int x = 0; x < 20; x++) src.d[size_t(y) * src.m.stride + x] = pat(x, y);
    { // pixel for pixel, partly outside on every side
        for (auto p : {std::pair<int,int>{5, 6}, {-4, -3}, {30, 35}, {0, 0}}) {
            Buf out(40, 40, Format::RGBA, 0xff112233u);
            Layer l = place(src.m, float(p.first), float(p.second), 20, 10);
            draw(out, l);
            bool good = true;
            for (int y = 0; y < 40; y++) for (int x = 0; x < 40; x++) {
                const int sx = x - p.first, sy = y - p.second;
                const uint32_t want = sx >= 0 && sy >= 0 && sx < 20 && sy < 10 ? pat(sx, sy) : 0xff112233u;
                if (out.at(x, y) != want) good = false;
            }
            for (int y = 0; y < 40; y++) for (int x = 40; x < 43; x++) if (out.d[size_t(y) * 43 + x] != 0xff112233u) good = false;
            CHECK(good);
        }
    }
    { // every pair of formats gives the same picture
        for (Format i : {Format::RGBA, Format::RGBX, Format::BGRA, Format::RGB565})
            for (Format o : {Format::RGBA, Format::RGBX, Format::BGRA, Format::RGB565}) {
                Buf a(8, 8, i), b(8, 8, o);
                std::vector<uint32_t> row(8, 0xff0000ffu);
                for (int y = 0; y < 8; y++) storeRow(a.m, 0, y, 8, row.data());
                draw(b, place(a.m, 0, 0, 8, 8));
                CHECK(b.at(3, 3) == 0xff0000ffu);
            }
    }
    { // blending: half black over white; opaque flag; not premultiplied; layer alpha
        Buf out(8, 8, Format::RGBA, 0xffffffffu), half(8, 8, Format::RGBA, 0x80000000u);
        Layer l = place(half.m, 0, 0, 8, 8);
        draw(out, l); CHECK(out.at(1, 1) == 0xff7f7f7fu);
        l.opaque = true; draw(out, l); CHECK(out.at(1, 1) == 0xff000000u);
        Buf np(8, 8, Format::RGBA, 0x80ffffffu), o2(8, 8, Format::RGBA, 0xff000000u);
        Layer n = place(np.m, 0, 0, 8, 8); n.premultiplied = false;
        draw(o2, n); CHECK(o2.at(1, 1) == 0xff808080u);
        Buf wh(8, 8, Format::RGBX, 0x00ffffffu), o3(8, 8, Format::RGBA, 0xff000000u);
        Layer w = place(wh.m, 0, 0, 8, 8); w.alpha = 0.5f;
        draw(o3, w); CHECK(o3.at(1, 1) == 0xff808080u);
    }
    { // solid color: dim, fill, punch a hole
        Buf out(8, 8, Format::RGBA, 0xffffffffu);
        Layer c; c.unitToOut = {4, 0, 0, 8, 0, 0}; c.alpha = 0.6f;
        draw(out, c); CHECK(out.at(0, 0) == 0xff666666u); CHECK(out.at(4, 0) == 0xffffffffu);
        c.alpha = 0; draw(out, c); CHECK(out.at(0, 0) == 0xff666666u);
        c.blend = false; draw(out, c); CHECK(out.at(0, 0) == 0);
    }
    { // y flip and rotation in the texture matrix, as SurfaceFlinger sends them
        Buf out(20, 10, Format::RGBA);
        Layer l = place(src.m, 0, 0, 20, 10); l.unitToImage = {20, 0, 0, -10, 0, 10};
        draw(out, l); CHECK(out.at(3, 0) == pat(3, 9)); CHECK(out.at(19, 9) == pat(19, 0));
        Buf r(10, 20, Format::RGBA); // turned by 90 degrees on screen
        Layer t = place(src.m, 0, 0, 1, 1); t.unitToOut = {0, 20, -10, 0, 10, 0};
        draw(r, t);
        bool good = true;
        for (int y = 0; y < 20; y++) for (int x = 0; x < 10; x++) if (r.at(x, y) != pat(y, 9 - x)) good = false;
        CHECK(good);
    }
    { // scaling: nearest doubles pixels, the filter keeps flat areas flat
        Buf out(40, 20, Format::RGBA);
        draw(out, place(src.m, 0, 0, 40, 20));
        CHECK(out.at(10, 6) == pat(5, 3) && out.at(11, 7) == pat(5, 3) && out.at(39, 19) == pat(19, 9));
        Buf flat(9, 9, Format::RGBA, 0xff808080u), o(5, 5, Format::RGBA);
        Layer l = place(flat.m, 0, 0, 5, 5); l.filter = true;
        draw(o, l);
        const int c = int(o.at(2, 2) & 255); CHECK(abs(c - 128) <= 1 && (o.at(2, 2) >> 24) == 255);
    }
    { // an angle: corners stay empty
        Buf out(30, 30, Format::RGBA, 0xff00ff00u), red(20, 20, Format::RGBA, 0xff0000ffu);
        Layer l = place(red.m, 0, 0, 1, 1); l.unitToOut = {14.14f, 14.14f, -14.14f, 14.14f, 15, 1};
        draw(out, l); CHECK(out.at(0, 0) == 0xff00ff00u); CHECK(out.at(15, 15) == 0xff0000ffu);
        CHECK(!hidesAll(l, {14, 14, 16, 16}));
    }
    { // what hides everything below
        Clip c{0, 0, 20, 10}; Layer l = place(src.m, 0, 0, 20, 10);
        CHECK(!hidesAll(l, c)); l.opaque = true; CHECK(hidesAll(l, c));
        l.alpha = 0.9f; CHECK(!hidesAll(l, c)); l.alpha = 1; l.unitToOut.e = 1; CHECK(!hidesAll(l, c));
    }
    { // inverted colors
        const float inv[16] = {-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0, 1, 1, 1, 1};
        Buf out(8, 8, Format::RGBA), w(8, 8, Format::RGBX, 0xffffffffu);
        Layer l = place(w.m, 0, 0, 8, 8); l.colorMatrix = inv;
        draw(out, l); CHECK(out.at(2, 2) == 0xff000000u);
    }
    { // broken geometry must not crash or write outside
        Buf out(8, 8, Format::RGBA, 1);
        for (Affine t : {Affine{0, 0, 0, 0, 0, 0}, Affine{NAN, 0, 0, NAN, 0, 0}, Affine{1e30f, 0, 0, 1e30f, -1e29f, -1e29f},
                Affine{INFINITY, 0, 0, 1, 0, 0}, Affine{-8, 0, 0, -8, 8, 8}}) {
            Layer l = place(src.m, 0, 0, 8, 8); l.unitToOut = t; draw(out, l);
            l.filter = true; draw(out, l); l.image = nullptr; draw(out, l);
        }
        CHECK(true);
    }
    { // one Kindle page: a window, plus two bars with alpha
        Buf out(1236, 1648, Format::RGBA), win(1236, 1648, Format::RGBA, 0xffeeeeeeu), bar(1236, 72, Format::RGBA, 0x80101010u);
        Layer a = place(win.m, 0, 0, 1236, 1648), b = place(bar.m, 0, 0, 1236, 72); a.opaque = true;
        const auto t = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; i++) { draw(out, a); draw(out, b); }
        printf("full page: %.2f ms on this PC\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() / 20);
    }
    { // video: upright and turned, against the general way; and the whole range of brightness
        const int w = 640, h = 360;
        std::vector<uint8_t> luma(size_t(w * h));
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) luma[size_t(y * w + x)] = uint8_t(16 + (x * 7 + y * 3) % 220);
        Image v; v.bits = luma.data(); v.width = w; v.height = h; v.stride = w; v.format = Format::VIDEO;
        CHECK(fromLuma(16) == 0xff000000u); CHECK(fromLuma(235) == 0xffffffffu); CHECK(fromLuma(0) == 0xff000000u);
        const Affine places[] = {{1236, 0, 0, 695, 0, 400}, {0, 1648, -1236, 0, 1236, 0}, {0, -1648, 1236, 0, 0, 1648}, {-1236, 0, 0, -695, 1236, 1000}};
        for (const Affine& p : places) {
            Buf out(1236, 1648, Format::RGBA, 0xff00ff00u);
            Layer l = place(v, 0, 0, 1, 1); l.unitToOut = p; l.filter = true;
            const auto t = std::chrono::steady_clock::now();
            draw(out, l);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
            Affine toUnit; p.invert(&toUnit); const Affine q = l.unitToImage * toUnit;
            int worst = 0;
            for (int y = 0; y < 1648; y += 3) for (int x = 0; x < 1236; x += 3) {
                if (out.at(x, y) == 0xff00ff00u) continue;
                float sx, sy; q.map(x + 0.5f, y + 0.5f, &sx, &sy);
                worst = std::max(worst, abs(int(bilinear(v, sx, sy) & 255) - int(out.at(x, y) & 255)));
            }
            printf("video: off by at most %d, %.2f ms on this PC\n", worst, ms);
            CHECK(worst <= 5);
        }
    }
    printf("%d passed, %d failed\n", passes, fails);
    return fails != 0;
}
