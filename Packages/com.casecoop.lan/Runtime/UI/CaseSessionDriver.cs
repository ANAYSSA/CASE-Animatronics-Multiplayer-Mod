using System;
using CaseCoop.Discovery;
using CaseCoop.Game;
using CaseCoop.Net;
using UnityEngine;
using UnityEngine.SceneManagement;

namespace CaseCoop.UI
{
    public sealed class CaseSessionDriver : MonoBehaviour
    {
        public static CaseSessionDriver Current { get; private set; }
        public LanSession Session { get; private set; }
        public CaseSceneBridge Bridge { get; private set; }
        internal string DiscoveryWarning { get; private set; }

        RoomDiscovery discovery;
        CaseMenuSkin skin;
        CaseMenuSurface recovery;
        int recoveryState;
        string lastMessage;

        public static CaseSessionDriver Install()
        {
            return Current ? Current : new GameObject("CASE LAN").AddComponent<CaseSessionDriver>();
        }

        void Awake()
        {
            if (Current && Current != this) { Destroy(gameObject); return; }
            Current = this;
            DontDestroyOnLoad(gameObject);
            Session = new LanSession();
            try { discovery = new RoomDiscovery(Session); }
            catch (Exception error) { DisableDiscovery(error); }
            Bridge = gameObject.AddComponent<CaseSceneBridge>();
            Bridge.Bind(Session);
            SceneManager.sceneLoaded += EnteredScene;
        }

        public void Discover()
        {
            Session.Discover();
            if (discovery == null) return;
            try { discovery.Browse(); }
            catch (Exception error) { DisableDiscovery(error); }
        }

        void EnteredScene(Scene scene, LoadSceneMode mode)
        {
            if (mode == LoadSceneMode.Single && scene.name == "1_MainMenu" && !string.IsNullOrEmpty(Session.LocalId))
                Session.Leave();
        }

        internal void SetSkin(CaseMenuSkin value)
        {
            skin = value;
        }

        void Update()
        {
            Session.Pump();
            if (discovery == null) return;
            try { discovery.Pump(); }
            catch (Exception error) { DisableDiscovery(error); }
        }

        void DisableDiscovery(Exception error)
        {
            DiscoveryWarning = "Системный поиск недоступен. Можно подключиться по IP.";
            Debug.LogWarning("CASE LAN: " + error.Message, this);
            DisposeDiscovery();
        }

        void DisposeDiscovery()
        {
            if (discovery == null) return;
            try { discovery.Dispose(); }
            catch (Exception error) { Debug.LogWarning("CASE LAN: " + error.Message, this); }
            discovery = null;
        }

        void LateUpdate()
        {
            if (skin == null || SceneManager.GetActiveScene().name != "2_PoliceStation")
            {
                HideRecovery();
                return;
            }
            // LocalId survives a network loss, and is cleared when leaving voluntarily.
            int state = !Session.Connected && !string.IsNullOrEmpty(Session.LocalId)
                ? (Session.Connecting ? 2 : 1)
                : (Session.Connected && Bridge.NeedsRespawn ? 3 : 0);
            if (state == 0) { HideRecovery(); return; }
            if (recovery == null) recovery = new CaseMenuSurface(skin, transform);
            recovery.Root.SetActive(true);
            recovery.Resize();
            if (state == recoveryState && lastMessage == Session.Status) return;
            recoveryState = state;
            lastMessage = Session.Status;
            recovery.Clear();
            bool dead = state == 3;
            recovery.Label(dead ? "Вы погибли" : "Связь с хостом", 0, -113, 780, 65, 39);
            recovery.Label(dead ? (Session.OnlineCount > 1 ? "Другие игроки продолжают расследование." : "Вы можете вернуться в участок.") : Session.Status,
                0, -42, 710, 56, 22);
            if (dead)
                recovery.Select(recovery.Button("Возродиться", 0, 36, 340, () => Bridge.RequestRespawn(), true));
            else if (state == 1)
                recovery.Select(recovery.Button("Подключиться снова", 0, 36, 340, Reconnect, true));
            recovery.Button("Выйти в меню", 0, 94, 340, ReturnToMenu);
        }

        void Reconnect()
        {
            try { Session.Reconnect(); }
            catch (Exception error) { recovery.Label(error.Message, 0, 153, 720, 34, 18); }
        }

        void ReturnToMenu()
        {
            Session.Leave();
            HideRecovery();
            SceneManager.LoadScene("1_MainMenu");
        }

        void HideRecovery()
        {
            if (recoveryState == 0) return;
            recoveryState = 0;
            recovery.Root.SetActive(false);
        }

        void OnDestroy()
        {
            if (Current != this) return;
            Current = null;
            SceneManager.sceneLoaded -= EnteredScene;
            if (Bridge) Bridge.Bind(null);
            DisposeDiscovery();
            if (Session != null) Session.Dispose();
        }
    }
}
