// PW5: SurfaceFlinger's RenderEngine without OpenGL. Android 10 needs GLES 2 here, and on a Kindle
// that would be SwiftShader: a shader compiler and a rasterizer inside SurfaceFlinger, to copy
// windows onto the screen. This copies them directly.
//
// Not drawn: rounded corners (square on this screen), HDR and wide color.
#define ATRACE_TAG ATRACE_TAG_GRAPHICS

#include "CpuCompose.h"

#include <mutex>
#include <vector>

#include <android-base/stringprintf.h>
#include <log/log.h>
#include <renderengine/RenderEngine.h>
#include <sync/sync.h>
#include <utils/Trace.h>

namespace android {
namespace renderengine {
namespace {

pw5::Format toFormat(PixelFormat f) {
    switch (f) {
        case PIXEL_FORMAT_RGBA_8888: return pw5::Format::RGBA;
        case PIXEL_FORMAT_RGBX_8888: return pw5::Format::RGBX;
        case PIXEL_FORMAT_BGRA_8888: return pw5::Format::BGRA;
        case PIXEL_FORMAT_RGB_565: return pw5::Format::RGB565;
        case HAL_PIXEL_FORMAT_YV12: return pw5::Format::VIDEO;
    }
    return pw5::Format::UNKNOWN;
}

// 2D part of a column-first 4x4 matrix
pw5::Affine toAffine(const mat4& m) {
    return {m[0][0], m[0][1], m[1][0], m[1][1], m[3][0], m[3][1]};
}

class LockedImage {
public:
    LockedImage(const sp<GraphicBuffer>& buffer, uint32_t usage) : mBuffer(buffer) {
        mImage.format = toFormat(buffer->getPixelFormat());
        if (mImage.format == pw5::Format::UNKNOWN) {
            ALOGE("cannot draw pixel format %#x", buffer->getPixelFormat());
            return;
        }
        mImage.width = int(buffer->getWidth());
        mImage.height = int(buffer->getHeight());
        mImage.stride = int(buffer->getStride());
        const status_t err = buffer->lock(usage, &mImage.bits);
        if (err != NO_ERROR) {
            ALOGE("cannot lock a buffer: %d", err);
            mImage.bits = nullptr;
        }
    }
    ~LockedImage() {
        if (mImage.bits) mBuffer->unlock();
    }
    LockedImage(const LockedImage&) = delete;
    LockedImage& operator=(const LockedImage&) = delete;
    const pw5::Image* get() const { return mImage.bits ? &mImage : nullptr; }

private:
    const sp<GraphicBuffer> mBuffer;
    pw5::Image mImage;
};

class CpuFramebuffer : public Framebuffer {
public:
    bool setNativeWindowBuffer(ANativeWindowBuffer*, bool, const bool) override { return true; }
};

class CpuImage : public Image {
public:
    bool setNativeWindowBuffer(ANativeWindowBuffer*, bool) override { return true; }
};

class CpuRenderEngine : public impl::RenderEngine {
public:
    explicit CpuRenderEngine(uint32_t featureFlags) : impl::RenderEngine(featureFlags) {}
    ~CpuRenderEngine() override = default;

    std::unique_ptr<Framebuffer> createFramebuffer() override {
        return std::make_unique<CpuFramebuffer>();
    }
    std::unique_ptr<Image> createImage() override { return std::make_unique<CpuImage>(); }

    void primeCache() const override {}
    void dump(std::string& result) override {
        base::StringAppendF(&result, "RenderEngine: CPU, %llu frames, last %.1f ms\n",
                            static_cast<unsigned long long>(mFrames), mLastNs / 1e6);
    }

    // everything is finished when drawLayers returns, so there are no fences
    bool useNativeFenceSync() const override { return false; }
    bool useWaitSync() const override { return false; }
    bool isCurrent() const override { return true; }
    base::unique_fd flush() override { return base::unique_fd(); }
    bool finish() override { return true; }
    bool waitFence(base::unique_fd fenceFd) override {
        if (fenceFd.get() >= 0) sync_wait(fenceFd.get(), -1);
        return true;
    }

    // GL textures do not exist here; drawLayers gets the buffers themselves
    void genTextures(size_t count, uint32_t* names) override {
        for (size_t i = 0; i < count; i++) names[i] = ++mLastTexture;
    }
    void deleteTextures(size_t, uint32_t const*) override {}
    void bindExternalTextureImage(uint32_t, const Image&) override {}
    status_t bindExternalTextureBuffer(uint32_t, const sp<GraphicBuffer>&,
                                       const sp<Fence>&) override {
        return NO_ERROR;
    }
    status_t cacheExternalTextureBuffer(const sp<GraphicBuffer>&) override { return NO_ERROR; }
    void unbindExternalTextureBuffer(uint64_t) override {}
    status_t bindFrameBuffer(Framebuffer*) override { return NO_ERROR; }
    void unbindFrameBuffer(Framebuffer*) override {}

    // the old GL-style interface: SurfaceFlinger 10 draws only through drawLayers
    void clearWithColor(float, float, float, float) override {}
    void fillRegionWithColor(const Region&, float, float, float, float) override {}
    void checkErrors() const override {}
    void setViewportAndProjection(size_t, size_t, Rect, ui::Transform::orientation_flags) override {}
    void setupLayerBlending(bool, bool, bool, const half4&, float) override {}
    void setupLayerTexturing(const Texture&) override {}
    void setupLayerBlackedOut() override {}
    void setupFillWithColor(float, float, float, float) override {}
    void setupCornerRadiusCropSize(float, float) override {}
    void setColorTransform(const mat4&) override {}
    void disableTexturing() override {}
    void disableBlending() override {}
    void setSourceY410BT2020(bool) override {}
    void setSourceDataSpace(ui::Dataspace) override {}
    void setOutputDataSpace(ui::Dataspace) override {}
    void setDisplayMaxLuminance(const float) override {}
    void drawMesh(const Mesh&) override {}

    size_t getMaxTextureSize() const override { return 8192; }
    size_t getMaxViewportDims() const override { return 8192; }

    bool isProtected() const override { return false; }
    bool supportsProtectedContent() const override { return false; }
    bool useProtectedContext(bool useProtectedContext) override { return !useProtectedContext; }

    status_t drawLayers(const DisplaySettings& display, const std::vector<LayerSettings>& layers,
                        ANativeWindowBuffer* buffer, const bool useFramebufferCache,
                        base::unique_fd&& bufferFence, base::unique_fd* drawFence) override;

protected:
    Framebuffer* getFramebufferForDrawing() override { return &mFramebuffer; }

private:
    CpuFramebuffer mFramebuffer;
    uint32_t mLastTexture = 0;
    std::mutex mMutex;
    std::vector<uint32_t> mLine;
    uint64_t mFrames = 0;
    nsecs_t mLastNs = 0;
};

status_t CpuRenderEngine::drawLayers(const DisplaySettings& display,
                                     const std::vector<LayerSettings>& layers,
                                     ANativeWindowBuffer* buffer, const bool /*useFramebufferCache*/,
                                     base::unique_fd&& bufferFence, base::unique_fd* drawFence) {
    ATRACE_CALL();
    if (drawFence != nullptr) drawFence->reset();
    if (bufferFence.get() >= 0) {
        sync_wait(bufferFence.get(), -1);
        bufferFence.reset();
    }
    if (layers.empty()) return NO_ERROR;
    if (buffer == nullptr) return BAD_VALUE;

    std::lock_guard<std::mutex> lock(mMutex);
    const nsecs_t start = systemTime();
    const LockedImage target(GraphicBuffer::from(buffer),
                             GRALLOC_USAGE_SW_READ_OFTEN | GRALLOC_USAGE_SW_WRITE_OFTEN);
    const pw5::Image* out = target.get();
    if (!out) return BAD_VALUE;
    mLine.resize(size_t(out->width) * 2);

    // logical coordinates -> pixels: display.clip fills display.physicalDisplay, top row first
    const Rect& view = display.physicalDisplay;
    const Rect& from = display.clip;
    if (from.getWidth() <= 0 || from.getHeight() <= 0) return BAD_VALUE;
    const float scaleX = float(view.getWidth()) / from.getWidth();
    const float scaleY = float(view.getHeight()) / from.getHeight();
    const pw5::Affine project{scaleX, 0, 0, scaleY, view.left - from.left * scaleX,
                              view.top - from.top * scaleY};
    const pw5::Affine global = project * toAffine(display.globalTransform);
    const pw5::Clip clip{std::max(view.left, 0), std::max(view.top, 0),
                         std::min(view.right, out->width), std::min(view.bottom, out->height)};
    if (clip.left >= clip.right || clip.top >= clip.bottom) return NO_ERROR;

    const size_t count = layers.size();
    std::vector<pw5::Layer> todo(count);
    size_t first = 0;
    bool covered = false;
    for (size_t i = 0; i < count; i++) {
        const LayerSettings& s = layers[i];
        const FloatRect& b = s.geometry.boundaries;
        pw5::Layer& l = todo[i];
        l.unitToOut = global * toAffine(s.geometry.positionTransform) *
                pw5::Affine{b.right - b.left, 0, 0, b.bottom - b.top, b.left, b.top};
        l.alpha = s.alpha;
        l.blend = !s.disableBlending;
        l.color[0] = s.source.solidColor.r;
        l.color[1] = s.source.solidColor.g;
        l.color[2] = s.source.solidColor.b;
        const sp<GraphicBuffer>& src = s.source.buffer.buffer;
        if (src == nullptr) {
            if (pw5::hidesAll(l, clip)) {
                first = i;
                covered = true;
            }
            continue;
        }
        l.opaque = s.source.buffer.isOpaque;
        l.premultiplied = s.source.buffer.usePremultipliedAlpha;
        l.filter = s.source.buffer.useTextureFiltering;
        l.unitToImage = pw5::Affine{float(src->getWidth()), 0, 0, float(src->getHeight()), 0, 0} *
                toAffine(s.source.buffer.textureTransform);
        // an empty image is enough to ask whether it hides what is below
        pw5::Image shape;
        shape.format = toFormat(src->getPixelFormat());
        l.image = &shape;
        if (shape.format != pw5::Format::UNKNOWN && pw5::hidesAll(l, clip)) {
            first = i;
            covered = true;
        }
        l.image = nullptr;
    }

    // Old frames must not shine through, and overlays need a transparent background
    const auto clear = [&](const Rect& r, float alpha) {
        pw5::Layer c;
        c.unitToOut = {float(r.getWidth()), 0, 0, float(r.getHeight()), float(r.left), float(r.top)};
        c.alpha = alpha;
        c.blend = false;
        pw5::drawLayer(*out, clip, c, mLine.data());
    };
    if (!covered) {
        const pw5::Clip all{0, 0, out->width, out->height};
        pw5::Layer c;
        c.unitToOut = {float(out->width), 0, 0, float(out->height), 0, 0};
        c.alpha = 0;
        c.blend = false;
        pw5::drawLayer(*out, all, c, mLine.data());
    }
    if (!display.clearRegion.isEmpty() && !covered) {
        for (const Rect& r : display.clearRegion) {
            float x0, y0, x1, y1;
            global.map(r.left, r.top, &x0, &y0);
            global.map(r.right, r.bottom, &x1, &y1);
            clear(Rect(int(roundf(std::min(x0, x1))), int(roundf(std::min(y0, y1))),
                       int(roundf(std::max(x0, x1))), int(roundf(std::max(y0, y1)))), 1);
        }
    }

    const mat4 identity;
    for (size_t i = first; i < count; i++) {
        const LayerSettings& s = layers[i];
        pw5::Layer& l = todo[i];
        const mat4 color = display.colorTransform * s.colorTransform;
        if (color != identity) l.colorMatrix = color.asArray();
        if (s.source.buffer.buffer == nullptr) {
            pw5::drawLayer(*out, clip, l, mLine.data());
            continue;
        }
        if (s.source.buffer.fence != nullptr) s.source.buffer.fence->waitForever("CpuRenderEngine");
        const LockedImage image(s.source.buffer.buffer, GRALLOC_USAGE_SW_READ_OFTEN);
        if (!image.get()) continue;
        l.image = image.get();
        pw5::drawLayer(*out, clip, l, mLine.data());
        l.image = nullptr;
    }
    mFrames++;
    mLastNs = systemTime() - start;
    return NO_ERROR;
}

} // namespace

std::unique_ptr<impl::RenderEngine> createCpuRenderEngine(uint32_t featureFlags) {
    return std::make_unique<CpuRenderEngine>(featureFlags);
}

} // namespace renderengine
} // namespace android
