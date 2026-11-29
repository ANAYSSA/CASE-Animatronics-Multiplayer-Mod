using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Text;

namespace CaseCoop.Net
{
    public sealed class LanRoom
    {
        public string Address { get; internal set; }
        public int Port { get; internal set; }
        public string Name { get; internal set; }
        public int Players { get; internal set; }
        public bool Started { get; internal set; }
        public bool Locked { get; internal set; }
    }

    public sealed partial class LanSession
    {
        public const int DefaultPort = 47772;
        public const int DiscoveryPort = 47773;
        internal const int DiscoveryWindowSeconds = 8;
        internal int DiscoveryGeneration { get; private set; }
        double refreshUntil;
        const string Query = "CASECOOP/1?";
        const string Reply = "CASECOOP/1!";
        readonly Dictionary<string, LanRoom> rooms = new Dictionary<string, LanRoom>();
        UdpClient responder, browser;
#if !UNITY_IOS || UNITY_EDITOR
        double searchUntil, nextQuery;
#endif
        public LanRoom[] Rooms { get { return rooms.Values.OrderBy(r => r.Name).ThenBy(r => r.Address).ToArray(); } }

        public static string[] LocalAddresses()
        {
            var result = new List<string>();
            try
            {
                foreach (NetworkInterface device in NetworkInterface.GetAllNetworkInterfaces())
                {
                    if (device.OperationalStatus != OperationalStatus.Up || device.NetworkInterfaceType == NetworkInterfaceType.Loopback) continue;
                    foreach (var entry in device.GetIPProperties().UnicastAddresses)
                    {
                        IPAddress ip = entry.Address;
                        if (ip.AddressFamily == AddressFamily.InterNetwork && !IPAddress.IsLoopback(ip)) result.Add(ip.ToString());
                    }
                }
            }
            catch (NetworkInformationException) { }
            catch (NotImplementedException) { }
            catch (PlatformNotSupportedException) { }
            return result.Distinct().ToArray();
        }

        public void Discover()
        {
            CheckActive();
            // Bonjour reports each resolved service once per browse. Repeating refresh
            // during the same window can re-query UDP while keeping both sets of rows.
            double now = LanWire.Now;
            if (now >= refreshUntil)
            {
                rooms.Clear();
                DiscoveryGeneration++;
                refreshUntil = now + DiscoveryWindowSeconds;
            }
#if !UNITY_IOS || UNITY_EDITOR
            if (browser != null) browser.Close();
            browser = null;
            try
            {
                browser = new UdpClient(new IPEndPoint(IPAddress.Any, 0));
                browser.EnableBroadcast = true;
                browser.Client.Blocking = false;
                searchUntil = LanWire.Now + 3;
                nextQuery = 0;
            }
            catch (SocketException) { if (browser != null) browser.Close(); browser = null; }
#endif
            Notify();
        }

        // Native Bonjour / Android NSD resolve the service before supplying its IPv4 endpoint here.
        public void ReportRoom(string address, int port, string name, int players, bool started, bool locked)
        {
            IPAddress ip;
            if (!IPAddress.TryParse(address, out ip) || ip.AddressFamily != AddressFamily.InterNetwork ||
                port < 1 || port > 65535 || players < 0 || !ValidName(name, 48)) return;
            string key = ip + ":" + port;
            LanRoom previous;
            if (rooms.TryGetValue(key, out previous) && previous.Name == name && previous.Players == players &&
                previous.Started == started && previous.Locked == locked) return;
            rooms[key] = new LanRoom { Address = ip.ToString(), Port = port, Name = name, Players = players, Started = started, Locked = locked };
            Notify();
        }

        void OpenDiscovery()
        {
#if !UNITY_IOS || UNITY_EDITOR
            try
            {
                responder = new UdpClient(AddressFamily.InterNetwork);
                responder.Client.SetSocketOption(SocketOptionLevel.Socket, SocketOptionName.ReuseAddress, true);
                responder.Client.Bind(new IPEndPoint(IPAddress.Any, DiscoveryPort));
                responder.Client.Blocking = false;
            }
            catch (SocketException) { if (responder != null) responder.Close(); responder = null; }
#endif
        }

        void PumpDiscovery()
        {
#if !UNITY_IOS || UNITY_EDITOR
            if (responder != null) ReceiveDiscovery(responder, true);
            if (browser == null) return;
            double now = LanWire.Now;
            if (now >= searchUntil) { browser.Close(); browser = null; return; }
            if (now >= nextQuery)
            {
                nextQuery = now + 0.8;
                byte[] bytes = Encoding.ASCII.GetBytes(Query);
                foreach (IPAddress dest in new[] { IPAddress.Broadcast, IPAddress.Loopback })
                {
                    try { browser.Send(bytes, bytes.Length, new IPEndPoint(dest, DiscoveryPort)); }
                    catch (SocketException) { }
                }
            }
            ReceiveDiscovery(browser, false);
#endif
        }

        void ReceiveDiscovery(UdpClient udp, bool answer)
        {
            try
            {
                for (int i = 0; i < 16 && udp.Client.Poll(0, SelectMode.SelectRead); i++)
                {
                    var sender = new IPEndPoint(IPAddress.Any, 0);
                    byte[] bytes = udp.Receive(ref sender);
                    if (bytes.Length > 512) continue;
                    string body = LanWire.Utf8.GetString(bytes);
                    if (answer)
                    {
                        if (body != Query) continue;
                        string reply = string.Join("\0", new[] { Reply, Port.ToString(CultureInfo.InvariantCulture), RoomName,
                            OnlineCount.ToString(CultureInfo.InvariantCulture), Started ? "1" : "0", Locked ? "1" : "0" });
                        byte[] data = LanWire.Utf8.GetBytes(reply);
                        udp.Send(data, data.Length, sender);
                    }
                    else
                    {
                        string[] f = body.Split('\0');
                        int port, players;
                        if (f.Length != 6 || f[0] != Reply || !int.TryParse(f[1], NumberStyles.None, CultureInfo.InvariantCulture, out port) ||
                            !int.TryParse(f[3], NumberStyles.None, CultureInfo.InvariantCulture, out players) ||
                            !Flag(f[4]) || !Flag(f[5])) continue;
                        ReportRoom(sender.Address.ToString(), port, f[2], players, f[4] == "1", f[5] == "1");
                    }
                }
            }
            catch (SocketException) { }
            catch (DecoderFallbackException) { }
        }

        void CloseDiscovery()
        {
            if (browser != null) browser.Close();
            if (responder != null) responder.Close();
            browser = responder = null;
            refreshUntil = 0;
            DiscoveryGeneration++;
            rooms.Clear();
        }
    }
}
