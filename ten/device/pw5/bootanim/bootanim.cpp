// Boot animation drawn by the CPU: AOSP's "android" with the moving shine. Google's program draws through
// OpenGL, which here would load SwiftShader while Android starts. Only the logo itself is redrawn.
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

int main() {
    ProcessState::self()->startThreadPool();
    sp<SurfaceComposerClient> c = new SurfaceComposerClient();
    if (c->initCheck() != NO_ERROR) return fail("no connection to SurfaceFlinger");
    sp<IBinder> display = SurfaceComposerClient::getInternalDisplayToken();
    DisplayInfo d;
    if (display == nullptr || SurfaceComposerClient::getDisplayInfo(display, &d) != NO_ERROR) return fail("no display");

    sp<SurfaceControl> back = c->createSurface(String8("BootBack"), 0, 0, PIXEL_FORMAT_RGBA_8888,
                                               ISurfaceComposerClient::eFXSurfaceColor);
    sp<SurfaceControl> logo = c->createSurface(String8("BootLogo"), LOGO_W, LOGO_H, PIXEL_FORMAT_RGBX_8888,
                                               ISurfaceComposerClient::eOpaque);
    if (back == nullptr || logo == nullptr) return fail("no surface");
    SurfaceComposerClient::Transaction()
        .setColor(back, half3(0, 0, 0)).setCrop_legacy(back, Rect(d.w, d.h)).setLayer(back, 0x40000000).show(back)
        .setPosition(logo, (d.w - LOGO_W) / 2, (d.h - LOGO_H) / 2).setLayer(logo, 0x40000001).show(logo)
        .apply();
    sp<Surface> s = logo->getSurface();

    std::vector<uint8_t> cut;
    cut.reserve(LOGO_W * LOGO_H);
    for (size_t i = 0; i < sizeof(kLogoRle); i += 2) cut.insert(cut.end(), kLogoRle[i], kLogoRle[i + 1]);

    const nsecs_t start = systemTime();
    const useconds_t pause = 1000000 / property_get_int32("ro.pw5.bootanim.fps", 12);
    char v[PROPERTY_VALUE_MAX];
    int waited = 0;
    for (;;) {
        ANativeWindow_Buffer b;
        if (s->lock(&b, nullptr) != NO_ERROR) return fail("cannot draw");
        float t = 4.0f * float((systemTime() - start) / 16667000.0) / SHINE_W;
        int shift = int((t - floorf(t)) * SHINE_W);
        for (int y = 0; y < LOGO_H; y++) {
            uint32_t* p = static_cast<uint32_t*>(b.bits) + y * b.stride;
            for (int x = 0; x < LOGO_W; x++) {
                uint32_t g = kShine[(x + SHINE_W - shift) % SHINE_W] * cut[y * LOGO_W + x] / 255;
                p[x] = 0xff000000u | g * 0x010101u;
            }
        }
        if (s->unlockAndPost() != NO_ERROR) return 0;
        usleep(pause);
        property_get("service.bootanim.exit", v, "0");
        // SurfaceFlinger sets the property back to 0 when it starts, but it may be late with that
        if (atoi(v) && ++waited > 1) break;
    }
    SurfaceComposerClient::Transaction().hide(logo).hide(back).apply(true);
    return 0;
}
