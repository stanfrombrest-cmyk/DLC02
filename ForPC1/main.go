package main

// =========================================================================
//  DLC-02 Panel for PC (Windows/Linux/macOS)
//  Та же веб-панель, что и в прошивке WT32-ETH01, но запускается на ПК:
//  ПК -> Modbus TCP :502 -> Mean Well DLC-02 -> DALI
//
//  Настройки: файл dlc02pc.json рядом с программой (создаётся при первом
//  запуске). Веб-интерфейс: http://localhost:8080
// =========================================================================

import (
	_ "embed"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"time"
)

//go:embed index.html
var indexHTML []byte

// ---------------------------------------------------------------- конфиг

type Config struct {
	DlcIP      string            `json:"dlcIp"`
	DlcPort    int               `json:"dlcPort"`
	DlcUnit    int               `json:"dlcUnit"`
	ListenPort int               `json:"listenPort"`
	PollMs     int               `json:"pollMs"`
	AutoScan   bool              `json:"autoScan"`
	Names      map[string]string `json:"names"`
	Masks      [2]uint64         `json:"masks"`
	MQTT       MqttCfg           `json:"mqtt"`
}

func defaultConfig() Config {
	return Config{
		DlcIP: "192.168.1.25", DlcPort: 502, DlcUnit: 255,
		ListenPort: 8080, PollMs: 1000, AutoScan: true,
		Names: map[string]string{},
		MQTT:  defaultMqtt(),
	}
}

var (
	cfgPath string
	cfg     Config
	cfgMu   sync.Mutex
)

func loadConfig(path string) Config {
	c := defaultConfig()
	data, err := os.ReadFile(path)
	if err == nil {
		if err := json.Unmarshal(data, &c); err != nil {
			log.Printf("[CFG] не удалось прочитать %s (%v), использую настройки по умолчанию", path, err)
			c = defaultConfig()
		}
	}
	if c.Names == nil {
		c.Names = map[string]string{}
	}
	if c.ListenPort <= 0 {
		c.ListenPort = 8080
	}
	return c
}

func saveConfig() {
	cfgMu.Lock()
	defer cfgMu.Unlock()
	data, err := json.MarshalIndent(cfg, "", "  ")
	if err != nil {
		return
	}
	_ = os.WriteFile(cfgPath, append(data, '\n'), 0644)
}

// ---------------------------------------------------------- Modbus TCP

const (
	regRelayR  = 33001 // FC03: статус реле (старшие байты слов)
	regRelayW  = 43001 // FC10: запись реле
	regGearW   = 41001 // FC10: команда светильнику
	regQueryW  = 42001 // FC17: запрос к светильнику
	regQueryR  = 32001 // FC17: ответ на запрос
	regRawW    = 40001 // FC17: прозрачная передача DALI
	regRawR    = 30001 // FC17: ответ DALI

	busA = 1
	busB = 2

	addrBcast = 0xFF
	groupFlag = 0x80

	fOnOff = 1
	fLevel = 2
	fScene = 3

	qLevel = 1

	mbMinPeriod = 110 * time.Millisecond // DLC-02: min request period 100 мс
	mbBackoff   = 5 * time.Second
	mbTmoRelay  = 400 * time.Millisecond
	mbTmoCtrl   = 800 * time.Millisecond
	mbTmoQuery  = 1200 * time.Millisecond
	mbTmoRaw    = 1500 * time.Millisecond
)

type MBClient struct {
	mu       sync.Mutex
	ip       string
	port     int
	unit     byte
	conn     net.Conn
	tid      uint16
	serial   uint8
	lastReq  time.Time
	lastFail time.Time
	online   bool
	txCount  uint64
	errCount uint64
}

func (c *MBClient) setTarget(ip string, port, unit int) {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.ip, c.port, c.unit = ip, port, byte(unit)
	c.closeLocked()
	c.online = false
	c.lastFail = time.Time{}
}

func (c *MBClient) closeLocked() {
	if c.conn != nil {
		_ = c.conn.Close()
		c.conn = nil
	}
}

func (c *MBClient) markFail() {
	c.online = false
	c.lastFail = time.Now()
	c.closeLocked()
}

func (c *MBClient) Online() bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.online
}

func (c *MBClient) TxCount() uint64 {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.txCount
}

func (c *MBClient) ErrCount() uint64 {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.errCount
}

func (c *MBClient) BackoffActive() bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	return !c.lastFail.IsZero() && time.Since(c.lastFail) < mbBackoff
}

func (c *MBClient) throttle() {
	if !c.lastReq.IsZero() {
		if d := mbMinPeriod - time.Since(c.lastReq); d > 0 {
			time.Sleep(d)
		}
	}
	c.lastReq = time.Now()
}

func (c *MBClient) connectLocked() error {
	c.closeLocked()
	conn, err := net.DialTimeout("tcp",
		net.JoinHostPort(c.ip, strconv.Itoa(c.port)), 3*time.Second)
	if err != nil {
		return err
	}
	c.conn = conn
	return nil
}

// transact: req = PDU (fc+data); ответ = PDU (fc+data)
func (c *MBClient) transact(req []byte, tmo time.Duration, retry bool) ([]byte, error) {
	c.mu.Lock()
	defer c.mu.Unlock()

	if !c.lastFail.IsZero() && time.Since(c.lastFail) < mbBackoff {
		return nil, errors.New("пауза после ошибки связи")
	}
	attempts := 1
	if retry {
		attempts = 2
	}
	var lastErr error
	for a := 0; a < attempts; a++ {
		c.throttle()
		if c.conn == nil {
			if err := c.connectLocked(); err != nil {
				c.markFail()
				lastErr = err
				log.Printf("[MB] connect fail: %v", err)
				continue
			}
		}
		c.tid++
		tid := c.tid
		mbap := []byte{
			byte(tid >> 8), byte(tid), 0, 0,
			byte((len(req) + 1) >> 8), byte(len(req) + 1), c.unit,
		}
		_ = c.conn.SetDeadline(time.Now().Add(tmo))
		if _, err := c.conn.Write(append(mbap, req...)); err != nil {
			c.markFail()
			lastErr = err
			log.Printf("[MB] write fail: %v", err)
			continue
		}
		hdr := make([]byte, 7)
		if _, err := io.ReadFull(c.conn, hdr); err != nil {
			c.markFail()
			lastErr = err
			log.Printf("[MB] read hdr fail: %v", err)
			continue
		}
		rTid := uint16(hdr[0])<<8 | uint16(hdr[1])
		rLen := int(hdr[4])<<8 | int(hdr[5])
		if rTid != tid || rLen < 2 || rLen > 254 {
			c.markFail()
			lastErr = errors.New("некорректный MBAP-заголовок")
			log.Printf("[MB] bad MBAP: tid=%d rTid=%d rLen=%d", tid, rTid, rLen)
			continue
		}
		body := make([]byte, rLen-1) // fc + data
		if _, err := io.ReadFull(c.conn, body); err != nil {
			c.markFail()
			lastErr = err
			log.Printf("[MB] read body fail: %v", err)
			continue
		}
		c.online = true
		c.lastFail = time.Time{}
		c.txCount++
		if body[0]&0x80 != 0 {
			c.errCount++
			if len(body) >= 2 {
				return nil, fmt.Errorf("modbus-исключение, код %d", body[1])
			}
			return nil, errors.New("modbus-исключение")
		}
		return body, nil
	}
	if lastErr == nil {
		lastErr = errors.New("нет связи")
	}
	return nil, lastErr
}

func (c *MBClient) readHolding(addr, qty uint16, tmo time.Duration) ([]uint16, error) {
	req := []byte{0x03, byte(addr >> 8), byte(addr), byte(qty >> 8), byte(qty)}
	body, err := c.transact(req, tmo, true)
	if err != nil {
		return nil, err
	}
	if body[0] != 0x03 || len(body) != int(2+2*qty) {
		return nil, errors.New("некорректный ответ FC03")
	}
	out := make([]uint16, qty)
	for i := range out {
		out[i] = uint16(body[2+2*i])<<8 | uint16(body[3+2*i])
	}
	return out, nil
}

func (c *MBClient) writeRegs(addr uint16, vals []uint16, tmo time.Duration) error {
	req := make([]byte, 6+len(vals)*2)
	req[0] = 0x10
	req[1] = byte(addr >> 8)
	req[2] = byte(addr)
	req[3] = byte(len(vals) >> 8)
	req[4] = byte(len(vals))
	req[5] = byte(len(vals) * 2)
	for i, v := range vals {
		req[6+2*i] = byte(v >> 8)
		req[7+2*i] = byte(v)
	}
	body, err := c.transact(req, tmo, true)
	if err != nil {
		return err
	}
	if body[0] != 0x10 || len(body) < 5 {
		return errors.New("некорректный ответ FC10")
	}
	return nil
}

func (c *MBClient) readWriteRegs(rAddr, rQty, wAddr uint16, wvals []uint16, tmo time.Duration) ([]uint16, error) {
	req := make([]byte, 10+len(wvals)*2)
	req[0] = 0x17
	req[1] = byte(rAddr >> 8)
	req[2] = byte(rAddr)
	req[3] = byte(rQty >> 8)
	req[4] = byte(rQty)
	req[5] = byte(wAddr >> 8)
	req[6] = byte(wAddr)
	req[7] = byte(len(wvals) >> 8)
	req[8] = byte(len(wvals))
	req[9] = byte(len(wvals) * 2)
	for i, v := range wvals {
		req[10+2*i] = byte(v >> 8)
		req[11+2*i] = byte(v)
	}
	body, err := c.transact(req, tmo, true)
	if err != nil {
		return nil, err
	}
	if body[0] != 0x17 || len(body) != int(2+2*rQty) {
		return nil, errors.New("некорректный ответ FC17")
	}
	out := make([]uint16, rQty)
	for i := range out {
		out[i] = uint16(body[2+2*i])<<8 | uint16(body[3+2*i])
	}
	return out, nil
}

// ------------------------------------------------------ драйвер DLC-02

func (c *MBClient) ctrlGear(bus, addrByte, feature, value byte) error {
	return c.writeRegs(regGearW, []uint16{
		uint16(bus)<<8 | uint16(addrByte),
		uint16(feature)<<8 | uint16(value),
		0, 0,
	}, mbTmoCtrl)
}

func (c *MBClient) gearOnOff(bus, addrByte byte, on bool) error {
	v := byte(0)
	if on {
		v = 1
	}
	return c.ctrlGear(bus, addrByte, fOnOff, v)
}

func (c *MBClient) gearLevel(bus, addrByte, level byte) error {
	if level > 254 {
		level = 254 // 255 = MASK по DALI — не используем
	}
	return c.ctrlGear(bus, addrByte, fLevel, level)
}

func (c *MBClient) gearScene(bus, addrByte, scene byte) error {
	return c.ctrlGear(bus, addrByte, fScene, scene&0x0F)
}

func (c *MBClient) readRelays() ([4]bool, error) {
	var r [4]bool
	w, err := c.readHolding(regRelayR, 4, mbTmoRelay)
	if err != nil {
		return r, err
	}
	for i := 0; i < 4; i++ {
		r[i] = (w[i]>>8)&0x01 != 0
	}
	return r, nil
}

func (c *MBClient) writeRelays(rel [4]bool) error {
	w := make([]uint16, 4)
	for i := 0; i < 4; i++ {
		if rel[i] {
			w[i] = 0x0100
		}
	}
	return c.writeRegs(regRelayW, w, mbTmoCtrl)
}

func (c *MBClient) queryGear(bus, addrByte, sel byte) (status, value byte, err error) {
	c.mu.Lock()
	c.serial++
	if c.serial == 0 {
		c.serial = 1
	}
	serial := c.serial
	c.mu.Unlock()

	wq := []uint16{
		uint16(serial)<<8 | uint16(bus),
		uint16(addrByte)<<8 | uint16(sel),
	}
	a, err := c.readWriteRegs(regQueryR, 4, regQueryW, wq, mbTmoQuery)
	if err != nil {
		return 0, 0, err
	}
	return byte(a[1] & 0xFF), byte(a[2] >> 8), nil
}

func (c *MBClient) rawDali(bus, flags, mode, hi, mi, lo, d0, d1, d2, dt byte) (st, bhi, bmi, blo byte, err error) {
	c.mu.Lock()
	c.serial++
	if c.serial == 0 {
		c.serial = 1
	}
	serial := c.serial
	c.mu.Unlock()

	w := []uint16{
		uint16(0x12)<<8 | uint16(serial),
		uint16(bus)<<8 | uint16(flags),
		uint16(mode)<<8 | uint16(hi),
		uint16(mi)<<8 | uint16(lo),
		uint16(d0)<<8 | uint16(d1),
		uint16(d2)<<8 | uint16(dt),
	}
	a, err := c.readWriteRegs(regRawR, 4, regRawW, w, mbTmoRaw)
	if err != nil {
		return 0, 0, 0, 0, err
	}
	return byte(a[1] & 0xFF), byte(a[2] >> 8), byte(a[2] & 0xFF), byte(a[3] >> 8), nil
}

// ----------------------------------------------------------- состояние

type lampState struct {
	Level byte
	Valid bool
}

var (
	stMu       sync.Mutex
	relays     [4]bool
	relayValid bool
	lamps      [2][64]lampState
	masks      [2]uint64
	rr         int

	scanActive bool
	scanBuses  uint8
	scanBusIdx = -1
	scanAddr   int
	scanFound  [2]int
	scanFails  int
	scanErr    bool
	scanStart  time.Time

	mb MBClient
)

func busID(idx int) byte {
	if idx == 1 {
		return busB
	}
	return busA
}

func scanFinish() {
	scanActive = false
	scanBusIdx = -1
	cfgMu.Lock()
	cfg.Masks = masks
	cfgMu.Unlock()
	saveConfig()
	mqttRepublishDiscovery() // обновить сущности в HA (новые/исчезнувшие)
	fmt.Printf("[SCAN] завершено: A=%d B=%d за %s\n",
		scanFound[0], scanFound[1], time.Since(scanStart).Round(time.Second))
}

func scanStep() {
	if !scanActive {
		return
	}
	if mb.BackoffActive() {
		return // ждём восстановления связи, адрес не двигаем
	}
	if scanBusIdx < 0 {
		if scanBuses&0x01 != 0 {
			scanBusIdx, scanAddr, scanFails = 0, 0, 0
		} else if scanBuses&0x02 != 0 {
			scanBusIdx, scanAddr, scanFails = 1, 0, 0
		} else {
			scanFinish()
			return
		}
	}
	st, val, err := mb.queryGear(busID(scanBusIdx), byte(scanAddr), qLevel)
	if err != nil {
		scanFails++
		if scanFails >= 3 {
			scanErr = true
			scanFinish()
			return
		}
	} else {
		scanFails = 0
		if st == 1 {
			masks[scanBusIdx] |= 1 << uint(scanAddr)
			lamps[scanBusIdx][scanAddr] = lampState{val, true}
			scanFound[scanBusIdx]++
		} else {
			masks[scanBusIdx] &^= 1 << uint(scanAddr)
			lamps[scanBusIdx][scanAddr] = lampState{0, false}
		}
	}
	scanAddr++
	if scanAddr > 63 {
		if scanBusIdx == 0 && scanBuses&0x02 != 0 {
			scanBusIdx, scanAddr, scanFails = 1, 0, 0
		} else {
			scanFinish()
		}
	}
}

func startScan(buses uint8) {
	if scanActive {
		return
	}
	scanActive = true
	scanBuses = buses
	scanBusIdx = -1
	scanAddr = 0
	scanFound[0], scanFound[1] = 0, 0
	scanFails = 0
	scanErr = false
	scanStart = time.Now()
	fmt.Printf("[SCAN] старт (шины: %s%s)\n",
		map[bool]string{true: "A", false: ""}[buses&1 != 0],
		map[bool]string{true: "B", false: ""}[buses&2 != 0])
}

func pollLoop() {
	for {
		cfgMu.Lock()
		p := cfg.PollMs
		cfgMu.Unlock()
		if p < 200 {
			p = 200
		}
		time.Sleep(time.Duration(p) * time.Millisecond)
		if mb.BackoffActive() {
			continue
		}
		r, err := mb.readRelays()
		stMu.Lock()
		if err == nil {
			relays = r
			relayValid = true
		} else if mb.Online() {
			relayValid = false
		}
		stMu.Unlock()
		if err == nil {
			for i := 0; i < 4; i++ {
				mqttPublishRelay(i)
			}
		}
	}
}

func lampPollLoop() {
	for {
		time.Sleep(400 * time.Millisecond)
		if scanActive || mb.BackoffActive() {
			continue
		}
		stMu.Lock()
		target := -1
		for k := 0; k < 128; k++ {
			i := (rr + k) % 128
			if masks[i/64]&(1<<uint(i%64)) != 0 {
				target = i
				rr = (i + 1) % 128
				break
			}
		}
		stMu.Unlock()
		if target < 0 {
			continue
		}
		st, val, err := mb.queryGear(busID(target / 64), byte(target%64), qLevel)
		if err == nil && st == 1 {
			stMu.Lock()
			lamps[target/64][target%64] = lampState{val, true}
			stMu.Unlock()
			mqttPublishLamp(target / 64, target%64)
		} else if mb.Online() {
			stMu.Lock()
			lamps[target/64][target%64].Valid = false
			stMu.Unlock()
		}
	}
}

func scanLoop() {
	for {
		time.Sleep(20 * time.Millisecond)
		scanStep()
	}
}

// ------------------------------------------------------------- HTTP

func jsonReply(w http.ResponseWriter, v interface{}) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	_ = json.NewEncoder(w).Encode(v)
}

func replyOK(w http.ResponseWriter, ok bool, errMsg string) {
	m := map[string]interface{}{"ok": ok}
	if !ok && errMsg != "" {
		m["err"] = errMsg
	}
	jsonReply(w, m)
}

func bodyJSON(r *http.Request) map[string]interface{} {
	var m map[string]interface{}
	_ = json.NewDecoder(r.Body).Decode(&m)
	return m
}

func num(m map[string]interface{}, key string, def int) int {
	if v, ok := m[key].(float64); ok {
		return int(v)
	}
	return def
}

func str(m map[string]interface{}, key string) string {
	if v, ok := m[key].(string); ok {
		return v
	}
	return ""
}

func busFromReq(m map[string]interface{}) (byte, bool) {
	switch str(m, "bus") {
	case "a":
		return busA, true
	case "b":
		return busB, true
	}
	return 0, false
}

func statusHandler(w http.ResponseWriter, r *http.Request) {
	stMu.Lock()
	defer stMu.Unlock()

	masksA := make([]int, 64)
	masksB := make([]int, 64)
	lampsA := make([]int, 64)
	lampsB := make([]int, 64)
	for i := 0; i < 64; i++ {
		masksA[i] = boolToInt(masks[0]&(1<<uint(i)) != 0)
		masksB[i] = boolToInt(masks[1]&(1<<uint(i)) != 0)
		if masks[0]&(1<<uint(i)) == 0 {
			lampsA[i] = -1
		} else if !lamps[0][i].Valid {
			lampsA[i] = -2
		} else {
			lampsA[i] = int(lamps[0][i].Level)
		}
		if masks[1]&(1<<uint(i)) == 0 {
			lampsB[i] = -1
		} else if !lamps[1][i].Valid {
			lampsB[i] = -2
		} else {
			lampsB[i] = int(lamps[1][i].Level)
		}
	}

	total := 0
	if scanBuses&1 != 0 {
		total += 64
	}
	if scanBuses&2 != 0 {
		total += 64
	}
	done := total
	if scanActive {
		if scanBusIdx == 0 {
			done = scanAddr
		} else if scanBusIdx == 1 {
			done = map[bool]int{true: 64, false: 0}[scanBuses&1 != 0] + scanAddr
		} else {
			done = 0
		}
	}
	progress := 0
	if total > 0 {
		progress = done * 100 / total
	}

	busShown := 0
	if scanBusIdx >= 0 {
		busShown = int(busID(scanBusIdx))
	}

	jsonReply(w, map[string]interface{}{
		"online":     mb.Online(),
		"ip":         localIP(),
		"dip":        cfg.DlcIP,
		"dport":      cfg.DlcPort,
		"unit":       cfg.DlcUnit,
		"pollMs":     cfg.PollMs,
		"relays":     []bool{relays[0], relays[1], relays[2], relays[3]},
		"relayValid": relayValid,
		"masks":      map[string][]int{"a": masksA, "b": masksB},
		"lamps":      map[string][]int{"a": lampsA, "b": lampsB},
		"scan": map[string]interface{}{
			"active":   scanActive,
			"err":      scanErr,
			"bus":      busShown,
			"addr":     scanAddr,
			"foundA":   scanFound[0],
			"foundB":   scanFound[1],
			"progress": progress,
		},
	})
}

func boolToInt(b bool) int {
	if b {
		return 1
	}
	return 0
}

func configGetHandler(w http.ResponseWriter, r *http.Request) {
	cfgMu.Lock()
	defer cfgMu.Unlock()
	names := cfg.Names
	if names == nil {
		names = map[string]string{}
	}
	jsonReply(w, map[string]interface{}{
		"dlcIp": cfg.DlcIP, "dlcPort": cfg.DlcPort, "dlcUnit": cfg.DlcUnit,
		"pollMs": cfg.PollMs, "autoScan": cfg.AutoScan,
		"useStatic": false, "panelIp": "", "panelGw": "", "panelMask": "255.255.255.0",
		"panelIpNow": localIP(),
		"names":      names,
		"mqtt": map[string]interface{}{
			"enabled": cfg.MQTT.Enabled, "broker": cfg.MQTT.Broker,
			"port": cfg.MQTT.Port, "user": cfg.MQTT.User, "pass": cfg.MQTT.Pass,
			"groups": cfg.MQTT.Groups,
			"baseTopic": cfg.MQTT.BaseTopic, "discoveryPrefix": cfg.MQTT.DiscoveryPrefix,
		},
	})
}

func configPostHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	cfgMu.Lock()
	if s := str(m, "dlcIp"); s != "" {
		cfg.DlcIP = s
	}
	if v := num(m, "dlcPort", 0); v >= 1 && v <= 65535 {
		cfg.DlcPort = v
	}
	if v := num(m, "dlcUnit", 0); v >= 1 && v <= 255 {
		cfg.DlcUnit = v
	}
	if v := num(m, "pollMs", 0); v >= 200 && v <= 60000 {
		cfg.PollMs = v
	}
	cfg.AutoScan = num(m, "autoScan", boolToInt(cfg.AutoScan)) != 0
	if mq, ok := m["mqtt"].(map[string]interface{}); ok {
		cfg.MQTT.Enabled = num(mq, "enabled", boolToInt(cfg.MQTT.Enabled)) != 0
		if s := str(mq, "broker"); s != "" {
			cfg.MQTT.Broker = s
		}
		if v := num(mq, "port", 0); v >= 1 && v <= 65535 {
			cfg.MQTT.Port = v
		}
		if s := str(mq, "user"); s != "" {
			cfg.MQTT.User = s
		}
		if s, ok := mq["pass"].(string); ok { // пустой пароль — легально
			cfg.MQTT.Pass = s
		}
		cfg.MQTT.Groups = num(mq, "groups", boolToInt(cfg.MQTT.Groups)) != 0
	}
	newIP := cfg.DlcIP
	cfgMu.Unlock()

	saveConfig()
	mb.setTarget(newIP, cfg.DlcPort, cfg.DlcUnit)
	fmt.Printf("[CFG] DLC-02 -> %s:%d unit=%d\n", newIP, cfg.DlcPort, cfg.DlcUnit)
	mqttApply() // переподключить MQTT, если настройки изменились
	replyOK(w, true, "")
}

func lampHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	bus, ok := busFromReq(m)
	if !ok {
		replyOK(w, false, "bus = a|b")
		return
	}
	addr := num(m, "addr", -1)
	level := num(m, "level", -1)
	if addr < 0 || addr > 63 || level < 0 || level > 254 {
		replyOK(w, false, "addr 0-63, level 0-254")
		return
	}
	err := mb.gearLevel(bus, byte(addr), byte(level))
	bi := 0
	if bus == busB {
		bi = 1
	}
	if err == nil {
		stMu.Lock()
		lamps[bi][addr] = lampState{byte(level), true}
		stMu.Unlock()
		mqttPublishLamp(bi, addr)
	}
	replyOK(w, err == nil, errText(err))
}

func lampPowerHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	bus, ok := busFromReq(m)
	if !ok {
		replyOK(w, false, "bus = a|b")
		return
	}
	addr := num(m, "addr", -1)
	on := num(m, "on", -1)
	if addr < 0 || addr > 63 || on < 0 || on > 1 {
		replyOK(w, false, "addr 0-63, on 0|1")
		return
	}
	err := mb.gearOnOff(bus, byte(addr), on == 1)
	bi := 0
	if bus == busB {
		bi = 1
	}
	lvl := -1
	if err == nil {
		st, val, qerr := mb.queryGear(bus, byte(addr), qLevel)
		if qerr == nil && st == 1 {
			stMu.Lock()
			lamps[bi][addr] = lampState{val, true}
			stMu.Unlock()
			lvl = int(val)
		}
		mqttPublishLamp(bi, addr)
	}
	mOut := map[string]interface{}{"ok": err == nil}
	if err == nil {
		mOut["level"] = lvl
	} else {
		mOut["err"] = errText(err)
	}
	jsonReply(w, mOut)
}

func relayHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	idx := num(m, "idx", -1)
	on := num(m, "on", -1)
	if idx < 0 || idx > 3 || on < 0 || on > 1 {
		replyOK(w, false, "idx 0-3, on 0|1")
		return
	}
	stMu.Lock()
	relays[idx] = on == 1
	cur := relays
	stMu.Unlock()
	err := mb.writeRelays(cur)
	if err == nil {
		stMu.Lock()
		relayValid = true
		stMu.Unlock()
		mqttPublishRelay(idx)
	}
	replyOK(w, err == nil, errText(err))
}

func relayAllHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	on := num(m, "on", -1)
	if on < 0 || on > 1 {
		replyOK(w, false, "on 0|1")
		return
	}
	var cur [4]bool
	for i := 0; i < 4; i++ {
		cur[i] = on == 1
	}
	err := mb.writeRelays(cur)
	if err == nil {
		stMu.Lock()
		relays = cur
		relayValid = true
		stMu.Unlock()
		for i := 0; i < 4; i++ {
			mqttPublishRelay(i)
		}
	}
	replyOK(w, err == nil, errText(err))
}

func groupHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	bus, ok := busFromReq(m)
	if !ok {
		replyOK(w, false, "bus = a|b")
		return
	}
	group := num(m, "group", -1)
	if group < 0 || group > 15 {
		replyOK(w, false, "group 0-15")
		return
	}
	level := num(m, "level", -1)
	on := num(m, "on", -1)
	var err error
	switch {
	case level >= 0 && level <= 254:
		err = mb.gearLevel(bus, groupFlag|byte(group), byte(level))
	case on == 0 || on == 1:
		err = mb.gearOnOff(bus, groupFlag|byte(group), on == 1)
	default:
		replyOK(w, false, "нужен on или level")
		return
	}
	replyOK(w, err == nil, errText(err))
}

func bcastHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	bus := str(m, "bus")
	level := num(m, "level", -1)
	on := num(m, "on", -1)
	scene := num(m, "scene", -1)

	do := func(b byte) error {
		switch {
		case scene >= 0:
			return mb.gearScene(b, addrBcast, byte(scene))
		case level >= 0 && level <= 254:
			return mb.gearLevel(b, addrBcast, byte(level))
		case on == 0 || on == 1:
			return mb.gearOnOff(b, addrBcast, on == 1)
		default:
			return errors.New("нужен on, level или scene")
		}
	}
	var err error
	n := 0
	if bus == "a" || bus == "ab" {
		n++
		if e := do(busA); e != nil {
			err = e
		}
	}
	if bus == "b" || bus == "ab" {
		n++
		if e := do(busB); e != nil {
			err = e
		}
	}
	if n == 0 {
		replyOK(w, false, "bus = a|b|ab")
		return
	}
	replyOK(w, err == nil, errText(err))
}

func scanHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	buses := str(m, "buses")
	var mask uint8
	if contains(buses, 'a') {
		mask |= 1
	}
	if contains(buses, 'b') {
		mask |= 2
	}
	if mask == 0 {
		replyOK(w, false, "Выберите шины a/b")
		return
	}
	if scanActive {
		replyOK(w, false, "Сканирование уже идёт")
		return
	}
	startScan(mask)
	replyOK(w, true, "")
}

func maskClearHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	bus := str(m, "bus")
	stMu.Lock()
	if contains(bus, 'a') || bus == "" {
		masks[0] = 0
		for i := 0; i < 64; i++ {
			lamps[0][i] = lampState{}
		}
	}
	if contains(bus, 'b') || bus == "" {
		masks[1] = 0
		for i := 0; i < 64; i++ {
			lamps[1][i] = lampState{}
		}
	}
	cfg.Masks = masks
	stMu.Unlock()
	saveConfig()
	replyOK(w, true, "")
}

func nameHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	bus, ok := busFromReq(m)
	if !ok {
		replyOK(w, false, "bus = a|b")
		return
	}
	addr := num(m, "addr", -1)
	if addr < 0 || addr > 63 {
		replyOK(w, false, "addr 0-63")
		return
	}
	key := "a"
	if bus == busB {
		key = "b"
	}
	key += strconv.Itoa(addr)
	cfgMu.Lock()
	name := str(m, "name")
	if name == "" {
		delete(cfg.Names, key)
	} else {
		runes := []rune(name)
		if len(runes) > 31 {
			name = string(runes[:31])
		}
		cfg.Names[key] = name
	}
	cfgMu.Unlock()
	saveConfig()
	// обновить имя сущности в HA (discovery с новым name)
	if bi, addr, ok := parseLampKey(key); ok {
		publishLampDiscovery(bi, addr)
	}
	replyOK(w, true, "")
}

func rawHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	bus := num(m, "bus", 1)
	if bus != busA && bus != busB {
		replyOK(w, false, "bus 1|2")
		return
	}
	var flags byte
	if num(m, "useD0", 0) != 0 {
		flags |= 0x01
	}
	if num(m, "useD1", 0) != 0 {
		flags |= 0x02
	}
	if num(m, "useD2", 0) != 0 {
		flags |= 0x04
	}
	if num(m, "useDT", 0) != 0 {
		flags |= 0x08
	}
	if num(m, "twice", 0) != 0 {
		flags |= 0x10
	}
	st, hi, mi, lo, err := mb.rawDali(
		byte(bus), flags,
		byte(num(m, "mode", 0)), byte(num(m, "hi", 0)), byte(num(m, "mi", 0)), byte(num(m, "lo", 0)),
		byte(num(m, "dtr0", 0)), byte(num(m, "dtr1", 0)), byte(num(m, "dtr2", 0)), byte(num(m, "devType", 0)))
	if err != nil {
		replyOK(w, false, errText(err))
		return
	}
	jsonReply(w, map[string]interface{}{
		"ok": true, "status": int(st), "b": []int{int(hi), int(mi), int(lo)},
	})
}

func subnetOf(ip string) string {
	parts := strings.Split(ip, ".")
	if len(parts) != 4 {
		return ""
	}
	for _, p := range parts[:3] {
		if _, err := strconv.Atoi(p); err != nil || p == "" {
			return ""
		}
	}
	return strings.Join(parts[:3], ".")
}

// modbusProbe проверяет, что на открытом порту живёт Modbus TCP-сервер:
// шлёт FC03 чтение 33001 (0x80E9, как у DLC-02) и смотрит корректность ответа
func modbusProbe(conn net.Conn) bool {
	_ = conn.SetDeadline(time.Now().Add(800 * time.Millisecond))
	req := []byte{0x03, 0x80, 0xE9, 0x00, 0x04}
	mbap := []byte{0x00, 0x01, 0x00, 0x00, 0x00, byte(len(req) + 1), 0xFF}
	if _, err := conn.Write(append(mbap, req...)); err != nil {
		return false
	}
	hdr := make([]byte, 7)
	if _, err := io.ReadFull(conn, hdr); err != nil {
		return false
	}
	rLen := int(hdr[4])<<8 | int(hdr[5])
	if rLen < 2 || rLen > 250 {
		return false
	}
	body := make([]byte, rLen-1)
	if _, err := io.ReadFull(conn, body); err != nil {
		return false
	}
	return body[0] == 0x03 && len(body) >= 2
}

func scanSubnet(base string, port int) []map[string]interface{} {
	type res struct {
		ip     string
		modbus bool
	}
	results := make([]res, 254)
	var wg sync.WaitGroup
	sem := make(chan struct{}, 64)
	for i := 1; i <= 254; i++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			sem <- struct{}{}
			defer func() { <-sem }()
			ip := fmt.Sprintf("%s.%d", base, i)
			conn, err := net.DialTimeout("tcp",
				net.JoinHostPort(ip, strconv.Itoa(port)), 500*time.Millisecond)
			if err != nil {
				return
			}
			modbus := modbusProbe(conn)
			_ = conn.Close()
			results[i-1] = res{ip, modbus}
		}(i)
	}
	wg.Wait()
	out := []map[string]interface{}{}
	for _, r := range results {
		if r.ip != "" {
			out = append(out, map[string]interface{}{
				"ip": r.ip, "modbus": r.modbus,
			})
		}
	}
	return out
}

func findLanHandler(w http.ResponseWriter, r *http.Request) {
	m := bodyJSON(r)
	base := str(m, "base")
	if base == "" {
		base = subnetOf(localIP())
	}
	if base == "" {
		cfgMu.Lock()
		base = subnetOf(cfg.DlcIP)
		cfgMu.Unlock()
	}
	if base == "" {
		base = "192.168.1"
	}
	port := cfg.DlcPort
	if v := num(m, "port", 0); v > 0 && v < 65536 {
		port = v
	}
	fmt.Printf("[FIND] скан %s.1-254 порт %d...\n", base, port)
	found := scanSubnet(base, port)
	fmt.Printf("[FIND] найдено: %d\n", len(found))
	jsonReply(w, map[string]interface{}{
		"ok": true, "base": base, "port": port, "found": found,
	})
}

func rootHandler(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	_, _ = w.Write(indexHTML)
}

func rebootHandler(w http.ResponseWriter, r *http.Request) {
	// на ПК просто подтверждение — перезагрузка не нужна
	jsonReply(w, map[string]interface{}{"ok": true})
}

func errText(err error) string {
	if err == nil {
		return ""
	}
	return err.Error()
}

func contains(s string, c byte) bool {
	for i := 0; i < len(s); i++ {
		if s[i] == c {
			return true
		}
	}
	return false
}

func localIP() string {
	conn, err := net.Dial("udp", "8.8.8.8:80")
	if err != nil {
		return ""
	}
	defer conn.Close()
	return conn.LocalAddr().(*net.UDPAddr).IP.String()
}

func openBrowser(url string) {
	var cmd *exec.Cmd
	switch runtime.GOOS {
	case "windows":
		cmd = exec.Command("rundll32", "url.dll,FileProtocolHandler", url)
	case "darwin":
		cmd = exec.Command("open", url)
	default:
		cmd = exec.Command("xdg-open", url)
	}
	_ = cmd.Start()
}

// --------------------------------------------------------------- main

func main() {
	cfgFlag := flag.String("config", "", "путь к dlc02pc.json (по умолчанию — рядом с программой)")
	portFlag := flag.Int("port", 0, "порт веб-панели (перекрывает конфиг)")
	noOpen := flag.Bool("no-open", false, "не открывать браузер автоматически")
	flag.Parse()

	exe, err := os.Executable()
	if err != nil {
		exe = "."
	}
	cfgPath = *cfgFlag
	if cfgPath == "" {
		cfgPath = filepath.Join(filepath.Dir(exe), "dlc02pc.json")
	}
	cfg = loadConfig(cfgPath)
	if *portFlag > 0 {
		cfg.ListenPort = *portFlag
	}
	if _, err := os.Stat(cfgPath); os.IsNotExist(err) {
		saveConfig()
	}

	mb.setTarget(cfg.DlcIP, cfg.DlcPort, cfg.DlcUnit)
	stMu.Lock()
	masks[0], masks[1] = cfg.Masks[0], cfg.Masks[1]
	stMu.Unlock()

	go scanLoop()
	go pollLoop()
	go lampPollLoop()
	go mqttWorker()
	mqttApply()
	if cfg.AutoScan {
		startScan(3)
	}

	http.HandleFunc("/", rootHandler)
	http.HandleFunc("/api/status", statusHandler)
	http.HandleFunc("/api/config", func(w http.ResponseWriter, r *http.Request) {
		if r.Method == http.MethodPost {
			configPostHandler(w, r)
			return
		}
		configGetHandler(w, r)
	})
	http.HandleFunc("/api/lamp", lampHandler)
	http.HandleFunc("/api/lampPower", lampPowerHandler)
	http.HandleFunc("/api/relay", relayHandler)
	http.HandleFunc("/api/relayAll", relayAllHandler)
	http.HandleFunc("/api/group", groupHandler)
	http.HandleFunc("/api/bcast", bcastHandler)
	http.HandleFunc("/api/scan", scanHandler)
	http.HandleFunc("/api/maskClear", maskClearHandler)
	http.HandleFunc("/api/name", nameHandler)
	http.HandleFunc("/api/raw", rawHandler)
	http.HandleFunc("/api/findlan", findLanHandler)
	http.HandleFunc("/api/reboot", rebootHandler)

	url := fmt.Sprintf("http://localhost:%d/", cfg.ListenPort)
	fmt.Println("=========================================================")
	fmt.Println(" DLC-02 Panel for PC   |   Mean Well DLC-02 via Modbus TCP")
	fmt.Printf(" DLC-02: %s:%d  unit=%d\n", cfg.DlcIP, cfg.DlcPort, cfg.DlcUnit)
	fmt.Printf(" Config: %s\n", cfgPath)
	fmt.Printf(" Panel:  %s\n", url)
	if ip := localIP(); ip != "" {
		fmt.Printf("         http://%s:%d/  (с телефона в той же сети)\n", ip, cfg.ListenPort)
	}
	fmt.Println("=========================================================")

	if !*noOpen {
		openBrowser(url)
	}
	if err := http.ListenAndServe(fmt.Sprintf(":%d", cfg.ListenPort), nil); err != nil {
		log.Fatal("[WEB] ", err)
	}
}
