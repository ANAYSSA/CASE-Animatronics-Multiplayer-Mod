using System.Globalization;
using System.Net;
using CaseCoop.Net;

namespace CaseCoop.UI
{
    internal static class RoomAddress
    {
        internal static bool TryParse(string input, out string ip, out int port)
        {
            ip = null;
            port = LanSession.DefaultPort;
            var parts = (input ?? "").Trim().Split(':');
            if (parts.Length > 2) return false;
            if (parts.Length == 2 && (!int.TryParse(parts[1], NumberStyles.None, CultureInfo.InvariantCulture, out port)
                || port < 1 || port > 65535)) return false;
            var octets = parts[0].Split('.');
            if (octets.Length != 4) return false;
            byte[] bytes = new byte[4];
            for (int i = 0; i < 4; i++)
                if (octets[i].Length > 3 || !byte.TryParse(octets[i], NumberStyles.None,
                    CultureInfo.InvariantCulture, out bytes[i])) return false;
            ip = new IPAddress(bytes).ToString();
            return true;
        }
    }
}
