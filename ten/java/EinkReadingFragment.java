package com.android.settings.display;

import android.app.settings.SettingsEnums;
import android.content.Context;

import com.android.settings.R;
import com.android.settings.dashboard.DashboardFragment;
import com.android.settings.search.BaseSearchIndexProvider;
import com.android.settingslib.core.AbstractPreferenceController;
import com.android.settingslib.search.SearchIndexable;

import java.util.ArrayList;
import java.util.List;

/** Androink: the settings a reader needs most, on one page. All of them are still in their usual places too. */
@SearchIndexable
public class EinkReadingFragment extends DashboardFragment {
    @Override
    public int getMetricsCategory() {
        return SettingsEnums.DISPLAY;
    }

    @Override
    protected String getLogTag() {
        return "EinkReading";
    }

    @Override
    protected int getPreferenceScreenResId() {
        return R.xml.eink_reading;
    }

    @Override
    protected List<AbstractPreferenceController> createPreferenceControllers(Context context) {
        List<AbstractPreferenceController> list = new ArrayList<>();
        list.add(new BrightnessLevelPreferenceController(context, getSettingsLifecycle()));
        list.add(new TimeoutPreferenceController(context, "screen_timeout"));
        return list;
    }

    public static final SearchIndexProvider SEARCH_INDEX_DATA_PROVIDER = new BaseSearchIndexProvider();
}
