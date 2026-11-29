using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Threading;
using CaseCoop.Net;
using CaseCoop.UI;

internal static class Program
{
    static readonly List<LanSession> Sessions = new List<LanSession>();
    static LanSession Session()
    {
        var session = new LanSession();
        Sessions.Add(session);
        return session;
    }

    static void Assert(bool condition, string expected)
    {
        if (!condition) throw new Exception(expected);
    }

    static void Until(Func<bool> predicate, string expected)
    {
        var timer = Stopwatch.StartNew();
        while (timer.Elapsed.TotalSeconds < 12)
        {
            foreach (var session in Sessions) session.Pump();
            if (predicate()) return;
            Thread.Sleep(2);
        }
        throw new Exception("Timed out waiting for " + expected + ": " + string.Join(" | ", Sessions.Select(s => s.Status)));
    }

    static void CheckForbidden(Action action)
    {
        try { action(); }
        catch (InvalidOperationException) { return; }
        throw new Exception("Client performed a host-only action");
    }

    static void Main()
    {
        try
        {
            Assert(RoomAddress.TryParse("192.168.1.77:31400", out var ip, out var port) &&
                ip == "192.168.1.77" && port == 31400, "Custom port in the join form");
            Assert(RoomAddress.TryParse("192.168.1.77", out ip, out port) &&
                port == LanSession.DefaultPort, "Default join port");
            Assert(!RoomAddress.TryParse("192.168.1.77:65536", out ip, out port) &&
                !RoomAddress.TryParse("127.1", out ip, out port), "Reject invalid IPv4 endpoints");
            var host = Session();
            host.Host("Ведущий", "Ночная смена", "дверь", 0);
            var first = Session();
            first.Discover();
            Until(() => first.Rooms.Any(r => r.Address == "127.0.0.1" && r.Port == host.Port && r.Locked && r.Name == host.RoomName && r.Players == 1),
                "a matching UDP discovery reply");
            first.ReportRoom("10.123.1.2", 1000, "Native", 1, false, false);
            Assert(first.Rooms.Any(r => r.Address == "10.123.1.2"), "Native discovery merge");
            int generation = first.DiscoveryGeneration;
            first.Discover();
            Assert(first.DiscoveryGeneration == generation &&
                first.Rooms.Any(r => r.Address == "127.0.0.1" && r.Port == host.Port) &&
                first.Rooms.Any(r => r.Address == "10.123.1.2"), "Immediate refresh preserves UDP and native rooms");
            first.Leave();
            first.Discover();
            Assert(first.DiscoveryGeneration != generation && first.Rooms.Length == 0, "New discovery clears stale native rooms");
            Until(() => first.Rooms.Any(r => r.Port == host.Port), "UDP rediscovery after reset");

            var wrong = Session();
            wrong.Join("127.0.0.1", "Неверный пароль", "wrong", host.Port);
            Until(() => !wrong.Connecting, "wrong password rejection");
            Assert(!wrong.Connected && wrong.Status.Contains("пароль") && host.Players.Length == 1, "Reject unauthenticated clients");

            var second = Session();
            first.Join("127.0.0.1", "Игрок", "дверь", host.Port);
            second.Join("127.0.0.1", "Игрок", "дверь", host.Port);
            Until(() => first.Players.Length == 3 && second.Players.Length == 3, "distinct players with the same name");
            Assert(first.LocalId != second.LocalId, "Same name must not share an identity");
            CheckForbidden(() => first.StartGame());
            CheckForbidden(() => first.PublishWorld("fake"));
            CheckForbidden(() => first.SendCommand("move"));

            var commands = new List<string>();
            host.CommandReceived += (id, text) => commands.Add(id + "/" + text);
            var firstSnapshots = new List<string>();
            first.WorldReceived += snapshot => firstSnapshots.Add(snapshot);
            host.StartGame();
            Until(() => first.Started && second.Started, "replicated host start");
            first.SendCommand("двигаться");
            second.SendCommand("открыть дверь");
            host.SendCommand("host action");
            Until(() => commands.Count == 3, "commands at the host");
            Assert(commands.Contains(first.LocalId + "/двигаться") && commands.Contains(second.LocalId + "/открыть дверь") &&
                commands.Contains("host/host action"), "Authoritative sender IDs");
            string state = new string('я', 300000);
            host.PublishWorld("superseded");
            host.PublishWorld(state);
            Until(() => first.LatestWorld == state && second.LatestWorld == state, "fragmented large snapshot transfer");
            Assert(firstSnapshots.Count == 1 && firstSnapshots[0] == state, "Superseded unsent world is coalesced");
            try { host.PublishWorld(new string('a', 1024 * 1024 + 1)); throw new Exception("Oversized outbound snapshot accepted"); }
            catch (ArgumentException) { }

            var late = Session();
            late.Join("127.0.0.1", "Late arrival", "дверь", host.Port);
            Until(() => late.Started && late.LatestWorld == state && first.Players.Length == 4, "late join receives current world");
            string id = first.LocalId;
            first.Reconnect();
            Until(() => first.Started && firstSnapshots.Count == 2 && first.LatestWorld == state && first.Players.Length == 4 && first.Players.All(p => p.Online),
                "reconnect under original identity");
            Assert(first.LocalId == id && host.Players.Length == 4, "Reconnect keeps identity and seat");
            host.PublishWorld("updated after reconnect");
            Until(() => first.LatestWorld == host.LatestWorld && late.LatestWorld == host.LatestWorld, "continued replication");
            late.Leave();
            Until(() => first.Players.Count(p => p.Online) == 3 && host.OnlineCount == 3 && host.Players.Count(p => !p.Online) == 1, "offline presence");

            host.Leave();
            Until(() => !first.Connected && !second.Connected, "host disconnect");
            Assert(!first.Started && first.LocalId == id, "Unexpected disconnect retains resume identity");
            host.Host("New host", "No password", "", 0);
            host.StartGame();
            Assert(host.Started && host.Players.Length == 1, "Host can start alone");
            late.Join("127.0.0.1", "No password player", "", host.Port);
            Until(() => late.Started && late.Connected, "join open started room");
            Assert(late.LatestWorld == "" && late.Players.Length == 2, "New session has no previous world or players");

            var group = new List<LanSession> { late };
            for (int i = 0; i < 8; i++)
            {
                var client = Session();
                client.Join("127.0.0.1", "Guest " + i, "", host.Port);
                group.Add(client);
            }
            Until(() => host.OnlineCount == 10 && group.All(c => c.Started && c.OnlineCount == 10),
                "nine clients in a ten-player room");
            host.PublishWorld("ten-player world");
            Until(() => group.All(c => c.LatestWorld == "ten-player world"), "ten-player state broadcast");

            Console.WriteLine("PASS: real IPv4 UDP + TCP discovery, native room merge, repeated refresh, password rejection, ten-player room, duplicate names, authority, commands, 600 KB snapshots, late join, reconnect and host teardown.");
        }
        finally { foreach (var session in Sessions) session.Dispose(); }
    }
}
