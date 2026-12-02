package main

import (
	"crypto/rand"
	"crypto/rsa"
	"encoding/json"
	"errors"
	"net"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"
	"unicode/utf16"
	"unicode/utf8"
)

const defaultPort = 47772

type person struct {
	ID         string `json:"id"`
	Name       string `json:"name"`
	Online     bool   `json:"online"`
	Connection uint64 `json:"connection,omitempty"`
}
type roomInfo struct {
	Address string `json:"address"`
	Port    int    `json:"port"`
	Name    string `json:"name"`
	Players int    `json:"players"`
	Started bool   `json:"started"`
	Locked  bool   `json:"locked"`
}
type snapshot struct {
	RoomID      string     `json:"roomId"`
	Connection  uint64     `json:"connection"`
	Membership  uint64     `json:"membership"`
	Host        bool       `json:"host"`
	Connected   bool       `json:"connected"`
	Connecting  bool       `json:"connecting"`
	Started     bool       `json:"started"`
	Locked      bool       `json:"locked"`
	LocalID     string     `json:"localId"`
	Room        string     `json:"room"`
	Status      string     `json:"status"`
	Port        int        `json:"port"`
	Players     []person   `json:"players"`
	Rooms       []roomInfo `json:"rooms"`
	Addresses   []string   `json:"addresses"`
	LatestWorld *string    `json:"latestWorld,omitempty"`
}
type event struct {
	Kind       string `json:"kind"`
	Player     string `json:"player,omitempty"`
	Data       string `json:"data,omitempty"`
	Connection uint64 `json:"connection,omitempty"`
}
type request struct {
	LocalWorldDifferences *int
	FPS, TickHz           *float64

	Op, Name, Room, Password, Address, Data, Player string
	PanelSample                                     *roomSample
	Membership                                      *uint64
	Port                                            *int
	Players                                         int
	Started, Locked, Brief                          bool
}
type reply struct {
	LocalWorldDifferences *int     `json:"localWorldDifferences,omitempty"`
	FPS                   *float64 `json:"fps,omitempty"`
	TickHz                *float64 `json:"tickHz,omitempty"`

	OK      bool      `json:"ok"`
	Error   string    `json:"error,omitempty"`
	State   *snapshot `json:"state,omitempty"`
	Metrics *metrics  `json:"metrics,omitempty"`
	Panel   *roomView `json:"panel,omitempty"`
}
type session struct {
	panel                                                                 roomPanel
	mu                                                                    sync.Mutex
	epoch, scan, membership, worldMembership                              uint64
	fencedWorld                                                           bool
	scanUntil                                                             time.Time
	closed                                                                bool
	listener                                                              net.Listener
	responder, browser                                                    *net.UDPConn
	clients                                                               map[*peer]bool
	players                                                               map[string]person
	rooms                                                                 map[string]roomInfo
	name, room, password, address, localID, roomID, status, latest        string
	addresses                                                             []string
	port                                                                  int
	connected, connecting, started, locked, hasWorld, changed, worldEvent bool
	events                                                                []event
	eventBytes                                                            int
	key                                                                   *rsa.PrivateKey
}

func newSession() *session {
	s := &session{}
	s.resetLocked()
	s.status = "Локальная сеть"
	return s
}
func (s *session) resetLocked() {
	s.epoch++
	s.panel = newRoomPanel()
	s.scan++
	s.scanUntil = time.Time{}
	if s.listener != nil {
		s.listener.Close()
	}
	s.listener = nil
	if s.responder != nil {
		s.responder.Close()
	}
	s.responder = nil
	if s.browser != nil {
		s.browser.Close()
	}
	s.browser = nil
	for p := range s.clients {
		p.close()
	}
	s.clients = make(map[*peer]bool)
	s.players = make(map[string]person)
	s.rooms = make(map[string]roomInfo)
	s.name, s.room, s.password, s.address, s.localID, s.roomID, s.latest = "", "", "", "", "", "", ""
	s.port = 0
	s.connected = false
	s.connecting = false
	s.started = false
	s.locked = false
	s.hasWorld = false
	s.changed = true
	s.worldEvent = false
	s.membership, s.worldMembership = 0, 0
	s.fencedWorld = false
	s.events = nil
	s.eventBytes = 0
	s.addresses = nil
}
func (s *session) stateLocked(full bool) snapshot {
	st := snapshot{RoomID: s.roomID, Connection: s.epoch, Membership: s.membership, Host: s.listener != nil, Connected: s.connected, Connecting: s.connecting, Started: s.started, Locked: s.locked, LocalID: s.localID, Room: s.room, Status: s.status, Port: s.port, Players: []person{}, Rooms: []roomInfo{}, Addresses: append([]string{}, s.addresses...)}
	if full {
		v := s.latest
		st.LatestWorld = &v
	}
	for _, p := range s.players {
		st.Players = append(st.Players, p)
	}
	sort.Slice(st.Players, func(i, j int) bool {
		a, b := st.Players[i], st.Players[j]
		if a.ID == "host" {
			return b.ID != "host"
		}
		if b.ID == "host" {
			return false
		}
		if a.Name == b.Name {
			return a.ID < b.ID
		}
		return a.Name < b.Name
	})
	for _, r := range s.rooms {
		st.Rooms = append(st.Rooms, r)
	}
	sort.Slice(st.Rooms, func(i, j int) bool {
		a, b := st.Rooms[i], st.Rooms[j]
		if a.Name != b.Name {
			return a.Name < b.Name
		}
		if a.Address != b.Address {
			return a.Address < b.Address
		}
		return a.Port < b.Port
	})
	return st
}
func (s *session) next() (event, bool) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.changed {
		s.changed = false
		return event{Kind: "changed"}, true
	}
	for len(s.events) > 0 {
		e := s.events[0]
		s.events[0] = event{}
		s.events = s.events[1:]
		s.eventBytes -= len(e.Data) + len(e.Player) + 32
		seat := s.players[e.Player]
		if !seat.Online || seat.Connection != e.Connection {
			continue
		}
		return e, true
	}
	if s.worldEvent {
		s.worldEvent = false
		return event{Kind: "world", Data: s.latest}, true
	}
	return event{}, false
}
func (s *session) addInput(id, data string) bool {
	size := len(id) + len(data) + 32
	if size+s.eventBytes > 4*maxWorld {
		return false
	}
	s.eventBytes += size
	s.events = append(s.events, event{Kind: "command", Player: id, Connection: s.players[id].Connection, Data: data})
	return true
}
func (s *session) broadcast(b []byte, except *peer) {
	for p := range s.clients {
		if p != except && p.id != "" {
			p.queue(b)
		}
	}
}
func (s *session) call(r request) reply {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.closed {
		return reply{Error: "Session is closed"}
	}
	if r.Op == "panel" {
		return reply{OK: true, Panel: s.panelViewLocked(), Metrics: s.metricsLocked(), FPS: s.panel.fps, TickHz: s.panel.tickHz, LocalWorldDifferences: s.panel.localWorldDifferences}
	}
	if r.Op == "metrics" {
		return reply{OK: true, Metrics: s.metricsLocked()}
	}
	err := s.operate(r)
	if err != nil {
		return reply{Error: err.Error()}
	}
	st := s.stateLocked(r.Op == "state" && !r.Brief)
	return reply{OK: true, State: &st}
}
func (s *session) operate(r request) error {
	port := defaultPort
	if r.Port != nil {
		port = *r.Port
	}
	switch r.Op {
	case "localPanelMetrics":
		s.panel.localWorldDifferences = r.LocalWorldDifferences
		s.panel.fps = r.FPS
		s.panel.tickHz = r.TickHz
		return nil
	case "checkpointNotice":
		if s.listener == nil {
			return errors.New("Только для ведущего")
		}
		switch r.Name {
		case "restored":
			s.panel.log("Общая контрольная точка загружена")
		case "fallback":
			s.panel.log("Контрольная точка недоступна. Восстанавливаем предыдущий ход игры")
		case "restoredPrevious":
			s.panel.log("Восстановлен ход игры до загрузки контрольной точки")
		case "failed":
			s.panel.log("Восстановление не удалось. Комната продолжает игру с текущей сцены")
		}
		return nil
	case "kick":
		return s.kick(r.Player)
	case "host", "join":
		name := strings.TrimSpace(r.Name)
		room := strings.TrimSpace(r.Room)
		if !validName(name, 32) || len(utf16.Encode([]rune(r.Password))) > 128 || port < 0 || port > 65535 {
			return errors.New("Проверьте имя, пароль и порт")
		}
		if r.Op == "host" {
			if !validName(room, 48) {
				return errors.New("Введите имя комнаты")
			}
			id, e := randomID()
			if e != nil {
				return e
			}
			s.resetLocked()
			listener, e := net.Listen("tcp4", net.JoinHostPort("", strconv.Itoa(port)))
			if e != nil {
				return e
			}
			s.listener = listener
			s.roomID = id
			s.panel.opened = time.Now()
			s.panel.log(name + " создал(а) комнату")
			s.localID = "host"
			s.room = room
			s.name = name
			s.password = r.Password
			s.locked = r.Password != ""
			s.connected = true
			s.status = "Лобби создано"
			s.port = listener.Addr().(*net.TCPAddr).Port
			s.membership++
			s.players["host"] = person{ID: "host", Name: name, Online: true, Connection: s.membership}
			s.addresses = localAddresses()
			go s.accept(listener, s.epoch)
			s.advertiseLocked()
			return nil
		}
		ip := net.ParseIP(r.Address)
		if ip == nil || ip.To4() == nil || port == 0 {
			return errors.New("Введите IPv4-адрес и порт")
		}
		s.resetLocked()
		s.address = ip.String()
		s.port = port
		s.name = name
		s.password = r.Password
		s.beginDialLocked()
	case "reconnect":
		if s.address == "" || s.listener != nil {
			return errors.New("Нет предыдущего подключения")
		}
		s.epoch++
		for p := range s.clients {
			p.close()
		}
		s.clients = make(map[*peer]bool)
		s.players = make(map[string]person)
		s.panel.guest = nil
		s.panel.queried = time.Time{}
		s.beginDialLocked()
	case "leave":
		s.resetLocked()
		s.status = "Вы вышли из лобби"
	case "start":
		if s.listener == nil {
			return errors.New("Только ведущий может начать игру")
		}
		if !s.started {
			s.started = true
			s.status = "Игра идёт"
			s.changed = true
			s.broadcast(packet(start, ""), nil)
		}
	case "enableMetrics":
		if s.started && s.connected && s.listener == nil {
			for p := range s.clients {
				if p.id == "host" {
					p.queue(packet(input, capabilities))
				}
			}
		}
	case "command":
		if !s.started || !s.connected || len(r.Data) > maxInput || !utf8.ValidString(r.Data) {
			return errors.New("Недоступная или слишком большая команда")
		}
		if s.listener != nil {
			if !s.addInput(s.localID, r.Data) {
				return errors.New("Очередь команд заполнена")
			}
		} else {
			for p := range s.clients {
				if p.id == "host" {
					p.queue(packet(input, r.Data))
				}
			}
		}
	case "world":
		if !s.started || s.listener == nil || len(r.Data) > maxWorld || !utf8.ValidString(r.Data) {
			return errors.New("Недоступный или слишком большой снимок мира")
		}
		// The game sampled online seats before it calculated this world. A socket
		// can be replaced between those operations, even within one station tick.
		if r.Membership != nil && *r.Membership != s.membership {
			return errors.New("Состав комнаты изменился")
		}
		s.fencedWorld = r.Membership != nil
		s.worldMembership = s.membership
		s.observePanel(r.PanelSample)
		s.latest = r.Data
		s.hasWorld = true
		s.broadcast(packet(world, r.Data), nil)
	case "discover":
		s.discoverLocked()
	case "reportRoom":
		if !s.reportLocked(roomInfo{r.Address, port, r.Room, r.Players, r.Started, r.Locked}) {
			return errors.New("Неверная запись комнаты")
		}
	case "state":
	default:
		return errors.New("Unknown operation")
	}
	return nil
}
func (s *session) accept(l net.Listener, epoch uint64) {
	for {
		c, e := l.Accept()
		if e != nil {
			return
		}
		p := newPeer(c)
		s.mu.Lock()
		if s.epoch != epoch {
			s.mu.Unlock()
			p.close()
			return
		}
		s.clients[p] = true
		roomID, secret := s.roomID, s.password
		s.mu.Unlock()
		go s.hostPeer(p, epoch, roomID, secret)
	}
}
func (s *session) hostPeer(p *peer, epoch uint64, roomID, secret string) {
	defer s.disconnected(p, epoch, "")
	p.conn.SetReadDeadline(time.Now().Add(12 * time.Second))
	n, e := randomID()
	if e != nil {
		return
	}
	nonce := "CASECOOP/1:" + roomID + ":" + n
	if writePacket(p.conn, packet(challenge, nonce)) != nil {
		return
	}
	k, b, e := readPacket(p.conn, maxInput)
	if e != nil || k != login {
		return
	}
	id, name, e := verifyLogin(secret, nonce, b)
	if e != nil {
		writePacket(p.conn, packet(reject, "password"))
		return
	}
	s.mu.Lock()
	if s.epoch != epoch {
		s.mu.Unlock()
		return
	}
	if s.panel.kicked[id] {
		s.mu.Unlock()
		writePacket(p.conn, packet(reject, "kicked"))
		return
	}
	if _, known := s.players[id]; known {
		s.panel.log(name + " восстановил(а) связь")
	} else {
		s.panel.log(name + " в комнате")
	}
	for old := range s.clients {
		if old.id == id {
			old.id = ""
			old.close()
		}
	}
	p.id = id
	s.membership++
	s.players[id] = person{ID: id, Name: name, Online: true, Connection: s.membership}
	p.queue(packet(welcome, id+"\x00"+s.room+"\x00"+flag(s.locked)))
	for _, m := range s.players {
		p.queue(memberFrame(m))
	}
	s.broadcast(memberFrame(s.players[id]), p)
	if s.started {
		p.queue(packet(start, ""))
		if s.canReplayWorld() {
			p.queue(packet(world, s.latest))
		}
	}
	s.changed = true
	s.mu.Unlock()
	go p.writeLoop()
	for {
		p.conn.SetReadDeadline(time.Now().Add(30 * time.Second))
		k, b, e = readPacket(p.conn, maxInput)
		if e != nil {
			return
		}
		s.mu.Lock()
		p.receiveCount(b)
		valid := s.epoch == epoch && p.id == id
		if valid {
			switch {
			case s.panel.kicked[id]:
				// The writer will deliver the reason and close the socket.
			case k == input && s.started && b == udpCapability && p.extended.Load():
				p.startUDP("", true)
			case k == input && s.started && b == panelQuery:
				s.sendPanel(p)
			case k == input && s.started && b == capabilities:
				p.extended.Store(true)
				p.queue(packet(capabilityAck, ""))
				p.probe(time.Now())
			case k == ping || k == pong:
				valid = p.echo(k, b)
			default:
				valid = (k == heartbeat && b == "") || (k == input && s.started && s.addInput(id, b))
			}
		}
		s.mu.Unlock()
		if !valid {
			return
		}
	}
}

// A newly connected gameplay seat needs a world calculated for its socket.
func (s *session) canReplayWorld() bool {
	return s.hasWorld && (!s.fencedWorld || s.worldMembership == s.membership)
}
func flag(v bool) string {
	if v {
		return "1"
	}
	return "0"
}
func isFlag(s string) bool        { return s == "0" || s == "1" }
func memberFrame(m person) []byte { return packet(member, m.ID+"\x00"+m.Name+"\x00"+flag(m.Online)) }
func (s *session) disconnected(p *peer, epoch uint64, reason string) {
	p.close()
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.epoch != epoch {
		return
	}
	delete(s.clients, p)
	if s.listener != nil {
		if m, ok := s.players[p.id]; ok {
			m.Online = false
			s.panel.log(m.Name + " отключился(лась)")
			s.membership++
			s.players[p.id] = m
			s.broadcast(memberFrame(m), nil)
			s.changed = true
		}
		return
	}
	s.clientLostLocked(reason)
}
func (s *session) clientLostLocked(reason string) {
	s.connected = false
	s.connecting = false
	s.started = false
	s.players = make(map[string]person)
	s.changed = true
	if reason == "" {
		reason = "Связь с ведущим потеряна"
	}
	s.status = reason
}
func (s *session) beginDialLocked() {
	s.connecting = true
	s.connected = false
	s.started = false
	s.changed = true
	s.status = "Подключение…"
	go s.dial(s.epoch, net.JoinHostPort(s.address, strconv.Itoa(s.port)), s.name, s.password, s.key)
}
func (s *session) dial(epoch uint64, address, name, secret string, key *rsa.PrivateKey) {
	var e error
	if key == nil {
		key, e = rsa.GenerateKey(rand.Reader, 2048)
		if e != nil {
			s.dialFailure(epoch, e.Error())
			return
		}
	}
	c, e := net.DialTimeout("tcp4", address, 8*time.Second)
	if e != nil {
		s.dialFailure(epoch, "Не удалось подключиться к ведущему")
		return
	}
	p := newPeer(c)
	s.mu.Lock()
	if s.epoch != epoch {
		s.mu.Unlock()
		p.close()
		return
	}
	s.key = key
	s.clients[p] = true
	s.mu.Unlock()
	reason := ""
	defer func() { s.disconnected(p, epoch, reason) }()
	c.SetReadDeadline(time.Now().Add(12 * time.Second))
	k, b, e := readPacket(c, maxInput)
	if e != nil || k != challenge {
		return
	}
	credentials, e := makeLogin(secret, b, name, key)
	if e != nil {
		return
	}
	roomID := strings.Split(b, ":")[1]
	if writePacket(c, packet(login, credentials)) != nil {
		return
	}
	k, b, e = readPacket(c, maxInput)
	if e != nil {
		return
	}
	if k == reject {
		reason = "Вход отклонён. Проверьте пароль"
		if b == "kicked" {
			reason = "Ведущий исключил вас из этой комнаты"
		}
		return
	}
	f := strings.Split(b, "\x00")
	if k != welcome || len(f) != 3 || f[0] != identityID(&key.PublicKey) || !validName(f[1], 48) || !isFlag(f[2]) {
		return
	}
	s.mu.Lock()
	if s.epoch != epoch {
		s.mu.Unlock()
		return
	}
	p.id = "host"
	s.localID = f[0]
	s.room = f[1]
	s.locked = f[2] == "1"
	s.connecting = false
	s.connected = true
	// A successful authenticated reconnect receives a full snapshot from this socket.
	// Never hand a buffered event from a prior socket to a newly started scene.
	s.latest = ""
	s.hasWorld = false
	s.worldEvent = false
	s.roomID = roomID
	s.status = "В лобби"
	s.changed = true
	s.mu.Unlock()
	go p.writeLoop()
	for {
		c.SetReadDeadline(time.Now().Add(30 * time.Second))
		k, b, e = readPacket(c, maxWorld)
		if e != nil {
			return
		}
		s.mu.Lock()
		p.receiveCount(b)
		valid := s.epoch == epoch
		if valid {
			switch k {
			case reject:
				if b == "kicked" {
					reason = "Ведущий исключил вас из этой комнаты"
				}
				valid = false
			case roomDetails:
				var v roomView
				valid = !s.panel.queried.IsZero() && json.Unmarshal([]byte(b), &v) == nil && v.Protocol == 1
				if valid {
					s.panel.guest = &v
				}
			case udpOffer:
				if s.started && p.udpRequested {
					p.startUDP(b, false)
				}
			case capabilityAck:
				valid = s.started && b == ""
				if valid {
					p.extended.Store(true)
					if !p.udpRequested {
						p.udpRequested = true
						p.queue(packet(input, udpCapability))
					}
					p.probe(time.Now())
				}
			case ping, pong:
				valid = p.echo(k, b)
			case worldDelta:
				valid = s.receiveDeltaLocked(p, b)
			default:
				valid = s.receiveHostLocked(k, b)
			}
		}
		s.mu.Unlock()
		if !valid {
			return
		}
	}
}

// A failed baseline must never enter the game. The sender periodically sends an
// independent full snapshot, so the player can stay in the same authenticated room.
func (s *session) receiveDeltaLocked(p *peer, b string) bool {
	if !p.extended.Load() || !s.started {
		return false
	}
	if !s.hasWorld {
		return true
	}
	next, err := decodeWorldDelta([]byte(s.latest), []byte(b))
	if err != nil || !utf8.Valid(next) {
		s.worldEvent = false
		s.hasWorld = false
		return true
	}
	if !s.receiveHostLocked(world, string(next)) {
		return false
	}
	p.deltas.Add(1)
	return true
}

func (s *session) dialFailure(epoch uint64, reason string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.epoch == epoch {
		s.clientLostLocked(reason)
	}
}
func (s *session) receiveHostLocked(k byte, b string) bool {
	switch k {
	case heartbeat:
		return b == ""
	case member:
		f := strings.Split(b, "\x00")
		if len(f) != 3 || !validID(f[0]) || !validName(f[1], 32) || !isFlag(f[2]) {
			return false
		}
		s.players[f[0]] = person{ID: f[0], Name: f[1], Online: f[2] == "1"}
		s.changed = true
	case start:
		if s.started || b != "" {
			return false
		}
		s.started = true
		s.status = "Игра идёт"
		s.changed = true
	case world:
		if !s.started {
			return false
		}
		s.latest = b
		s.hasWorld = true
		s.worldEvent = true
	default:
		return false
	}
	return true
}
