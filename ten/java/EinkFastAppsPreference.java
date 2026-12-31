package com.android.settings.display;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.provider.Settings;
import android.text.TextUtils;
import android.util.AttributeSet;

import androidx.preference.MultiSelectListPreference;

import com.android.settings.R;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;

/**
 * Androink: apps that get the fast refresh while they are open. ActivityTaskManagerService reads the list when the
 * app in front changes; the same default is there.
 */
public class EinkFastAppsPreference extends MultiSelectListPreference {
    private static final String KEY = "eink_fast_apps";
    private static final String DEFAULT = "org.schabi.newpipe,org.videolan.vlc,is.xyz.mpv,com.google.android.youtube";

    public EinkFastAppsPreference(Context context, AttributeSet attrs) {
        super(context, attrs);
        setPersistent(false);
        String saved = Settings.Global.getString(context.getContentResolver(), KEY);
        Set<String> chosen = new HashSet<>(Arrays.asList((saved == null ? DEFAULT : saved).split(",")));
        PackageManager pm = context.getPackageManager();
        Map<String, String> apps = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
        for (ResolveInfo info : pm.queryIntentActivities(
                new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER), 0)) {
            String name = info.loadLabel(pm).toString();
            String pkg = info.activityInfo.packageName;
            if (apps.containsKey(name) && !pkg.equals(apps.get(name))) name += " (" + pkg + ")";
            apps.put(name, pkg);
        }
        setEntries(apps.keySet().toArray(new CharSequence[0]));
        setEntryValues(apps.values().toArray(new CharSequence[0]));
        setValues(chosen);
        showNames(chosen);
        setOnPreferenceChangeListener((preference, value) -> {
            @SuppressWarnings("unchecked") Set<String> now = (Set<String>) value;
            Settings.Global.putString(context.getContentResolver(), KEY, TextUtils.join(",", now));
            showNames(now);
            return true;
        });
    }

    private void showNames(Set<String> chosen) {
        List<CharSequence> names = new ArrayList<>();
        for (int i = 0; i < getEntries().length; i++) {
            if (chosen.contains(getEntryValues()[i].toString())) names.add(getEntries()[i]);
        }
        setSummary(names.isEmpty() ? getContext().getString(R.string.eink_fast_apps_none)
                : TextUtils.join(", ", names));
    }
}
