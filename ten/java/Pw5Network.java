package com.android.server;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.NetworkAgent;
import android.net.NetworkCapabilities;
import android.net.NetworkInfo;
import android.net.NetworkInfo.DetailedState;
import android.net.NetworkUtils;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Slog;

import java.net.Inet4Address;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.SocketException;
import java.util.Collections;

/**
 * Tells Android about the connection the Kindle already has. It only looks at the interfaces:
 * addresses, routes, DNS and Wi-Fi itself stay under the Kindle's control.
 */
final class Pw5Network implements Runnable {
    private static final String TAG = "Pw5Network";
    private static final long POLL_MS = 10 * 1000;

    private final Context mContext;
    private final Handler mHandler;
    private Agent mAgent;
    private LinkProperties mLink;

    static void start(Context context) {
        final HandlerThread thread = new HandlerThread(TAG);
        thread.start();
        final Handler handler = new Handler(thread.getLooper());
        handler.post(new Pw5Network(context, handler));
    }

    private Pw5Network(Context context, Handler handler) {
        mContext = context;
        mHandler = handler;
    }

    @Override
    public void run() {
        try {
            final LinkProperties now = kindleLink();
            if (mAgent != null && !now_equals(now)) {
                mAgent.sendNetworkInfo(info(DetailedState.DISCONNECTED));
                mAgent = null;
                Slog.i(TAG, "Kindle connection changed or lost");
            }
            if (mAgent == null && now != null) {
                mAgent = new Agent(now);
                Slog.i(TAG, "using the Kindle's connection on " + now.getInterfaceName());
            }
            mLink = now;
        } catch (SocketException | RuntimeException e) {
            Slog.w(TAG, "cannot read the Kindle's connection", e);
        }
        mHandler.postDelayed(this, POLL_MS);
    }

    private boolean now_equals(LinkProperties now) {
        return now != null && now.equals(mLink);
    }

    /** The first interface with an IPv4 address, Wi-Fi first; the USB network is ignored. */
    private static LinkProperties kindleLink() throws SocketException {
        LinkProperties found = null;
        for (NetworkInterface nif : Collections.list(NetworkInterface.getNetworkInterfaces())) {
            final String name = nif.getName();
            final boolean wifi = name.startsWith("wlan");
            if (!nif.isUp() || !(wifi || name.startsWith("eth"))) continue;
            for (InterfaceAddress a : nif.getInterfaceAddresses()) {
                if (!(a.getAddress() instanceof Inet4Address)) continue;
                final LinkProperties lp = new LinkProperties();
                lp.setInterfaceName(name);
                lp.addLinkAddress(new LinkAddress(a.getAddress(), a.getNetworkPrefixLength()));
                lp.addRoute(new android.net.RouteInfo(
                        new android.net.IpPrefix(Inet4Address.ANY, 0), null, name));
                // Lookups go to pw5-dnsproxy, which asks the Kindle's servers; this is a label
                lp.addDnsServer(NetworkUtils.numericToInetAddress("127.0.0.1"));
                if (wifi) return lp;
                found = lp;
            }
        }
        return found;
    }

    private static NetworkInfo info(DetailedState state) {
        final NetworkInfo ni = new NetworkInfo(ConnectivityManager.TYPE_WIFI, 0, "WIFI", "");
        ni.setIsAvailable(true);
        ni.setDetailedState(state, null, "\"Kindle Wi-Fi\"");
        return ni;
    }

    private static NetworkCapabilities capabilities() {
        final NetworkCapabilities nc = new NetworkCapabilities();
        nc.addTransportType(NetworkCapabilities.TRANSPORT_WIFI);
        nc.addCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET);
        nc.addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED);
        nc.setSSID("\"Kindle Wi-Fi\"");
        nc.setSignalStrength(-50);
        return nc;
    }

    private final class Agent extends NetworkAgent {
        Agent(LinkProperties lp) {
            super(mHandler.getLooper(), mContext, TAG, info(DetailedState.CONNECTED),
                    capabilities(), lp, 60);
        }

        @Override
        protected void unwanted() {
            // Android dropped it; the next look registers it again if it is still there
            if (mAgent == this) mAgent = null;
        }
    }
}
