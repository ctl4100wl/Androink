package com.android.server;

import android.apex.ApexInfo;
import android.apex.ApexSessionInfo;
import android.apex.IApexService;
import android.net.IDnsResolver;
import android.net.INetd;
import android.os.Binder;
import android.os.IBinder;
import android.os.IInterface;
import android.os.IStoraged;
import android.os.IVold;
import android.os.IVoldListener;
import android.os.Parcel;
import android.os.RemoteException;
import android.os.ServiceManager;
import android.util.Slog;

import com.android.internal.os.BackgroundThread;

import java.lang.reflect.Array;
import java.lang.reflect.Proxy;

/**
 * Stands in for the daemons that cannot run in the Kindle chroot. apexd needs loop devices and
 * dm-verity, vold would mount and format, netd and the DNS resolver would rewrite the Kindle's own
 * network. Android 10 does not start without them, so each one is answered from here, inside
 * system_server: every request succeeds and changes nothing.
 *
 * asInterface() returns whatever a binder of the same process has attached, so the code that uses
 * these services needs no change. A class loader with its own copy of an interface (the network
 * stack app), or another process, gets an empty successful reply instead.
 */
final class Pw5Stubs {
    private static final String TAG = "Pw5Stubs";

    /** Returns null for "nothing special": the caller then gets an empty value of the right type. */
    private interface Special {
        Object call(String method, Object[] args) throws RemoteException;
    }

    private static final class StubBinder extends Binder {
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags)
                throws RemoteException {
            if (code < FIRST_CALL_TRANSACTION || code > LAST_CALL_TRANSACTION) {
                return super.onTransact(code, data, reply, flags);
            }
            if (reply != null) reply.writeNoException();
            return true;
        }
    }

    private static Object emptyValue(Class<?> r) {
        if (r == int.class) return 0;
        if (r == long.class) return 0L;
        if (r == boolean.class) return false;
        if (r == String.class) return "";
        if (r.isArray()) return Array.newInstance(r.getComponentType(), 0);
        return null;
    }

    private static <T extends IInterface> void add(String name, Class<T> type, String descriptor,
            Special special) {
        final StubBinder binder = new StubBinder();
        final IInterface local = (IInterface) Proxy.newProxyInstance(type.getClassLoader(),
                new Class<?>[] { type }, (proxy, method, args) -> {
                    switch (method.getName()) {
                        case "asBinder": return binder;
                        case "equals": return proxy == args[0];
                        case "hashCode": return System.identityHashCode(proxy);
                        case "toString": return "PW5 stand-in for " + name;
                        case "getInterfaceVersion": return 2;
                    }
                    final Object o = special.call(method.getName(), args);
                    return o != null ? o : emptyValue(method.getReturnType());
                });
        binder.attachInterface(local, descriptor);
        ServiceManager.addService(name, binder);
    }

    /** Must run before the package manager, the first one to ask. */
    static void register() {
        add("apexservice", IApexService.class, "android.apex.IApexService", (m, a) -> {
            switch (m) {
                case "getStagedSessionInfo": return new ApexSessionInfo();
                case "getActivePackage": return new ApexInfo();
                case "submitStagedSession":
                case "markStagedSessionReady":
                    return false;
            }
            return null;
        });
        // "true" is how netd says that a firewall or data saver request was carried out
        add("netd", INetd.class, "android.net.INetd", (m, a) -> {
            switch (m) {
                case "isAlive":
                case "firewallReplaceUidChain":
                case "bandwidthEnableDataSaver":
                    return true;
            }
            return null;
        });
        add("dnsresolver", IDnsResolver.class, "android.net.IDnsResolver",
                (m, a) -> "isAlive".equals(m) ? true : null);
        add("storaged", IStoraged.class, "android.os.IStoraged", (m, a) -> null);
        add("vold", IVold.class, "android.os.IVold", new Vold());
        Slog.i(TAG, "apexservice, netd, dnsresolver, storaged and vold are stand-ins");
    }

    /** Reports the built-in shared storage and nothing else. The chroot's start script mounts it. */
    private static final class Vold implements Special {
        private static final String ID = "emulated";
        private static final int UNMOUNTED = 0;
        private static final int CHECKING = 1;
        private static final int MOUNTED = 2;
        private static final int EJECTING = 5;

        private IVoldListener mListener;

        private interface Event {
            void send(IVoldListener listener) throws RemoteException;
        }

        /** The real vold calls back from another process, so never from inside the request. */
        private void later(Event event) {
            final IVoldListener listener = mListener;
            if (listener == null) return;
            BackgroundThread.getHandler().post(() -> {
                try {
                    event.send(listener);
                } catch (RemoteException e) {
                    Slog.w(TAG, "vold listener", e);
                }
            });
        }

        @Override
        public synchronized Object call(String method, Object[] args) throws RemoteException {
            switch (method) {
                case "setListener":
                    mListener = (IVoldListener) args[0];
                    return null;
                case "reset":
                    later(l -> {
                        l.onVolumeCreated(ID, IVold.VOLUME_TYPE_EMULATED, "", "");
                        l.onVolumeStateChanged(ID, UNMOUNTED);
                    });
                    return null;
                case "mount":
                    if (!ID.equals(args[0])) return null;
                    later(l -> {
                        l.onVolumeStateChanged(ID, CHECKING);
                        l.onVolumeInternalPathChanged(ID, "/data/media");
                        l.onVolumePathChanged(ID, "/storage/emulated");
                        l.onVolumeStateChanged(ID, MOUNTED);
                    });
                    return null;
                case "unmount":
                    if (!ID.equals(args[0])) return null;
                    later(l -> {
                        l.onVolumeStateChanged(ID, EJECTING);
                        l.onVolumeStateChanged(ID, UNMOUNTED);
                    });
                    return null;
                case "fdeComplete":
                    return IVold.ENCRYPTION_STATE_NONE;
                case "fdeGetPasswordType":
                    return IVold.PASSWORD_TYPE_DEFAULT;
                case "partition":
                case "format":
                case "moveStorage":
                case "createObb":
                case "createStubVolume":
                case "mountAppFuse":
                case "openAppFuseFile":
                case "fdeEnable":
                case "fbeEnable":
                    throw new RemoteException(method + " is not available on the Kindle");
            }
            return null;
        }
    }
}
