package org.casecoop.discovery;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.os.Handler;
import android.os.Looper;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.UUID;

// Serialize all NSD lifecycle changes on the UI looper. Pre-API-34 devices
// allow only one resolution at a time. Unity reads completed records on its thread.
public final class RoomBrowser {
    private static final String TYPE = "_casecoop._tcp.";
    private final NsdManager nsd;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final String instance = UUID.randomUUID().toString();
    private final ArrayDeque<NsdServiceInfo> resolve = new ArrayDeque<>();
    private final ArrayDeque<String> rows = new ArrayDeque<>();
    private NsdManager.DiscoveryListener browser;
    private NsdManager.RegistrationListener advert;
    private boolean resolving, changing, closed;
    private int desiredPort, activePort, generation;
    private String desired = "", active = "";

    public RoomBrowser(Context context) {
        nsd = (NsdManager) context.getApplicationContext().getSystemService(Context.NSD_SERVICE);
    }
    public void publish(int port, String value) {
        main.post(() -> { if (!closed) { desiredPort = port; desired = value; reconcile(); } });
    }
    private void reconcile() {
        if (changing || nsd == null) return;
        if (advert != null) {
            if (desiredPort == activePort && desired.equals(active)) return;
            changing = true;
            try { nsd.unregisterService(advert); }
            catch (RuntimeException e) {advert = null; changing = false;}
            return;
        }
        if (desiredPort == 0 || closed) return;
        NsdServiceInfo info = new NsdServiceInfo();
        info.setServiceName(instance); info.setServiceType(TYPE);
        info.setPort(desiredPort); info.setAttribute("d", desired);
        changing = true; active = desired; activePort = desiredPort;
        advert = new NsdManager.RegistrationListener() {
            public void onServiceRegistered(NsdServiceInfo s) { main.post(() -> {changing = false; reconcile();}); }
            public void onServiceUnregistered(NsdServiceInfo s) { main.post(() -> {advert = null; changing = false; reconcile();}); }
            public void onRegistrationFailed(NsdServiceInfo s,int e) { main.post(() -> {advert = null; changing = false;}); }
            public void onUnregistrationFailed(NsdServiceInfo s,int e) { main.post(() -> {changing = false;}); }
        };
        try { nsd.registerService(info,NsdManager.PROTOCOL_DNS_SD,advert); }
        catch (RuntimeException e) { advert = null; changing = false; }
    }

    public void scan() {
        main.post(() -> {
            if (closed || nsd == null || browser != null) return;
            final int epoch = ++generation;
            browser = new NsdManager.DiscoveryListener() {
                public void onDiscoveryStarted(String t) {}
                public void onDiscoveryStopped(String t) {}
                public void onStopDiscoveryFailed(String t,int e) {}
                public void onStartDiscoveryFailed(String t,int e) { main.post(() -> {if(epoch==generation) finishScan();}); }
                public void onServiceLost(NsdServiceInfo s) {}
                public void onServiceFound(NsdServiceInfo s) {
                    main.post(() -> {
                        if (epoch != generation || resolve.size() >= 128 || instance.equals(s.getServiceName())) return;
                        resolve.add(s); next();
                    });
                }
            };
            try { nsd.discoverServices(TYPE,NsdManager.PROTOCOL_DNS_SD,browser); }
            catch (RuntimeException e) { browser = null; }
        });
    }

    private void next() {
        if (resolving || resolve.isEmpty() || browser == null) return;
        int epoch = generation;
        resolving = true;
        try { nsd.resolveService(resolve.remove(),new NsdManager.ResolveListener() {
            public void onResolveFailed(NsdServiceInfo s,int e) {main.post(() -> {resolving = false; next();});}
            public void onServiceResolved(NsdServiceInfo s) {
                main.post(() -> {
                    resolving = false;
                    InetAddress host = preferredAddress(s);
                    if (epoch == generation && host != null) {
                        byte[] d = s.getAttributes().get("d");
                        if(d != null && d.length <= 240) synchronized(rows) {
                            if(rows.size() < 128) rows.add(host.getHostAddress()+"|"+s.getPort()+"|"+new String(d,StandardCharsets.UTF_8));
                        }
                    }
                    next();
                });
            }
        }); } catch (RuntimeException e) { resolving = false; }
    }

    private static InetAddress preferredAddress(NsdServiceInfo info) {
        int api = android.os.Build.VERSION.SDK_INT;
        if (api >= 34 || (api == 33 && android.os.ext.SdkExtensions.getExtensionVersion(33) >= 7)) {
            return selectIPv4(info.getHostAddresses());
        }
        // Older resolvers expose a single address on the service's selected network.
        return selectIPv4(java.util.Collections.singletonList(info.getHost()));
    }

    static InetAddress selectIPv4(Iterable<InetAddress> addresses) {
        InetAddress selected = null;
        int best = 0;
        for (InetAddress ip : addresses) {
            if (!(ip instanceof Inet4Address) || ip.isAnyLocalAddress() || ip.isLoopbackAddress() || ip.isMulticastAddress()) continue;
            int score = ip.isLinkLocalAddress() ? 1 : ip.isSiteLocalAddress() ? 3 : 2;
            if (score > best) { selected = ip; best = score; }
        }
        return selected;
    }

    public String read() { synchronized(rows) {return rows.poll();} }
    public void stopScan() {main.post(this::finishScan);}
    private void finishScan() {
        generation++; resolve.clear(); synchronized(rows) { rows.clear(); }
        if (browser != null) {
            try {nsd.stopServiceDiscovery(browser);} catch (RuntimeException ignored) {}
            browser = null;
        }
    }
    public void close() {
        main.post(() -> {closed = true; finishScan(); desiredPort = 0; desired = ""; reconcile();});
    }
}
