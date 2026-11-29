using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;

namespace CaseCoop.Net
{
    public sealed class LanPlayer
    {
        public string Id { get; internal set; }
        public string Name { get; internal set; }
        public bool Online { get; internal set; }
    }

    // Call public methods and Pump on the same thread. No background callback touches game objects.
    public sealed partial class LanSession : IDisposable
    {
        readonly List<LanWire> peers = new List<LanWire>();
        readonly Dictionary<string, LanPlayer> members = new Dictionary<string, LanPlayer>();
        TcpListener listener;
        Socket dialing;
        IAsyncResult attempt;
        RSA identity;
        string secret = "", username = "", address = "", roomId = "";
        double dialTime;
        bool disposed, dirty, hasWorld;

        public bool IsHost { get { return listener != null; } }
        public bool Connected { get; private set; }
        public bool Connecting { get; private set; }
        public bool Started { get; private set; }
        public bool Locked { get; private set; }
        public string LocalId { get; private set; }
        public string RoomName { get; private set; }
        public string LatestWorld { get; private set; }
        public string Status { get; private set; }
        public int Port { get; private set; }
        public int OnlineCount { get; private set; }
        public LanPlayer[] Players { get { return members.Values.OrderBy(p => p.Id == "host" ? 0 : 1).ThenBy(p => p.Name).ThenBy(p => p.Id).ToArray(); } }

        public event Action Changed;
        public event Action<string, string> CommandReceived;
        public event Action<string> WorldReceived;

        public LanSession() { LocalId = RoomName = LatestWorld = ""; Status = "Локальная сеть"; }

        public void Host(string playerName, string roomName, string password = "", int port = DefaultPort)
        {
            CheckActive();
            playerName = CleanName(playerName, 32);
            roomName = CleanName(roomName, 48);
            CheckPassword(password);
            CheckPort(port, true);
            ResetSession();
            var server = new TcpListener(IPAddress.Any, port);
            try { server.Start(); }
            catch { server.Stop(); throw; }
            listener = server;
            username = playerName;
            RoomName = roomName;
            secret = password;
            Locked = password.Length > 0;
            Port = ((IPEndPoint)server.LocalEndpoint).Port;
            LocalId = "host";
            roomId = Guid.NewGuid().ToString("N");
            SetMember(LocalId, username, true);
            Connected = true;
            Status = "Лобби создано";
            OpenDiscovery();
            Notify();
        }

        public void Join(string address, string playerName, string password = "", int port = DefaultPort)
        {
            CheckActive();
            IPAddress ip;
            if (!IPAddress.TryParse(address, out ip) || ip.AddressFamily != AddressFamily.InterNetwork)
                throw new ArgumentException("Введите IPv4-адрес ведущего.");
            playerName = CleanName(playerName, 32);
            CheckPassword(password);
            CheckPort(port, false);
            ResetSession();
            this.address = ip.ToString();
            username = playerName;
            secret = password;
            Port = port;
            BeginDial();
        }

        public void Reconnect()
        {
            CheckActive();
            if (address.Length == 0 || IsHost) throw new InvalidOperationException("Нет предыдущего подключения.");
            // Replacing a half-open connection is safe because the same private key must sign a fresh challenge.
            CloseConnections();
            members.Clear();
            OnlineCount = 0;
            BeginDial();
        }

        void BeginDial()
        {
            if (identity == null)
            {
                identity = RSA.Create();
                identity.KeySize = 2048;
            }
            Started = Connected = false;
            Connecting = true;
            Status = "Подключение…";
            try
            {
                dialing = new Socket(AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Tcp);
                attempt = dialing.BeginConnect(new IPEndPoint(IPAddress.Parse(address), Port), null, null);
                dialTime = LanWire.Now;
            }
            catch (SocketException) { ClientLost("Не удалось подключиться к ведущему."); }
            Notify();
        }

        public void StartGame()
        {
            if (!IsHost) throw new InvalidOperationException("Только ведущий может начать игру.");
            if (Started) return;
            Started = true;
            Status = "Игра идёт";
            Broadcast(LanWire.Pack(Message.Start, ""));
            Notify();
        }

        public void SendCommand(string command)
        {
            if (!Connected || !Started) throw new InvalidOperationException("Игра ещё не началась.");
            if (command == null) throw new ArgumentNullException("command");
            if (IsHost)
            {
                if (LanWire.Utf8.GetByteCount(command) > LanWire.MaxInput) throw new ArgumentException("Слишком большая команда.");
                var handler = CommandReceived;
                if (handler != null) handler(LocalId, command);
            }
            else peers[0].Queue(LanWire.Pack(Message.Input, command));
        }

        public void PublishWorld(string world)
        {
            if (!IsHost || !Started) throw new InvalidOperationException("Мир публикует ведущий после начала игры.");
            if (world == null) throw new ArgumentNullException("world");
            byte[] frame = LanWire.Pack(Message.World, world);
            LatestWorld = world;
            hasWorld = true;
            Broadcast(frame);
        }

        public void Pump()
        {
            CheckActive();
            PumpDiscovery();
            if (listener != null)
            {
                for (int i = 0; i < 16 && listener.Pending(); i++)
                {
                    var peer = new LanWire(listener.AcceptSocket(), LanWire.MaxInput);
                    peer.Nonce = "CASECOOP/1:" + roomId + ":" + Guid.NewGuid().ToString("N");
                    peer.Queue(LanWire.Pack(Message.Challenge, peer.Nonce));
                    peers.Add(peer);
                }
            }
            if (dialing != null) PumpDial();
            // A callback may synchronously leave the room. Iterate a snapshot and ignore disposed peers.
            foreach (LanWire peer in peers.ToArray())
            {
                if (!peer.Dead)
                {
                    try
                    {
                        peer.Read(Receive);
                        if (!peer.Dead) Maintain(peer);
                    }
                    catch (SocketException) { peer.Dead = true; }
                    catch (InvalidDataException) { peer.Dead = true; }
                    catch (DecoderFallbackException) { peer.Dead = true; }
                    catch (CryptographicException) { peer.Dead = true; }
                    catch (FormatException) { peer.Dead = true; }
                }
                if (peer.Dead && peers.Remove(peer)) Remove(peer);
            }
            if (dirty) { dirty = false; Notify(); }
        }

        void PumpDial()
        {
            if (!attempt.IsCompleted)
            {
                if (LanWire.Now - dialTime > 10) ClientLost("Истекло время подключения.");
                return;
            }
            try
            {
                dialing.EndConnect(attempt);
                peers.Add(new LanWire(dialing, LanWire.MaxWorld));
                dialing = null;
                attempt = null;
            }
            catch (SocketException) { ClientLost("Не удалось подключиться к ведущему."); }
        }

        void Maintain(LanWire peer)
        {
            double now = LanWire.Now;
            if ((peer.Player == null && now - peer.Opened > 12) || now - peer.LastReceive > 30)
            {
                peer.Dead = true;
                return;
            }
            if (peer.Player != null && now - peer.LastHeartbeat >= 3)
            {
                peer.LastHeartbeat = now;
                peer.Queue(LanWire.Pack(Message.Heartbeat, ""));
            }
            peer.Flush();
        }

        void Receive(LanWire peer, Message kind, string body)
        {
            if (kind == Message.Heartbeat && peer.Player != null && body.Length == 0) return;
            if (IsHost)
            {
                if (peer.Player == null && kind == Message.Login) AcceptLogin(peer, body);
                else if (peer.Player != null && kind == Message.Input && Started)
                {
                    var handler = CommandReceived;
                    if (handler != null) handler(peer.Player, body);
                }
                else throw new InvalidDataException();
                return;
            }
            switch (kind)
            {
                case Message.Challenge:
                    if (!Connecting || peer.Nonce != null) throw new InvalidDataException();
                    AnswerChallenge(peer, body);
                    break;
                case Message.Reject:
                    if (!Connecting || body.Length > 128) throw new InvalidDataException();
                    ClientLost("Вход отклонён. Проверьте пароль.");
                    break;
                case Message.Welcome:
                    if (!Connecting || peer.Nonce == null) throw new InvalidDataException();
                    string[] welcome = Fields(body, 3);
                    if (welcome[0] != IdentityId(identity.ExportParameters(false).Modulus) || !ValidName(welcome[1], 48) || !Flag(welcome[2])) throw new InvalidDataException();
                    LocalId = welcome[0];
                    RoomName = welcome[1];
                    Locked = welcome[2] == "1";
                    peer.Player = "host";
                    Connecting = false;
                    Connected = true;
                    Status = "В лобби";
                    dirty = true;
                    break;
                case Message.Member:
                    if (!Connected) throw new InvalidDataException();
                    string[] member = Fields(body, 3);
                    if (!ValidId(member[0]) || !ValidName(member[1], 32) || !Flag(member[2])) throw new InvalidDataException();
                    SetMember(member[0], member[1], member[2] == "1");
                    dirty = true;
                    break;
                case Message.Start:
                    if (!Connected || Started || body.Length != 0) throw new InvalidDataException();
                    Started = true;
                    Status = "Игра идёт";
                    dirty = true;
                    break;
                case Message.World:
                    if (!Started) throw new InvalidDataException();
                    LatestWorld = body;
                    var handler = WorldReceived;
                    if (handler != null) handler(body);
                    break;
                default: throw new InvalidDataException();
            }
        }

        void AnswerChallenge(LanWire peer, string challenge)
        {
            string[] parts = challenge.Split(':');
            Guid session, nonce;
            if (parts.Length != 3 || parts[0] != "CASECOOP/1" || !Guid.TryParseExact(parts[1], "N", out session) ||
                !Guid.TryParseExact(parts[2], "N", out nonce)) throw new InvalidDataException();
            if (roomId != parts[1]) LatestWorld = "";
            roomId = parts[1];
            peer.Nonce = challenge;
            RSAParameters key = identity.ExportParameters(false);
            string modulus = Convert.ToBase64String(key.Modulus);
            string exponent = Convert.ToBase64String(key.Exponent);
            byte[] material = LoginMaterial(challenge, username, modulus, exponent);
            byte[] signature = identity.SignData(material, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
            peer.Queue(LanWire.Pack(Message.Login, string.Join("\0", new[] { username, modulus, exponent,
                Convert.ToBase64String(PasswordProof(material)), Convert.ToBase64String(signature) })));
        }

        void AcceptLogin(LanWire peer, string body)
        {
            if (peer.Nonce == null || body.Length > 1024) throw new InvalidDataException();
            string[] f = Fields(body, 5);
            if (!ValidName(f[0], 32) || f[1].Length != 344 || f[2] != "AQAB" || f[3].Length != 44 || f[4].Length != 344) throw new InvalidDataException();
            byte[] material = LoginMaterial(peer.Nonce, f[0], f[1], f[2]);
            peer.Nonce = null;
            if (!Equal(PasswordProof(material), Convert.FromBase64String(f[3])))
            {
                peer.Queue(LanWire.Pack(Message.Reject, "password"));
                peer.Closing = true;
                return;
            }
            byte[] modulus = Convert.FromBase64String(f[1]);
            if (modulus.Length != 256) throw new InvalidDataException();
            using (var key = RSA.Create())
            {
                key.ImportParameters(new RSAParameters { Modulus = modulus, Exponent = Convert.FromBase64String(f[2]) });
                if (!key.VerifyData(material, Convert.FromBase64String(f[4]), HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1))
                    throw new InvalidDataException();
            }
            string id = IdentityId(modulus);
            foreach (LanWire old in peers)
                if (old.Player == id) { old.Player = null; old.Dead = true; }
            peer.Player = id;
            SetMember(id, f[0], true);
            peer.Queue(LanWire.Pack(Message.Welcome, id + "\0" + RoomName + "\0" + (Locked ? "1" : "0")));
            foreach (LanPlayer member in members.Values) peer.Queue(MemberFrame(member));
            Broadcast(MemberFrame(members[id]), peer);
            if (Started) peer.Queue(LanWire.Pack(Message.Start, ""));
            if (Started && hasWorld) peer.Queue(LanWire.Pack(Message.World, LatestWorld));
            dirty = true;
        }

        static byte[] LoginMaterial(string nonce, string name, string modulus, string exponent)
        {
            return LanWire.Utf8.GetBytes(string.Join("\0", new[] { nonce, name, modulus, exponent }));
        }

        byte[] PasswordProof(byte[] data)
        {
            using (var hmac = new HMACSHA256(LanWire.Utf8.GetBytes(secret))) return hmac.ComputeHash(data);
        }

        static bool Equal(byte[] a, byte[] b)
        {
            if (a.Length != b.Length) return false;
            int difference = 0;
            for (int i = 0; i < a.Length; i++) difference |= a[i] ^ b[i];
            return difference == 0;
        }

        static string IdentityId(byte[] modulus)
        {
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(modulus), 0, 16).Replace("-", "").ToLowerInvariant();
        }

        static bool ValidId(string id)
        {
            Guid parsed;
            return id == "host" || Guid.TryParseExact(id, "N", out parsed);
        }
        static bool Flag(string s) { return s == "0" || s == "1"; }
        static string[] Fields(string body, int count)
        {
            string[] parts = body.Split(new[] { '\0' }, count + 1);
            if (parts.Length != count) throw new InvalidDataException();
            return parts;
        }
        static bool ValidName(string name, int max)
        {
            return !string.IsNullOrWhiteSpace(name) && name.Length <= max && name == name.Trim() && !name.Any(char.IsControl);
        }
        static string CleanName(string name, int max)
        {
            name = (name ?? "").Trim();
            if (!ValidName(name, max)) throw new ArgumentException("Введите имя длиной от 1 до " + max + " знаков.");
            return name;
        }
        static void CheckPort(int port, bool host)
        {
            if (port < (host ? 0 : 1) || port > 65535) throw new ArgumentOutOfRangeException("port");
        }
        static void CheckPassword(string password)
        {
            if (password == null || password.Length > 128) throw new ArgumentException("Максимальная длина пароля — 128 знаков.");
        }

        void SetMember(string id, string name, bool online)
        {
            LanPlayer previous;
            bool wasOnline = members.TryGetValue(id, out previous) && previous.Online;
            if (online != wasOnline) OnlineCount += online ? 1 : -1;
            members[id] = new LanPlayer { Id = id, Name = name, Online = online };
        }
        static byte[] MemberFrame(LanPlayer member)
        {
            return LanWire.Pack(Message.Member, member.Id + "\0" + member.Name + "\0" + (member.Online ? "1" : "0"));
        }
        void Broadcast(byte[] frame, LanWire except = null)
        {
            foreach (LanWire p in peers) if (p != except && p.Player != null && !p.Dead) p.Queue(frame);
        }
        void Remove(LanWire peer)
        {
            peer.Dispose();
            if (!IsHost)
            {
                ClientLost("Связь с ведущим потеряна.");
                return;
            }
            LanPlayer member;
            if (peer.Player != null && members.TryGetValue(peer.Player, out member))
            {
                SetMember(member.Id, member.Name, false);
                Broadcast(MemberFrame(members[member.Id]));
                dirty = true;
            }
        }
        void ClientLost(string reason)
        {
            CloseConnections();
            Connected = Connecting = Started = false;
            members.Clear();
            OnlineCount = 0;
            Status = reason;
            dirty = true;
        }
        void CloseConnections()
        {
            if (dialing != null) dialing.Close();
            dialing = null;
            attempt = null;
            foreach (LanWire peer in peers) peer.Dispose();
            peers.Clear();
        }
        void ResetSession()
        {
            CloseConnections();
            if (listener != null) listener.Stop();
            listener = null;
            CloseDiscovery();
            members.Clear();
            OnlineCount = 0;
            address = username = secret = roomId = LocalId = RoomName = LatestWorld = "";
            Port = 0;
            Started = Connected = Connecting = Locked = dirty = hasWorld = false;
        }
        public void Leave()
        {
            CheckActive();
            ResetSession();
            Status = "Вы вышли из лобби";
            Notify();
        }
        void Notify() { var changed = Changed; if (changed != null) changed(); }
        void CheckActive() { if (disposed) throw new ObjectDisposedException("LanSession"); }
        public void Dispose()
        {
            if (disposed) return;
            ResetSession();
            if (identity != null) identity.Dispose();
            disposed = true;
        }
    }
}
