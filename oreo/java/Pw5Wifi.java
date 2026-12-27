package com.android.server.wifi;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.NetworkInfo;
import android.net.wifi.ScanResult;
import android.net.wifi.SupplicantState;
import android.net.wifi.WifiConfiguration;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;
import android.net.wifi.WifiSsid;
import android.os.Binder;
import android.os.SystemClock;
import android.os.UserHandle;

import java.net.Inet4Address;
import java.util.ArrayList;
import java.util.List;

/**
 * Shows the Kindle's connection as an ordinary Wi-Fi network called "Kindle Wi-Fi".
 * Display only: it follows Android's connectivity state and touches no hardware.
 */
class Pw5Wifi extends BroadcastReceiver {
    private static final String NAME = "Kindle Wi-Fi";
    private static final String BSSID = "02:00:00:00:00:01";
    private static final int RSSI = -50;
    private static final int FREQUENCY = 2437;

    private static Context sContext;
    private static volatile WifiInfo sInfo = new WifiInfo();

    static synchronized void start(Context context) {
        sContext = context;
        context.registerReceiver(new Pw5Wifi(),
                new IntentFilter(ConnectivityManager.CONNECTIVITY_ACTION));
        update();
    }

    @Override
    public void onReceive(Context context, Intent intent) {
        update();
    }

    static WifiInfo info() {
        return new WifiInfo(sInfo);
    }

    static synchronized void update() {
        if (sContext == null) return;
        final long ident = Binder.clearCallingIdentity();
        try {
            final ConnectivityManager cm = sContext.getSystemService(ConnectivityManager.class);
            NetworkInfo net = cm == null ? null : cm.getActiveNetworkInfo();
            LinkProperties link = cm == null ? null : cm.getActiveLinkProperties();
            if (link == null) link = new LinkProperties();
            final boolean online = net != null && net.isConnected();

            final WifiInfo info = new WifiInfo();
            info.setMacAddress(WifiInfo.DEFAULT_MAC_ADDRESS);
            if (online) {
                info.setSSID(WifiSsid.createFromAsciiEncoded(NAME));
                info.setBSSID(BSSID);
                info.setNetworkId(0);
                info.setRssi(RSSI);
                info.setLinkSpeed(65);
                info.setFrequency(FREQUENCY);
                info.setSupplicantState(SupplicantState.COMPLETED);
                for (LinkAddress a : link.getLinkAddresses()) {
                    if (a.getAddress() instanceof Inet4Address) info.setInetAddress(a.getAddress());
                }
            } else {
                net = new NetworkInfo(ConnectivityManager.TYPE_WIFI, 0, "WIFI", "");
                net.setDetailedState(NetworkInfo.DetailedState.DISCONNECTED, null, null);
            }
            sInfo = info;

            final Intent state = new Intent(WifiManager.WIFI_STATE_CHANGED_ACTION);
            state.putExtra(WifiManager.EXTRA_WIFI_STATE, WifiManager.WIFI_STATE_ENABLED);
            state.putExtra(WifiManager.EXTRA_PREVIOUS_WIFI_STATE, WifiManager.WIFI_STATE_ENABLED);
            send(state);

            final Intent change = new Intent(WifiManager.NETWORK_STATE_CHANGED_ACTION);
            change.putExtra(WifiManager.EXTRA_NETWORK_INFO, net);
            change.putExtra(WifiManager.EXTRA_LINK_PROPERTIES, link);
            if (online) {
                change.putExtra(WifiManager.EXTRA_BSSID, BSSID);
                change.putExtra(WifiManager.EXTRA_WIFI_INFO, new WifiInfo(info));
            }
            send(change);

            final Intent rssi = new Intent(WifiManager.RSSI_CHANGED_ACTION);
            rssi.putExtra(WifiManager.EXTRA_NEW_RSSI, info.getRssi());
            send(rssi);
        } finally {
            Binder.restoreCallingIdentity(ident);
        }
    }

    private static void send(Intent intent) {
        intent.addFlags(Intent.FLAG_RECEIVER_REGISTERED_ONLY_BEFORE_BOOT);
        sContext.sendStickyBroadcastAsUser(intent, UserHandle.ALL);
    }

    /** The one saved network. */
    static List<WifiConfiguration> configs() {
        final WifiConfiguration c = new WifiConfiguration();
        c.SSID = "\"" + NAME + "\"";
        c.networkId = 0;
        c.status = WifiConfiguration.Status.CURRENT;
        c.allowedKeyManagement.set(WifiConfiguration.KeyMgmt.WPA_PSK);
        final List<WifiConfiguration> list = new ArrayList<>();
        list.add(c);
        return list;
    }

    /** The one network in range, while the Kindle is online. */
    static List<ScanResult> scan() {
        final List<ScanResult> list = new ArrayList<>();
        if (sInfo.getBSSID() != null) {
            final ScanResult r = new ScanResult();
            r.wifiSsid = WifiSsid.createFromAsciiEncoded(NAME);
            r.SSID = NAME;
            r.BSSID = BSSID;
            r.capabilities = "[WPA2-PSK-CCMP][ESS]";
            r.level = RSSI;
            r.frequency = FREQUENCY;
            r.timestamp = SystemClock.elapsedRealtime() * 1000;
            list.add(r);
        }
        return list;
    }
}
