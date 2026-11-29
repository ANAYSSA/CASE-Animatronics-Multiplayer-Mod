using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net.Sockets;
using System.Text;

namespace CaseCoop.Net
{
    internal enum Message : byte { Challenge = 1, Login, Welcome, Member, Start, Input, World, Reject, Heartbeat }

    // All reads and writes run from Pump. Neither an incomplete frame nor a slow receiver
    // can block the Unity thread. Only the latest unsent whole-world snapshot matters.
    internal sealed class LanWire : IDisposable
    {
        internal const int MaxInput = 16 * 1024;
        internal const int MaxWorld = 1024 * 1024;
        internal static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);
        internal static double Now { get { return Stopwatch.GetTimestamp() / (double)Stopwatch.Frequency; } }

        internal readonly Socket Socket;
        internal string Nonce;
        internal string Player;
        internal bool Closing;
        internal bool Dead;
        internal readonly double Opened = Now;
        internal double LastReceive = Now;
        internal double LastHeartbeat = Now;
        readonly int maxInbound;
        readonly Queue<byte[]> pending = new Queue<byte[]>();
        readonly byte[] header = new byte[4];
        byte[] inbound, sending, nextWorld;
        int headerBytes, bodyBytes, sentBytes, queuedBytes;

        internal LanWire(Socket socket, int maxInbound)
        {
            Socket = socket;
            this.maxInbound = maxInbound;
            socket.NoDelay = true;
            socket.Blocking = false;
        }

        internal static byte[] Pack(Message kind, string text)
        {
            int count = Utf8.GetByteCount(text);
            int limit = kind == Message.World ? MaxWorld : MaxInput;
            if (count > limit) throw new ArgumentException("Слишком большое сетевое сообщение.");
            int length = count + 1;
            byte[] frame = new byte[4 + length];
            frame[0] = (byte)(length >> 24);
            frame[1] = (byte)(length >> 16);
            frame[2] = (byte)(length >> 8);
            frame[3] = (byte)length;
            frame[4] = (byte)kind;
            Utf8.GetBytes(text, 0, text.Length, frame, 5);
            return frame;
        }

        internal void Queue(byte[] frame)
        {
            if (Dead) return;
            if ((Message)frame[4] == Message.World) { nextWorld = frame; return; }
            if (frame.Length + queuedBytes > 4 * MaxWorld) { Dead = true; return; }
            pending.Enqueue(frame);
            queuedBytes += frame.Length;
        }

        internal void Flush()
        {
            int budget = 256 * 1024;
            for (int calls = 0; calls < 128 && budget > 0 && !Dead; calls++)
            {
                if (sending == null)
                {
                    if (pending.Count > 0)
                    {
                        sending = pending.Dequeue();
                        queuedBytes -= sending.Length;
                    }
                    else { sending = nextWorld; nextWorld = null; }
                    if (sending == null) break;
                    sentBytes = 0;
                }
                SocketError error;
                int n = Socket.Send(sending, sentBytes, Math.Min(budget, sending.Length - sentBytes), SocketFlags.None, out error);
                if (WouldBlock(error)) break;
                if (error != SocketError.Success || n == 0) { Dead = true; break; }
                budget -= n;
                sentBytes += n;
                if (sentBytes == sending.Length) sending = null;
            }
            if (Closing && sending == null && pending.Count == 0 && nextWorld == null) Dead = true;
        }

        internal void Read(Action<LanWire, Message, string> receive)
        {
            int budget = 256 * 1024;
            for (int calls = 0; calls < 128 && budget > 0 && !Dead && !Closing; calls++)
            {
                if (!Socket.Poll(0, SelectMode.SelectRead)) break;
                byte[] dest = inbound ?? header;
                int offset = inbound == null ? headerBytes : bodyBytes;
                SocketError error;
                int n = Socket.Receive(dest, offset, Math.Min(budget, dest.Length - offset), SocketFlags.None, out error);
                if (WouldBlock(error)) break;
                if (error != SocketError.Success || n == 0) { Dead = true; break; }
                budget -= n;
                if (inbound == null)
                {
                    headerBytes += n;
                    if (headerBytes != 4) continue;
                    int len = header[0] << 24 | header[1] << 16 | header[2] << 8 | header[3];
                    if (len < 1 || len > maxInbound + 1) throw new InvalidDataException("Недопустимый размер пакета.");
                    inbound = new byte[len];
                    headerBytes = bodyBytes = 0;
                }
                else
                {
                    bodyBytes += n;
                    if (bodyBytes != inbound.Length) continue;
                    Message kind = (Message)inbound[0];
                    if (kind != Message.World && bodyBytes > MaxInput + 1) throw new InvalidDataException();
                    string text = Utf8.GetString(inbound, 1, bodyBytes - 1);
                    inbound = null;
                    LastReceive = Now;
                    receive(this, kind, text);
                }
            }
        }

        static bool WouldBlock(SocketError e)
        {
            return e == SocketError.WouldBlock || e == SocketError.IOPending || e == SocketError.NoBufferSpaceAvailable;
        }

        public void Dispose() { Dead = true; Socket.Close(); }
    }
}
