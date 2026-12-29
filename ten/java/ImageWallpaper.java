/* PW5: replaces Android 10's OpenGL wallpaper, which needs a GPU, with one drawn once by the CPU. */
package com.android.systemui;

import android.app.WallpaperManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.service.wallpaper.WallpaperService;
import android.util.Log;
import android.view.SurfaceHolder;

/** Shows a still picture, or plain white if there is none. */
public class ImageWallpaper extends WallpaperService {
    private static final String TAG = "ImageWallpaper";

    @Override
    public Engine onCreateEngine() {
        return new CanvasEngine();
    }

    class CanvasEngine extends Engine {
        @Override
        public void onCreate(SurfaceHolder holder) {
            super.onCreate(holder);
            holder.setFormat(PixelFormat.RGB_565);  // half the memory; the screen only has 16 greys
            setOffsetNotificationsEnabled(false);
        }

        @Override
        public void onSurfaceRedrawNeeded(SurfaceHolder holder) {
            WallpaperManager manager = getSystemService(WallpaperManager.class);
            Bitmap picture = null;
            try {
                picture = manager.getBitmap(false /* hardware */);
            } catch (RuntimeException | OutOfMemoryError e) {
                Log.w(TAG, "Cannot load the wallpaper", e);
            }
            Canvas canvas = holder.lockCanvas();
            if (canvas != null) {
                try {
                    draw(canvas, picture);
                } finally {
                    holder.unlockCanvasAndPost(canvas);
                }
            }
            manager.forgetLoadedWallpaper();
        }

        /** Fills the screen and cuts off what does not fit, centred */
        private void draw(Canvas canvas, Bitmap picture) {
            canvas.drawColor(Color.WHITE);
            if (picture == null || picture.isRecycled()) return;
            Rect frame = getSurfaceHolder().getSurfaceFrame();
            float scale = Math.max(frame.width() / (float) picture.getWidth(),
                    frame.height() / (float) picture.getHeight());
            float w = picture.getWidth() * scale;
            float h = picture.getHeight() * scale;
            float left = (frame.width() - w) / 2;
            float top = (frame.height() - h) / 2;
            canvas.drawBitmap(picture, null, new RectF(left, top, left + w, top + h),
                    new Paint(Paint.FILTER_BITMAP_FLAG | Paint.DITHER_FLAG));
        }
    }
}
