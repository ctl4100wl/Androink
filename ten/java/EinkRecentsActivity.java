package com.android.systemui.recents;

import static android.app.WindowConfiguration.ACTIVITY_TYPE_STANDARD;

import android.app.Activity;
import android.app.ActivityManager.RecentTaskInfo;
import android.app.ActivityOptions;
import android.content.ComponentName;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.os.UserHandle;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;

import com.android.systemui.shared.system.ActivityManagerWrapper;

import java.util.ArrayList;
import java.util.List;

/** PW5: recent apps as a list of names. No pictures and no animations: one screen refresh. */
public class EinkRecentsActivity extends Activity {
    private static final int MAX_TASKS = 20;
    private static EinkRecentsActivity sShown;

    private static class Item {
        int taskId;
        CharSequence name;
        Drawable icon;
    }

    private final List<Item> mItems = new ArrayList<>();
    private final Adapter mAdapter = new Adapter();
    private TextView mBottom;

    /** Closes the list. Returns false if it was not open. */
    static boolean close() {
        if (sShown == null) {
            return false;
        }
        sShown.finish();
        return true;
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().setStatusBarColor(Color.WHITE);
        getWindow().setNavigationBarColor(Color.WHITE);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.WHITE);
        root.setFitsSystemWindows(true);
        root.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
                | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR);
        ListView list = new ListView(this);
        list.setAdapter(mAdapter);
        list.setOverScrollMode(View.OVER_SCROLL_NEVER);
        list.setDivider(getDrawable(android.R.color.black));
        list.setDividerHeight(dp(1));
        list.setOnItemClickListener((parent, view, position, id) -> open(mItems.get(position)));
        root.addView(list, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        View line = new View(this);
        line.setBackgroundColor(Color.BLACK);
        root.addView(line, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(1)));
        mBottom = text(20);
        mBottom.setGravity(Gravity.CENTER);
        mBottom.setOnClickListener(v -> closeAll());
        root.addView(mBottom, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(64)));
        setContentView(root);
    }

    @Override
    protected void onResume() {
        super.onResume();
        sShown = this;
        load();
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (sShown == this) {
            sShown = null;
        }
    }

    private void load() {
        mItems.clear();
        PackageManager pm = getPackageManager();
        for (RecentTaskInfo task : ActivityManagerWrapper.getInstance()
                .getRecentTasks(MAX_TASKS, UserHandle.myUserId())) {
            ComponentName component = task.baseActivity != null ? task.baseActivity
                    : task.baseIntent.getComponent();
            if (component == null || component.getClassName().equals(getClass().getName())
                    || task.configuration.windowConfiguration.getActivityType()
                    != ACTIVITY_TYPE_STANDARD) {
                continue;
            }
            Item item = new Item();
            item.taskId = task.persistentId;
            try {
                ActivityInfo info = pm.getActivityInfo(component, 0);
                item.name = info.applicationInfo.loadLabel(pm);
                item.icon = info.loadIcon(pm);
            } catch (PackageManager.NameNotFoundException e) {
                continue;  // uninstalled
            }
            mItems.add(item);
        }
        update();
    }

    private void update() {
        mAdapter.notifyDataSetChanged();
        mBottom.setText(mItems.isEmpty() ? "No recent apps" : "Close all");
        mBottom.setClickable(!mItems.isEmpty());
    }

    private void open(Item item) {
        ActivityManagerWrapper.getInstance().startActivityFromRecents(item.taskId,
                ActivityOptions.makeCustomAnimation(this, 0, 0));
        finish();
    }

    private void remove(Item item) {
        ActivityManagerWrapper.getInstance().removeTask(item.taskId);
        mItems.remove(item);
        update();
    }

    private void closeAll() {
        for (Item item : mItems) {
            ActivityManagerWrapper.getInstance().removeTask(item.taskId);
        }
        mItems.clear();
        finish();
    }

    private int dp(int dp) {
        return Math.round(dp * getResources().getDisplayMetrics().density);
    }

    private TextView text(int sp) {
        TextView view = new TextView(this);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        view.setTextColor(Color.BLACK);
        return view;
    }

    private class Adapter extends BaseAdapter {
        @Override
        public int getCount() {
            return mItems.size();
        }

        @Override
        public Item getItem(int position) {
            return mItems.get(position);
        }

        @Override
        public long getItemId(int position) {
            return position;
        }

        @Override
        public View getView(int position, View old, ViewGroup parent) {
            LinearLayout row = (LinearLayout) old;
            if (row == null) {
                row = new LinearLayout(parent.getContext());
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setMinimumHeight(dp(76));
                row.setPadding(dp(20), 0, 0, 0);
                row.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
                row.addView(new ImageView(row.getContext()), new LinearLayout.LayoutParams(dp(44), dp(44)));
                TextView name = text(22);
                name.setPadding(dp(18), 0, dp(8), 0);
                name.setSingleLine();
                row.addView(name, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
                TextView cross = text(28);
                cross.setText("\u00d7");
                cross.setContentDescription("Close");
                cross.setGravity(Gravity.CENTER);
                row.addView(cross, new LinearLayout.LayoutParams(dp(76), dp(76)));
            }
            Item item = mItems.get(position);
            ((ImageView) row.getChildAt(0)).setImageDrawable(item.icon);
            ((TextView) row.getChildAt(1)).setText(item.name);
            row.getChildAt(2).setOnClickListener(v -> remove(item));
            return row;
        }
    }
}
