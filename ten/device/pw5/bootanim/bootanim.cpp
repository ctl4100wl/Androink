// Boot screen drawn by the CPU: the Androink logo and a bar like the one of the Kindle's own start.
// Google's program draws through OpenGL, which here would load SwiftShader while Android starts.
// The logo is drawn once. Only the bar changes, about once a second, so an e-ink screen has little to refresh.
#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <android/native_window.h>
#include <binder/IPCThreadState.h>
#include <binder/ProcessState.h>
#include <cutils/properties.h>
#include <gui/ISurfaceComposerClient.h>
#include <gui/Surface.h>
#include <gui/SurfaceComposerClient.h>
#include <ui/DisplayInfo.h>
#include <utils/Timers.h>
#include <vector>
#include "logo.h"
using namespace android;

static int fail(const char* what) {
    fprintf(stderr, "pw5-bootanim: %s\n", what);
    return 1;
}

enum { BAR_W = 520, BAR_H = 26, LINE = 3, INSET = 7, GAP = 70 };      // INSET: from the edge to the black part

// inside a lying pill of the given size?
static bool inPill(float x, float y, float w, float h) {
    float r = h / 2, cx = std::min(std::max(x, r), w - r);
    return x >= 0 && y >= 0 && x <= w && y <= h && hypotf(x - cx, y - r) <= r;
}

static bool drawBar(const sp<Surface>& s, int percent) {
    ANativeWindow_Buffer b;
    if (s->lock(&b, nullptr) != NO_ERROR) return false;
    const float fillH = BAR_H - 2 * INSET, fillW = fillH + (BAR_W - 2 * INSET - fillH) * percent / 100;
    for (int y = 0; y < BAR_H; y++) {
        uint32_t* p = static_cast<uint32_t*>(b.bits) + y * b.stride;
        for (int x = 0; x < BAR_W; x++) {
            int black = 0;                 // of 16 points in this pixel, for smooth round ends
            for (int k = 0; k < 16; k++) {
                float fx = x + (k % 4 + .5f) / 4, fy = y + (k / 4 + .5f) / 4;
                black += (inPill(fx, fy, BAR_W, BAR_H) && !inPill(fx - LINE, fy - LINE, BAR_W - 2 * LINE, BAR_H - 2 * LINE))
                      || (percent > 0 && inPill(fx - INSET, fy - INSET, fillW, fillH));
            }
            p[x] = 0xff000000u | uint32_t(255 - black * 255 / 16) * 0x010101u;
        }
    }
    return s->unlockAndPost() == NO_ERROR;
}

int main() {
    ProcessState::self()->startThreadPool();
    sp<SurfaceComposerClient> c = new SurfaceComposerClient();
    if (c->initCheck() != NO_ERROR) return fail("no connection to SurfaceFlinger");
    sp<IBinder> display = SurfaceComposerClient::getInternalDisplayToken();
    DisplayInfo d;
    if (display == nullptr || SurfaceComposerClient::getDisplayInfo(display, &d) != NO_ERROR) return fail("no display");

    const int barX = (d.w - BAR_W) / 2, logoX = (d.w - LOGO_W) / 2;
    const int logoY = (int(d.h) - LOGO_H - GAP - BAR_H) / 2, barY = logoY + LOGO_H + GAP;
    sp<SurfaceControl> back = c->createSurface(String8("BootBack"), 0, 0, PIXEL_FORMAT_RGBA_8888,
                                               ISurfaceComposerClient::eFXSurfaceColor);
    sp<SurfaceControl> logo = c->createSurface(String8("BootLogo"), LOGO_W, LOGO_H, PIXEL_FORMAT_RGBX_8888,
                                               ISurfaceComposerClient::eOpaque);
    sp<SurfaceControl> bar = c->createSurface(String8("BootBar"), BAR_W, BAR_H, PIXEL_FORMAT_RGBX_8888,
                                              ISurfaceComposerClient::eOpaque);
    if (back == nullptr || logo == nullptr || bar == nullptr) return fail("no surface");
    sp<Surface> s = logo->getSurface(), sb = bar->getSurface();

    ANativeWindow_Buffer b;
    if (s->lock(&b, nullptr) != NO_ERROR) return fail("cannot draw");
    int n = 0;
    for (size_t i = 0; i < sizeof(kLogoRle); i += 2)
        for (int k = 0; k < kLogoRle[i]; k++, n++)
            static_cast<uint32_t*>(b.bits)[n / LOGO_W * b.stride + n % LOGO_W] = 0xff000000u | kLogoRle[i + 1] * 0x111111u;
    if (s->unlockAndPost() != NO_ERROR || !drawBar(sb, 0)) return fail("cannot draw");
    SurfaceComposerClient::Transaction()
        .setColor(back, half3(1, 1, 1)).setCrop_legacy(back, Rect(d.w, d.h)).setLayer(back, 0x40000000).show(back)
        .setPosition(logo, logoX, logoY).setLayer(logo, 0x40000001).show(logo)
        .setPosition(bar, barX, barY).setLayer(bar, 0x40000001).show(bar)
        .apply();

    // Android does not tell how far it is. The Kindle's bar does not know either: it adds 2% every 0.9 seconds
    // and waits at 94%. This one does the same, at the pace of Android (a bit over a minute), and fills up when it is ready.
    const nsecs_t start = systemTime();
    char v[PROPERTY_VALUE_MAX];
    int waited = 0, shown = 0;
    for (;;) {
        usleep(100000);
        property_get("service.bootanim.exit", v, "0");
        // SurfaceFlinger sets the property back to 0 when it starts, but it may be late with that
        if (atoi(v) && ++waited > 1) break;
        int percent = std::min<int64_t>(94, (systemTime() - start) / 1300000000 * 2);
        if (percent != shown && !drawBar(sb, shown = percent)) return 0;
    }
    drawBar(sb, 100);
    usleep(400000);
    SurfaceComposerClient::Transaction().hide(bar).hide(logo).hide(back).apply(true);
    return 0;
}
