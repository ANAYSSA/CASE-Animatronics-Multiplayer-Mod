using System;
using CaseCoop.Game;
using CaseCoop.Net;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.SceneManagement;
using UnityEngine.UI;

namespace CaseCoop.UI
{
    // The installer binds to the verified Android v104 menu. A source port can also
    // put this component on its own menu canvas and supply the inspector references.
    [DisallowMultipleComponent]
    public sealed class CaseMenu : MonoBehaviour
    {
        [SerializeField] Button newGame;
        [SerializeField] Button loadGame;
        [SerializeField] Image greenButton;
        [SerializeField] RectTransform multiplayerSlot;
        [SerializeField] AudioSource menuAudio;
        [SerializeField] AudioClip menuClick;

        const string MissingHook = "Кооператив не подключён к скриптам игры или отсутствует сцена участка.";
        const string NameKey = "com.casecoop.lan.player";
        const string AddressKey = "com.casecoop.lan.address";
        enum Page { Closed, Home, Name, Character, Create, Browse, Address, Password, Connecting, Lobby, AwaitLaunch }
        Page page, joinFrom, characterFrom;
        CaseSessionDriver driver;
        LanSession Session { get { return driver.Session; } }
        CaseMenuSkin skin;
        CaseMenuSurface surface;
        CanvasGroup originalGroup;
        Behaviour originalMenu;
        bool originalInteractable, originalRaycasts, menuWasEnabled;
        Button entry;
        RectTransform entryRect, newRect, loadRect;
        InputField first, secret;
        Text notice;
        string playerName, address, roomName;
        LanRoom selected;
        bool sessionChanged;
        float searchUntil;
        int roomPage, rosterPage;
        string[] hostAddresses;
        const int PageSize = 3;

        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.BeforeSceneLoad)]
        static void WatchMenuScene()
        {
            SceneManager.sceneLoaded -= Attach;
            SceneManager.sceneLoaded += Attach;
        }

        static void Attach(Scene scene, LoadSceneMode mode)
        {
            if (scene.name != "1_MainMenu") return;
            foreach (var root in scene.GetRootGameObjects())
            foreach (var canvas in root.GetComponentsInChildren<Canvas>(true))
            {
                if (!canvas.GetComponent("MainMenu") || !canvas.transform.Find("Windows/Menu/Left/ButtonNewGame")) continue;
                if (!canvas.GetComponent<CaseMenu>()) canvas.gameObject.AddComponent<CaseMenu>();
                return;
            }
        }

        Button BoundButton(string path)
        {
            var child = transform.Find(path);
            return child ? child.GetComponent<Button>() : null;
        }

        void Start()
        {
            if (!newGame) newGame = BoundButton("Windows/Menu/Left/ButtonNewGame");
            if (!loadGame) loadGame = BoundButton("Windows/Menu/Left/ButtonLoadGame");
            if (!greenButton)
            {
                var greenRow = transform.Find("Windows/GetHealths/ShopButtons/BuyButton15/BuyButton");
                if (greenRow) greenButton = greenRow.GetComponent<Image>();
            }
            originalMenu = GetComponent("MainMenu") as Behaviour;
            if (!newGame) { Debug.LogWarning("CASE LAN: назначьте кнопку новой игры на CaseMenu.", this); return; }
            newRect = (RectTransform)newGame.transform;
            if (loadGame) loadRect = (RectTransform)loadGame.transform;
            skin = new CaseMenuSkin(newGame, greenButton, menuAudio, menuClick);
            driver = CaseSessionDriver.Install();
            driver.SetSkin(skin);
            Session.Changed += Changed;
            playerName = PlayerPrefs.GetString(NameKey, "Игрок");
            address = PlayerPrefs.GetString(AddressKey, "");
            entryRect = CaseMenuSkin.Rect("ButtonMultiplayer", multiplayerSlot ? multiplayerSlot : newRect.parent);
            if (multiplayerSlot) CaseMenuSkin.Stretch(entryRect);
            else PositionEntry();
            var originalLabel = newGame.GetComponentInChildren<Text>(true);
            entry = skin.Button(entryRect, "Мультиплеер", Open, false, originalLabel ? originalLabel.fontSize : 22);
        }

        void PositionEntry()
        {
            // The original save button is the second row and may appear after Start.
            var last = loadRect && loadRect.gameObject.activeInHierarchy ? loadRect : newRect;
            entryRect.anchorMin = last.anchorMin;
            entryRect.anchorMax = last.anchorMax;
            entryRect.pivot = last.pivot;
            entryRect.localScale = last.localScale;
            entryRect.sizeDelta = last.sizeDelta;
            float spacing = loadRect ? Mathf.Abs(loadRect.anchoredPosition.y - newRect.anchoredPosition.y) : 0;
            if (spacing < 1) spacing = last.rect.height + 12;
            entryRect.anchoredPosition = last.anchoredPosition + Vector2.up * spacing;
        }

        void Changed()
        {
            sessionChanged = true;
            if (page != Page.Closed && page != Page.AwaitLaunch && Session.Started) Close();
        }

        public void Open()
        {
            if (!driver || page != Page.Closed) return;
            if (surface == null) surface = new CaseMenuSurface(skin, null);
            surface.Root.SetActive(true);
            originalGroup = GetComponent<CanvasGroup>();
            if (!originalGroup) originalGroup = gameObject.AddComponent<CanvasGroup>();
            originalInteractable = originalGroup.interactable;
            originalRaycasts = originalGroup.blocksRaycasts;
            originalGroup.interactable = false;
            originalGroup.blocksRaycasts = false;
            // MainMenu.Update independently handles Escape while its canvas is blocked.
            if (originalMenu) { menuWasEnabled = originalMenu.enabled; originalMenu.enabled = false; }
            Show(Session.Started ? Page.AwaitLaunch : Session.Connected ? Page.Lobby : Page.Home);
        }

        void Close()
        {
            if (page == Page.Closed) return;
            page = Page.Closed;
            if (surface != null) surface.Root.SetActive(false);
            if (originalGroup)
            {
                originalGroup.interactable = originalInteractable;
                originalGroup.blocksRaycasts = originalRaycasts;
            }
            if (originalMenu) originalMenu.enabled = menuWasEnabled;
            if (entry && entry.gameObject.activeInHierarchy && EventSystem.current)
                EventSystem.current.SetSelectedGameObject(entry.gameObject);
        }

        void LateUpdate()
        {
            if (!driver) return;
            if (page == Page.Closed) { if (!multiplayerSlot) PositionEntry(); return; }
            surface.Resize();
#if ENABLE_LEGACY_INPUT_MANAGER
            if (Input.GetKeyDown(KeyCode.Escape))
            {
                if ((first && first.isFocused) || (secret && secret.isFocused)) return;
                Back(); return;
            }
#endif
            if (page == Page.Browse && searchUntil > 0 && Time.unscaledTime >= searchUntil)
            {
                searchUntil = 0;
                sessionChanged = true;
            }
            if (page == Page.Browse && !string.IsNullOrEmpty(driver.DiscoveryWarning) && notice.text.Length == 0)
                notice.text = driver.DiscoveryWarning;
            if (!sessionChanged) return;
            sessionChanged = false;
            if (Session.Started && page != Page.AwaitLaunch) { Close(); return; }
            if (page == Page.AwaitLaunch && !Session.Connected) { Show(Page.Connecting); return; }
            if (page == Page.Connecting && Session.Connected) Show(Page.Lobby);
            else if (page == Page.Browse || page == Page.Lobby || page == Page.Connecting) Show(page);
        }

        void Show(Page target)
        {
            page = target;
            surface.Clear();
            first = secret = null;
            notice = surface.Label("", 0, 183, 808, 28, 17);
            switch (page)
            {
                case Page.Home:
                    Title("Мультиплеер");
                    surface.Select(Action("Создать игру", -100, () => Show(Page.Create), true));
                    Action("Найти игру", -52, Browse);
                    Action("Подключиться по IP", -4, () => Show(Page.Address));
                    Action("Имя игрока", 44, () => Show(Page.Name));
                    Action("Персонаж", 92, OpenCharacters);
                    break;
                case Page.Character: DrawCharacters(); break;
                case Page.Name:
                    Title("Имя игрока");
                    first = surface.Field("Имя игрока", playerName, "Введите имя", 32, -31);
                    Action("Сохранить", 43, SaveName, true);
                    break;
                case Page.Create:
                    Title("Создать игру");
                    Caption("Название комнаты", -106);
                    first = surface.Field("Название комнаты", roomName ?? ("Комната " + playerName), "Введите название", 48, -68);
                    Caption("Пароль", -17);
                    secret = surface.Field("Пароль", "", "Без пароля", 128, 20, true);
                    Action("Создать", 86, Host, true);
                    break;
                case Page.Browse: DrawRooms(); break;
                case Page.Address:
                    Title("Подключиться по IP");
                    Caption("Адрес хоста", -108);
                    first = surface.Field("Адрес хоста", address, "192.168.1.12 или IP:порт", 24, -68);
                    Caption("Пароль", -17);
                    secret = surface.Field("Пароль", "", "Если задан хостом", 128, 20, true);
                    Action("Подключиться", 86, JoinAddress, true);
                    break;
                case Page.Password:
                    Title(selected.Name);
                    Caption("Пароль комнаты", -73);
                    secret = surface.Field("Пароль комнаты", "", "Введите пароль", 128, -32, true);
                    Action("Подключиться", 47, () => Join(selected.Address, selected.Port, secret.text), true);
                    break;
                case Page.Connecting:
                    Title(Session.Connecting ? "Подключение" : "Нет соединения");
                    surface.Label(Session.Status, 0, -45, 750, 62, 22);
                    if (!Session.Connecting && !string.IsNullOrEmpty(Session.LocalId))
                        Action("Подключиться снова", 44, Reconnect, true);
                    break;
                case Page.Lobby: DrawLobby(); break;
                case Page.AwaitLaunch:
                    Title("Запуск игры");
                    surface.Label("Откройте запуск ещё раз, если вы закрыли окно игры.", 0, -61, 620, 68, 23);
                    Action("Продолжить запуск", 29, () =>
                    {
                        Close();
                        var launch = loadGame && loadGame.gameObject.activeInHierarchy && loadGame.interactable ? loadGame : newGame;
                        if (launch && launch.interactable) launch.onClick.Invoke();
                    }, true);
                    break;
            }
            surface.Button(page == Page.Lobby || page == Page.AwaitLaunch ? "Выйти из комнаты" : "Назад", -294, 146, 230, Back);
        }

        void Title(string title) { surface.Label(title, 0, -157, 806, 65, 38); }
        void Caption(string title, float y) { surface.Label(title, 0, y, 770, 30, 19); }
        Button Action(string title, float y, Action action, bool accent = false)
        {
            return surface.Button(title, 0, y, 382, action, accent);
        }

        void Back()
        {
            switch (page)
            {
                case Page.Home: Close(); break;
                case Page.Character: Show(characterFrom); break;
                case Page.Password: Show(Page.Browse); break;
                case Page.AwaitLaunch:
                case Page.Lobby: Session.Leave(); Show(Page.Home); break;
                case Page.Connecting:
                    Session.Leave();
                    Show(joinFrom == Page.Address || joinFrom == Page.Password || joinFrom == Page.Browse ? joinFrom : Page.Home);
                    break;
                default: Show(Page.Home); break;
            }
        }

        void OpenCharacters()
        {
            characterFrom = page;
            Show(Page.Character);
        }

        void DrawCharacters()
        {
            Title("Выбор персонажа");
            int selected = CaseAvatarRoster.Selected;
            Caption("Выбран персонаж: " + CaseAvatarRoster.Names[selected], -100);
            for (int i = 0; i < CaseAvatarRoster.Names.Length; i++)
            {
                int index = i;
                var choice = Action(CaseAvatarRoster.Names[index], -56 + index * 49, () =>
                {
                    CaseAvatarRoster.Select(index);
                    Show(characterFrom);
                }, index == selected);
                if (index == selected) surface.Select(choice);
            }
        }

        void SaveName()
        {
            var name = first.text.Trim();
            if (name.Length == 0 || Array.Exists(name.ToCharArray(), char.IsControl))
            { notice.text = "Введите имя без управляющих символов."; return; }
            playerName = name;
            PlayerPrefs.SetString(NameKey, playerName);
            PlayerPrefs.Save();
            Show(Page.Home);
        }

        void Host()
        {
            try
            {
                roomName = first.text.Trim();
                Session.Host(playerName, roomName, secret.text);
                rosterPage = 0;
                try { hostAddresses = LanSession.LocalAddresses(); }
                catch (Exception error) { hostAddresses = null; Debug.LogWarning("CASE LAN: " + error.Message, this); }
                Show(Page.Lobby);
            }
            catch (Exception error) { notice.text = error.Message; }
        }

        void Browse()
        {
            roomPage = 0;
            Show(Page.Browse);
            Scan();
        }

        void Scan()
        {
            try { searchUntil = Time.unscaledTime + 8; driver.Discover(); }
            catch (Exception error) { notice.text = error.Message; }
        }

        void DrawRooms()
        {
            Title("Найти игру");
            var rooms = Session.Rooms;
            int pages = Math.Max(1, (rooms.Length + PageSize - 1) / PageSize);
            roomPage = Math.Min(roomPage, pages - 1);
            if (rooms.Length == 0)
                surface.Label(searchUntil > Time.unscaledTime ? "Поиск в локальной сети…" :
                    "Комнаты не найдены. Создайте игру на другом устройстве в той же сети Wi-Fi.", 0, -42, 650, 84, 23);
            for (int slot = 0; slot < PageSize && roomPage * PageSize + slot < rooms.Length; slot++)
            {
                var room = rooms[roomPage * PageSize + slot];
                string details = "Игроков: " + room.Players + (room.Locked ? "  ·  Пароль" : "") +
                    (room.Started ? "  ·  Игра идёт" : "");
                surface.Button(room.Name + "\n" + details, 0, -80 + 52 * slot, 600, () =>
                {
                    selected = room;
                    if (room.Locked) Show(Page.Password);
                    else Join(room.Address, room.Port, "");
                });
            }
            Pager(roomPage, pages, step => { roomPage += step; Show(Page.Browse); });
            surface.Button("Обновить", 294, 146, 230, Scan);
        }

        void Pager(int current, int count, Action<int> change)
        {
            if (count < 2) return;
            if (current > 0) surface.Button("Предыдущая", -191, 89, 188, () => change(-1));
            Caption((current + 1) + " / " + count, 89);
            if (current + 1 < count) surface.Button("Следующая", 191, 89, 188, () => change(1));
        }

        void JoinAddress()
        {
            string ip;
            int port;
            if (!RoomAddress.TryParse(first.text, out ip, out port))
            { notice.text = "Введите IPv4-адрес и порт от 1 до 65535."; return; }
            address = first.text.Trim();
            PlayerPrefs.SetString(AddressKey, address);
            PlayerPrefs.Save();
            Join(ip, port, secret.text);
        }

        void Join(string ip, int port, string password)
        {
            if (!CaseSceneBridge.CanLaunch()) { notice.text = MissingHook; return; }
            try { joinFrom = page; Session.Join(ip, playerName, password, port); Show(Page.Connecting); }
            catch (Exception error) { notice.text = error.Message; }
        }

        void Reconnect()
        {
            try { Session.Reconnect(); Show(Page.Connecting); }
            catch (Exception error) { notice.text = error.Message; }
        }

        void DrawLobby()
        {
            if (!Session.Connected) { Show(Page.Connecting); return; }
            Title(Session.RoomName);
            surface.Button("Персонаж", 0, 146, 215, OpenCharacters);
            var players = Session.Players;
            Caption("Игроки в комнате", -105);
            int pages = Math.Max(1, (players.Length + PageSize - 1) / PageSize);
            rosterPage = Math.Min(rosterPage, pages - 1);
            for (int i = 0; i < PageSize && rosterPage * PageSize + i < players.Length; i++)
            {
                var member = players[rosterPage * PageSize + i];
                string suffix = member.Id == "host" ? "  ·  Хост" : "";
                if (!member.Online) suffix += "  ·  Не в сети";
                else if (member.Id == Session.LocalId) suffix += "  ·  Вы";
                surface.Label(member.Name + suffix, 0, -68 + i * 34, 710, 33, 24);
            }
            if (Session.IsHost)
            {
                if (hostAddresses != null && hostAddresses.Length > 0)
                    surface.Label("IP: " + string.Join("   ", hostAddresses) + "   Порт: " + Session.Port,
                        0, 44, 808, 36, 18);
                var start = surface.Button("Начать игру", 294, 146, 230, BeginGame, true);
                start.interactable = CaseSceneBridge.CanLaunch();
                if (!start.interactable) notice.text = MissingHook;
            }
            else Caption("Ожидание запуска игры хостом", 44);
            Pager(rosterPage, pages, step => { rosterPage += step; Show(Page.Lobby); });
        }

        void BeginGame()
        {
            try { Session.StartGame(); }
            catch (Exception error) { notice.text = error.Message; }
        }

        void OnDisable() { Close(); }

        void OnDestroy()
        {
            Close();
            if (driver && driver.Session != null) driver.Session.Changed -= Changed;
            if (surface != null && surface.Root) Destroy(surface.Root);
            if (entry) Destroy(entry.gameObject);
        }
    }
}
