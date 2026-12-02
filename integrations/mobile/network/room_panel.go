package main

import (
	"encoding/json"
	"errors"
	"math"
	"strconv"
	"time"
)

// A client requests this extension only while viewing the room. A pre-extension
// host sees an ordinary unknown input, and never receives an unfamiliar frame.
const panelQuery = `{"op":"room-panel-v1"}`

type actorSummary struct {
	Look    int  `json:"look"`
	Dead    bool `json:"dead"`
	Pending bool `json:"pending"`
	Ready   bool `json:"ready"`
	Story   int  `json:"story"`
}
type roomSample struct {
	Story  int                     `json:"story"`
	Actors map[string]actorSummary `json:"actors"`
}
type playerDetails struct {
	ID          string   `json:"id"`
	Name        string   `json:"name"`
	Look        int      `json:"look"`
	Host        bool     `json:"host"`
	Status      string   `json:"status"`
	Deaths      int      `json:"deaths"`
	Ping        *float64 `json:"pingMs"`
	Jitter      *float64 `json:"jitterMs"`
	UDPLoss     *float64 `json:"udpProbeLossPercent"`
	TCPRetryPct *float64 `json:"tcpRetryPercent"`
}
type roomEvent struct {
	At   int    `json:"seconds"`
	Text string `json:"text"`
}
type roomView struct {
	Players     []playerDetails `json:"players"`
	Events      []roomEvent     `json:"events"`
	Seconds     int             `json:"seconds"`
	HostAddress string          `json:"hostAddress"`
	Port        int             `json:"port"`
	Protocol    int             `json:"protocol"`
	Differences int             `json:"objectiveDifferences"`
	PacketLoss  *float64        `json:"packetLoss"`
}
type roomPanel struct {
	localWorldDifferences *int
	fps, tickHz           *float64
	opened                time.Time
	queried               time.Time
	actors                map[string]actorSummary
	deaths                map[string]int
	kicked                map[string]bool
	events                []roomEvent
	story                 int
	guest                 *roomView
}

func newRoomPanel() roomPanel {
	return roomPanel{actors: make(map[string]actorSummary), deaths: make(map[string]int), kicked: make(map[string]bool), story: -1}
}
func (r *roomPanel) seconds() int {
	if r.opened.IsZero() {
		return 0
	}
	return int(time.Since(r.opened) / time.Second)
}
func (r *roomPanel) log(text string) {
	r.events = append(r.events, roomEvent{r.seconds(), text})
	if len(r.events) > 40 {
		r.events = r.events[len(r.events)-40:]
	}
}
func (s *session) observePanel(sample *roomSample) {
	if sample == nil {
		return
	}
	if sample.Story >= 0 && sample.Story != s.panel.story {
		previous := s.panel.story
		s.panel.story = sample.Story
		switch {
		case previous >= 0 && sample.Story == previous+1:
			s.panel.log("Задание " + strconv.Itoa(previous) + " завершено · текущая цель " + strconv.Itoa(sample.Story))
		case previous > sample.Story:
			s.panel.log("Возврат к цели " + strconv.Itoa(sample.Story))
		default:
			s.panel.log("Текущая цель " + strconv.Itoa(sample.Story))
		}
	}
	for id, a := range sample.Actors {
		seat, ok := s.players[id]
		if !ok || !seat.Online {
			continue
		}
		old, was := s.panel.actors[id]
		if !a.Ready {
			if was {
				old.Ready = false
				s.panel.actors[id] = old
			}
			continue
		}
		if a.Dead && !a.Pending && (!was || !old.Dead) {
			s.panel.deaths[id]++
			s.panel.log(seat.Name + " погиб(ла)")
		} else if was && (old.Dead || old.Pending) && !a.Dead && !a.Pending {
			s.panel.log(seat.Name + " вернулся(лась) в игру")
		}
		s.panel.actors[id] = a
	}
}
func (s *session) panelViewLocked() *roomView {
	if s.listener == nil {
		now := time.Now()
		if s.connected && s.started && now.Sub(s.panel.queried) >= time.Second {
			for p := range s.clients {
				if p.id == "host" {
					p.queue(packet(input, panelQuery))
				}
			}
			s.panel.queried = now
		}
		if s.panel.guest == nil {
			return nil
		}
		view := *s.panel.guest
		view.HostAddress = s.address
		view.Players = append([]playerDetails(nil), view.Players...)
		for connection := range s.clients {
			if connection.id != "host" {
				continue
			}
			for i := range view.Players {
				if view.Players[i].Host {
					view.Players[i].UDPLoss = udpLoss(connection.udpCounts(time.Now()))
					if c, ok := tcpCounters(connection.conn); ok {
						view.Players[i].TCPRetryPct = c.percent()
					}
					if connection.samples == 0 {
						continue
					}
					rtt, jitter := connection.rtt, connection.jitter
					view.Players[i].Ping = &rtt
					view.Players[i].Jitter = &jitter
				}
			}
		}
		return &view
	}
	state := s.stateLocked(false)
	view := &roomView{Protocol: 1, Port: s.port, Seconds: s.panel.seconds(), Events: append([]roomEvent{}, s.panel.events...)}
	if len(s.addresses) > 0 {
		view.HostAddress = s.addresses[0]
	}
	for _, seat := range state.Players {
		a, has := s.panel.actors[seat.ID]
		player := playerDetails{ID: seat.ID, Name: seat.Name, Host: seat.ID == "host", Look: -1, Status: "joining", Deaths: s.panel.deaths[seat.ID]}
		if has {
			player.Look = a.Look
		}
		switch {
		case !seat.Online:
			player.Status = "offline"
		case !has || !a.Ready:
		case a.Pending:
			player.Status = "respawning"
		case a.Dead:
			player.Status = "dead"
		default:
			player.Status = "alive"
		}
		if has && a.Ready && seat.Online && a.Story >= 0 && s.panel.story >= 0 && a.Story != s.panel.story {
			view.Differences++
		}
		for p := range s.clients {
			if p.id == seat.ID {
				player.UDPLoss = udpLoss(p.udpCounts(time.Now()))
				if c, ok := tcpCounters(p.conn); ok {
					player.TCPRetryPct = c.percent()
				}
				if p.samples == 0 {
					continue
				}
				v, j := math.Round(p.rtt*10)/10, math.Round(p.jitter*10)/10
				player.Ping, player.Jitter = &v, &j
			}
		}
		view.Players = append(view.Players, player)
	}
	return view
}
func (s *session) sendPanel(p *peer) {
	if time.Since(p.lastPanel) < time.Second {
		return
	}
	p.lastPanel = time.Now()
	if b, e := json.Marshal(s.panelViewLocked()); e == nil && len(b) <= maxWorld {
		p.queue(packet(roomDetails, string(b)))
	}
}
func (s *session) kick(id string) error {
	if s.listener == nil || id == "host" || !validID(id) || !s.players[id].Online {
		return errors.New("Участника может исключить только ведущий")
	}
	for p := range s.clients {
		if p.id != id {
			continue
		}
		s.panel.kicked[id] = true
		s.panel.log(s.players[id].Name + " исключён из комнаты")
		p.queue(packet(reject, "kicked"))
		time.AfterFunc(time.Second, p.close)
		return nil
	}
	return errors.New("Игрок уже отключился")
}
