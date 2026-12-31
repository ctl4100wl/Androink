package com.android.settings.display;

import android.content.Context;
import android.os.Build;
import android.util.Log;

import com.android.settings.core.TogglePreferenceController;

import java.io.File;
import java.io.IOException;

/**
 * PW5: draws the whole screen in fast black and white. The program that copies Android's screen to the panel runs
 * outside Android; it does this for as long as the file exists.
 */
public class EinkFastPreferenceController extends TogglePreferenceController {
    private static final File FLAG = new File("/data/system/eink_fast");

    public EinkFastPreferenceController(Context context, String key) {
        super(context, key);
    }

    @Override
    public int getAvailabilityStatus() {
        // the Paperwhite 6 has another display driver
        return Build.MODEL.endsWith("5") ? AVAILABLE : UNSUPPORTED_ON_DEVICE;
    }

    @Override
    public boolean isChecked() {
        return FLAG.exists();
    }

    @Override
    public boolean setChecked(boolean isChecked) {
        try {
            return isChecked ? FLAG.createNewFile() || FLAG.exists() : FLAG.delete() || !FLAG.exists();
        } catch (IOException e) {
            Log.e("EinkFast", "cannot switch", e);
            return false;
        }
    }
}
