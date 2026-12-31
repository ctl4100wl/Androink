package com.android.systemui.recents;

import android.content.Context;
import android.content.Intent;
import android.os.UserHandle;

import com.android.systemui.SysUiServiceProvider;

/** PW5: the recents button opens a plain list, see {@link EinkRecentsActivity}. */
public class EinkRecents implements RecentsImplementation {
    private Context mContext;

    @Override
    public void onStart(Context context, SysUiServiceProvider sysUiServiceProvider) {
        mContext = context;
    }

    @Override
    public void showRecentApps(boolean triggeredFromAltTab) {
        mContext.startActivityAsUser(new Intent(mContext, EinkRecentsActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION),
                UserHandle.CURRENT);
    }

    @Override
    public void hideRecentApps(boolean triggeredFromAltTab, boolean triggeredFromHomeKey) {
        EinkRecentsActivity.close();
    }

    @Override
    public void toggleRecentApps() {
        if (!EinkRecentsActivity.close()) {
            showRecentApps(false);
        }
    }
}
