using System;
using System.Text;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using CaseCoop.Net;
using UnityEngine;

namespace CaseCoop.Discovery
{
    // Unity main thread. DNS-SD records are hints. Joining still uses session authentication.
    public sealed class RoomDiscovery : IDisposable
    {
        readonly LanSession session;
        string advertisedName;
        bool advertisedStarted, advertisedLocked;
        int advertisedCount;
        int port;
        bool browsing;
        int scanGeneration;
        float stopAt;
#if UNITY_ANDROID && !UNITY_EDITOR
        AndroidJavaObject android;
#elif UNITY_IOS && !UNITY_EDITOR
        [DllImport("__Internal")] static extern void CaseRoomPublish(int port, string description);
        [DllImport("__Internal")] static extern void CaseRoomScan();
        [DllImport("__Internal")] static extern void CaseRoomStopScan();
        [DllImport("__Internal")] static extern int CaseRoomRead(IntPtr buffer, int capacity);
        [DllImport("__Internal")] static extern void CaseRoomReset();
        readonly byte[] bytes = new byte[1024];
#endif
        public RoomDiscovery(LanSession session)
        {
            this.session = session;
#if UNITY_ANDROID && !UNITY_EDITOR
            using (var unity = new AndroidJavaClass("com.unity3d.player.UnityPlayer"))
            using (var activity = unity.GetStatic<AndroidJavaObject>("currentActivity"))
                android = new AndroidJavaObject("org.casecoop.discovery.RoomBrowser", activity);
#endif
        }

        public void Browse()
        {
            if (browsing && scanGeneration == session.DiscoveryGeneration) return;
            if (browsing) StopScan();
            scanGeneration = session.DiscoveryGeneration;
            stopAt = Time.realtimeSinceStartup + LanSession.DiscoveryWindowSeconds;
            browsing = true;
#if UNITY_ANDROID && !UNITY_EDITOR
            android.Call("scan");
#elif UNITY_IOS && !UNITY_EDITOR
            CaseRoomScan();
#endif
        }

        public void Pump()
        {
            var hosting = session.IsHost && session.Connected;
            var nextName = hosting ? session.RoomName : null;
            var nextPort = hosting ? session.Port : 0;
            if (port != nextPort || advertisedName != nextName || (hosting &&
                (advertisedCount != session.OnlineCount || advertisedStarted != session.Started || advertisedLocked != session.Locked)))
            {
                port = nextPort;
                advertisedName = nextName;
                advertisedCount = session.OnlineCount;
                advertisedStarted = session.Started;
                advertisedLocked = session.Locked;
                var next = hosting ? Compose(nextName, advertisedCount, advertisedStarted, advertisedLocked) : "";
#if UNITY_ANDROID && !UNITY_EDITOR
                android.Call("publish", port, next ?? "");
#elif UNITY_IOS && !UNITY_EDITOR
                CaseRoomPublish(port, next ?? "");
#endif
            }
            if (!browsing) return;
            if (scanGeneration != session.DiscoveryGeneration) { StopScan(); return; }
            for (var i = 0; i < 16; i++)
            {
                string row = null;
#if UNITY_ANDROID && !UNITY_EDITOR
                row = android.Call<string>("read");
#elif UNITY_IOS && !UNITY_EDITOR
                var pinned = GCHandle.Alloc(bytes, GCHandleType.Pinned);
                try {
                    int n = CaseRoomRead(pinned.AddrOfPinnedObject(), bytes.Length);
                    if (n > 0) row = Encoding.UTF8.GetString(bytes, 0, n);
                } finally { pinned.Free(); }
#endif
                if (row == null) break;
                Accept(row);
            }
            if (Time.realtimeSinceStartup >= stopAt) StopScan();
        }

        void StopScan()
        {
            browsing = false;
#if UNITY_ANDROID && !UNITY_EDITOR
            android.Call("stopScan");
#elif UNITY_IOS && !UNITY_EDITOR
            CaseRoomStopScan();
#endif
        }

        static string Compose(string name, int count, bool started, bool locked)
        {
            return string.Join("|", "1", count.ToString(System.Globalization.CultureInfo.InvariantCulture),
                started ? "1" : "0", locked ? "1" : "0", Convert.ToBase64String(Encoding.UTF8.GetBytes(name)));
        }

        void Accept(string row)
        {
            var fields = row.Split('|');
            if (fields.Length != 7 || fields[2] != "1" ||
                !IPAddress.TryParse(fields[0], out var ip) || ip.AddressFamily != AddressFamily.InterNetwork ||
                !int.TryParse(fields[1], out var p) || p < 1 || p > 65535 ||
                !int.TryParse(fields[3], out var count) || count < 0 ||
                !(fields[4] == "0" || fields[4] == "1") || !(fields[5] == "0" || fields[5] == "1") ||
                fields[6].Length > 200) return;
            try {
                var name = new UTF8Encoding(false, true).GetString(Convert.FromBase64String(fields[6]));
                if (!string.IsNullOrWhiteSpace(name))
                    session.ReportRoom(ip.ToString(), p, name, count, fields[4] == "1", fields[5] == "1");
            } catch (FormatException) {} catch (DecoderFallbackException) {}
        }

        public void Dispose()
        {
#if UNITY_ANDROID && !UNITY_EDITOR
            if (android != null) { android.Call("close"); android.Dispose(); android = null; }
#elif UNITY_IOS && !UNITY_EDITOR
            CaseRoomReset();
#endif
        }
    }
}
