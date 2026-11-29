using System;
using System.Collections.Generic;

namespace CaseCoop.World
{
    // Per-room host state, keyed by authenticated transport identity.
    public sealed class CoopLives
    {
        private readonly Dictionary<string, bool> _alive =
            new Dictionary<string, bool>(StringComparer.Ordinal);

        public void Register(string id)
        {
            if (string.IsNullOrEmpty(id)) throw new ArgumentException("Missing player ID", nameof(id));
            if (!_alive.ContainsKey(id)) _alive.Add(id, true);
        }

        public bool IsAlive(string id) => id != null && _alive.TryGetValue(id, out var alive) && alive;
        public bool CanPlay(string id) => IsAlive(id);

        public bool Kill(string id)
        {
            if (!IsAlive(id)) return false;
            _alive[id] = false;
            return true;
        }

        public bool Respawn(string id)
        {
            if (id == null || !_alive.TryGetValue(id, out var alive) || alive) return false;
            _alive[id] = true;
            return true;
        }
    }
}
