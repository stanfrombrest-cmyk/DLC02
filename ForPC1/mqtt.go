package main

// =========================================================================
//  Мост MQTT + Home Assistant Discovery
//
//  Публикует в брокер (обычно Mosquitto broker в Home Assistant):
//   - discovery-конфиги (homeassistant/.../config) — HA сам создаёт
//     сущности: 4 реле как switch, светильники как light с яркостью,
//     группы как light
//   - состояния (retain) и принимает команды
//   - availability: dlc02/status = online/offline (LWT + монитор Modbus)
//
//  Топики (base = dlc02):
//   dlc02/status                        online | offline
//   dlc02/relay/{1..4}/state|set        ON | OFF
//   dlc02/lamp/{a0..b63}/state          ON | OFF
//   dlc02/lamp/{a0..b63}/brightness     0..255
//   dlc02/lamp/{a0..b63}/set            ON | OFF
//   dlc02/lamp/{a0..b63}/brightness/set 0..255
//   dlc02/group/{a0..b15}/...           как у ламп, без state (optimistic)
// =========================================================================

import (
	"encoding/json"
	"fmt"
	"log"
	"os"
	"strconv"
	"strings"
	"sync"
	"time"

	mqtt "github.com/eclipse/paho.mqtt.golang"
)

func init() {
	if os.Getenv("PAHO_DEBUG") != "" {
		mqtt.ERROR = log.New(os.Stderr, "[MQTT-E] ", 0)
		mqtt.WARN = log.New(os.Stderr, "[MQTT-W] ", 0)
		mqtt.DEBUG = log.New(os.Stderr, "[MQTT-D] ", 0)
	}
}

type MqttCfg struct {
	Enabled         bool   `json:"enabled"`
	Broker          string `json:"broker"`
	Port            int    `json:"port"`
	User            string `json:"user"`
	Pass            string `json:"pass"`
	Groups          bool   `json:"groups"`
	BaseTopic       string `json:"baseTopic"`
	DiscoveryPrefix string `json:"discoveryPrefix"`
}

func defaultMqtt() MqttCfg {
	return MqttCfg{Port: 1883, BaseTopic: "dlc02", DiscoveryPrefix: "homeassistant"}
}

var (
	mqttClient   mqtt.Client
	mqttPubMu    sync.Mutex                   // защита кеша публикации
	mqttCache    = map[string]string{}        // topic -> последний опубликованный payload
	mqttDiscMu   sync.Mutex                   // защита снапшота discovery
	mqttDisc     [2]uint64                    // маски ламп, для которых опубликован discovery
	mqttAvailOnce sync.Once                   // availability-цикл запускается один раз
	pendMu       sync.Mutex
	pendLevels   = map[string]byte{}          // "a5" -> DALI-уровень (коалесинг команд)
	pendKick     = make(chan struct{}, 1)
)

func mqttBase() string {
	cfgMu.Lock()
	defer cfgMu.Unlock()
	b := strings.Trim(cfg.MQTT.BaseTopic, "/")
	if b == "" {
		b = "dlc02"
	}
	return b
}

func mqttDiscPrefix() string {
	cfgMu.Lock()
	defer cfgMu.Unlock()
	p := strings.Trim(cfg.MQTT.DiscoveryPrefix, "/")
	if p == "" {
		p = "homeassistant"
	}
	return p
}

// ---------------------------------------------------------- подключение

func mqttApply() { // вызывается на старте и после сохранения настроек
	cfgMu.Lock()
	mc := cfg.MQTT
	cfgMu.Unlock()

	if mqttClient != nil {
		mqttClient.Disconnect(100)
		mqttClient = nil
	}
	if !mc.Enabled || mc.Broker == "" {
		fmt.Println("[MQTT] выключен")
		return
	}
	opts := mqtt.NewClientOptions().
		AddBroker(fmt.Sprintf("tcp://%s:%d", mc.Broker, mc.Port)).
		SetClientID("dlc02-panel").
		SetProtocolVersion(4). // MQTT 3.1.1 (Go-paho по умолчанию шлёт 3.1 "MQIsdp")
		SetUsername(mc.User).
		SetPassword(mc.Pass).
		SetOrderMatters(false).
		SetAutoReconnect(true).
		SetKeepAlive(30 * time.Second).
		SetWill(mqttBase()+"/status", "offline", 1, true).
		SetOnConnectHandler(onMqttConnect)
	mqttClient = mqtt.NewClient(opts)
	fmt.Printf("[MQTT] брокер %s:%d (user=%q)\n", mc.Broker, mc.Port, mc.User)
	mqttAvailOnce.Do(func() { go mqttAvailabilityLoop() })
	go func() { // первое подключение: явные ретраи, пока брокер не примет
		for {
			tok := mqttClient.Connect()
			if tok.WaitTimeout(10 * time.Second) && tok.Error() == nil {
				return // дальше разрывы закрывает SetAutoReconnect
			}
			time.Sleep(5 * time.Second)
		}
	}()
}

func onMqttConnect(c mqtt.Client) {
	base := mqttBase()
	fmt.Println("[MQTT] подключено к брокеру")
	topics := map[string]byte{
		base + "/relay/+/set":            1,
		base + "/lamp/+/set":             1,
		base + "/lamp/+/brightness/set":  1,
		base + "/group/+/set":            1,
		base + "/group/+/brightness/set": 1,
	}
	for t, q := range topics {
		if tok := c.Subscribe(t, q, mqttCommand); tok.Wait() && tok.Error() != nil {
			fmt.Printf("[MQTT] подписка %s: %v\n", t, tok.Error())
		}
	}
	mqttPubMu.Lock()
	mqttCache = map[string]string{} // после реконнекта переопубликуем всё
	mqttPubMu.Unlock()
	pub(mqttBase()+"/status", "online")
	mqttRepublishDiscovery()
	mqttRepublishStates()
}

// ---------------------------------------------------------- публикация

func pub(topic, payload string) {
	if mqttClient == nil || !mqttClient.IsConnectionOpen() {
		return
	}
	mqttPubMu.Lock()
	if mqttCache[topic] == payload {
		mqttPubMu.Unlock()
		return
	}
	mqttCache[topic] = payload
	mqttPubMu.Unlock()
	mqttClient.Publish(topic, 0, true, payload)
}

func pubRaw(topic, payload string) { // без кеша
	if mqttClient == nil || !mqttClient.IsConnectionOpen() {
		return
	}
	mqttPubMu.Lock()
	mqttCache[topic] = payload
	mqttPubMu.Unlock()
	mqttClient.Publish(topic, 0, true, payload)
}

func onOff(on bool) string {
	if on {
		return "ON"
	}
	return "OFF"
}

func daliToHa(l int) int { // DALI 0-254 -> HA 0-255
	return (l*255 + 127) / 254
}

func haToDali(v int) int { // HA 0-255 -> DALI 0-254
	if v < 0 {
		v = 0
	}
	if v > 255 {
		v = 255
	}
	return (v*254 + 127) / 255
}

func mqttPublishRelay(i int) {
	stMu.Lock()
	on := relays[i]
	stMu.Unlock()
	pub(fmt.Sprintf("%s/relay/%d/state", mqttBase(), i+1), onOff(on))
}

func mqttPublishLamp(bi, addr int) {
	stMu.Lock()
	present := masks[bi]&(1<<uint(addr)) != 0
	st := lamps[bi][addr]
	stMu.Unlock()
	if !present || !st.Valid {
		return
	}
	key := lampKey(bi, addr)
	base := mqttBase()
	pub(base+"/lamp/"+key+"/state", onOff(st.Level > 0))
	pub(base+"/lamp/"+key+"/brightness", strconv.Itoa(daliToHa(int(st.Level))))
}

func lampKey(bi, addr int) string {
	if bi == 1 {
		return "b" + strconv.Itoa(addr)
	}
	return "a" + strconv.Itoa(addr)
}

func parseLampKey(key string) (bi, addr int, ok bool) {
	if len(key) < 2 {
		return 0, 0, false
	}
	a, err := strconv.Atoi(key[1:])
	if err != nil || a < 0 || a > 63 {
		return 0, 0, false
	}
	if key[0] == 'a' {
		return 0, a, true
	}
	if key[0] == 'b' {
		return 1, a, true
	}
	return 0, 0, false
}

// ------------------------------------------------------ discovery

func mqttDeviceJSON() string {
	b, _ := json.Marshal(map[string]interface{}{
		"identifiers":  []string{"dlc02"},
		"name":         "Mean Well DLC-02",
		"manufacturer": "Mean Well",
		"model":        "DLC-02 DALI Controller",
	})
	return string(b)
}

func discPublish(entity, id string, cfgMap map[string]interface{}) {
	cfgMap["unique_id"] = id
	cfgMap["device"] = json.RawMessage(mqttDeviceJSON())
	cfgMap["availability_topic"] = mqttBase() + "/status"
	cfgMap["payload_available"] = "online"
	cfgMap["payload_not_available"] = "offline"
	b, err := json.Marshal(cfgMap)
	if err != nil {
		return
	}
	pubRaw(mqttDiscPrefix()+"/"+entity+"/"+id+"/config", string(b))
}

func discRemove(entity, id string) {
	pubRaw(mqttDiscPrefix()+"/"+entity+"/"+id+"/config", "")
}

func lampName(bi, addr int) string {
	key := lampKey(bi, addr)
	cfgMu.Lock()
	n := cfg.Names[key]
	cfgMu.Unlock()
	if n == "" {
		n = "Светильник " + strings.ToUpper(key[:1]) + key[1:]
	}
	return n
}

func publishLampDiscovery(bi, addr int) {
	key := lampKey(bi, addr)
	base := mqttBase()
	discPublish("light", "dlc02_lamp_"+key, map[string]interface{}{
		"~":                        base + "/lamp/" + key,
		"name":                     lampName(bi, addr),
		"command_topic":            "~/set",
		"state_topic":              "~/state",
		"brightness_command_topic": "~/brightness/set",
		"brightness_state_topic":   "~/brightness",
		"brightness_scale":         255,
		"on_command_type":          "brightness",
	})
}

func publishRelayDiscovery(i int) {
	base := mqttBase()
	discPublish("switch", "dlc02_relay_"+strconv.Itoa(i+1), map[string]interface{}{
		"~":             base + "/relay/" + strconv.Itoa(i+1),
		"name":          fmt.Sprintf("Реле K%d", i+1),
		"command_topic": "~/set",
		"state_topic":   "~/state",
		"payload_on":    "ON",
		"payload_off":   "OFF",
	})
}

func publishGroupDiscovery(bi int, g int) {
	key := lampKey(bi, g)
	base := mqttBase()
	busName := "A"
	if bi == 1 {
		busName = "B"
	}
	discPublish("light", "dlc02_group_"+key, map[string]interface{}{
		"~":                        base + "/group/" + key,
		"name":                     fmt.Sprintf("DLC-02 Группа %s%d", busName, g),
		"command_topic":            "~/set",
		"brightness_command_topic": "~/brightness/set",
		"brightness_scale":         255,
		"on_command_type":          "brightness",
		"optimistic":               true,
	})
}

func mqttRepublishDiscovery() {
	cfgMu.Lock()
	groups := cfg.MQTT.Groups
	cfgMu.Unlock()

	for i := 0; i < 4; i++ {
		publishRelayDiscovery(i)
	}

	// удаляем discovery исчезнувших ламп, публикуем для найденных
	mqttDiscMu.Lock()
	old := mqttDisc
	var cur [2]uint64
	stMu.Lock()
	cur[0], cur[1] = masks[0], masks[1]
	stMu.Unlock()
	mqttDisc = cur
	mqttDiscMu.Unlock()

	for bi := 0; bi < 2; bi++ {
		for a := 0; a < 64; a++ {
			bit := uint64(1) << uint(a)
			was := old[bi]&bit != 0
			now := cur[bi]&bit != 0
			switch {
			case now:
				publishLampDiscovery(bi, a)
			case was && !now:
				discRemove("light", "dlc02_lamp_"+lampKey(bi, a))
			}
		}
	}

	for bi := 0; bi < 2; bi++ {
		for g := 0; g < 16; g++ {
			if groups {
				publishGroupDiscovery(bi, g)
			} else {
				discRemove("light", "dlc02_group_"+lampKey(bi, g))
			}
		}
	}
}

func mqttRepublishStates() {
	for i := 0; i < 4; i++ {
		mqttPublishRelay(i)
	}
	for bi := 0; bi < 2; bi++ {
		for a := 0; a < 64; a++ {
			mqttPublishLamp(bi, a)
		}
	}
}

// availability: отражаем живость связи с DLC-02 (LWT прикрывает разрыв MQTT)
func mqttAvailabilityLoop() {
	last := ""
	for {
		time.Sleep(2 * time.Second)
		want := "offline"
		if mb.Online() {
			want = "online"
		}
		if want != last {
			last = want
			pubRaw(mqttBase()+"/status", want)
		}
	}
}

// ---------------------------------------------------------- команды

func topicSuffix(topic, prefix string) string {
	return strings.TrimPrefix(topic, prefix)
}

func mqttCommand(c mqtt.Client, msg mqtt.Message) {
	base := mqttBase()
	t := msg.Topic()
	pl := strings.TrimSpace(string(msg.Payload()))

	switch {
	case strings.HasPrefix(t, base+"/relay/"):
		// .../relay/N/set
		rest := topicSuffix(t, base+"/relay/")
		if !strings.HasSuffix(rest, "/set") {
			return
		}
		n, err := strconv.Atoi(strings.TrimSuffix(rest, "/set"))
		if err != nil || n < 1 || n > 4 {
			return
		}
		on := pl == "ON" || pl == "1" || pl == "on"
		go func() {
			stMu.Lock()
			relays[n-1] = on
			cur := relays
			stMu.Unlock()
			if err := mb.writeRelays(cur); err != nil {
				fmt.Printf("[MQTT] relay %d: %v\n", n, err)
				return
			}
			stMu.Lock()
			relayValid = true
			stMu.Unlock()
			mqttPublishRelay(n - 1)
		}()

	case strings.HasPrefix(t, base+"/lamp/"):
		rest := topicSuffix(t, base+"/lamp/")

		// сначала яркость: .../<key>/brightness/set
		if strings.HasSuffix(rest, "/brightness/set") {
			key := strings.TrimSuffix(rest, "/brightness/set")
			if _, _, ok := parseLampKey(key); !ok {
				return
			}
			v, err := strconv.Atoi(pl)
			if err != nil {
				return
			}
			pendMu.Lock()
			pendLevels[key] = byte(haToDali(v))
			pendMu.Unlock()
			select {
			case pendKick <- struct{}{}:
			default:
			}
			return
		}
		// затем ON/OFF: .../<key>/set
		if !strings.HasSuffix(rest, "/set") {
			return
		}
		key := strings.TrimSuffix(rest, "/set")
		bi, addr, ok := parseLampKey(key)
		if !ok {
			return
		}
		// ON/OFF: включаем на последней известной яркости (или 200)
		on := pl == "ON" || pl == "1" || pl == "on"
		go func() {
			if on {
				stMu.Lock()
				st := lamps[bi][addr]
				stMu.Unlock()
				lvl := byte(200)
				if st.Valid && st.Level > 0 {
					lvl = st.Level
				}
				execLampLevel(bi, addr, lvl)
			} else {
				execLampLevel(bi, addr, 0)
			}
		}()

	case strings.HasPrefix(t, base+"/group/"):
		rest := topicSuffix(t, base+"/group/")
		if !strings.HasSuffix(rest, "/set") && !strings.HasSuffix(rest, "/brightness/set") {
			return
		}
		isBright := strings.HasSuffix(rest, "/brightness/set")
		key := strings.TrimSuffix(rest, "/set")
		if isBright {
			key = strings.TrimSuffix(rest, "/brightness/set")
		}
		bi, g, ok := parseLampKey(key)
		if !ok || g > 15 {
			return
		}
		go func() {
			var err error
			if !isBright {
				on := pl == "ON" || pl == "1" || pl == "on"
				err = mb.gearOnOff(busID(bi), groupFlag|byte(g), on)
			} else {
				v, e := strconv.Atoi(pl)
				if e != nil {
					return
				}
				err = mb.gearLevel(busID(bi), groupFlag|byte(g), byte(haToDali(v)))
			}
			if err != nil {
				fmt.Printf("[MQTT] group %s: %v\n", key, err)
			}
		}()
	}
}

func execLampLevel(bi, addr int, level byte) {
	if err := mb.gearLevel(busID(bi), byte(addr), level); err != nil {
		fmt.Printf("[MQTT] lamp %s: %v\n", lampKey(bi, addr), err)
		return
	}
	stMu.Lock()
	lamps[bi][addr] = lampState{level, true}
	stMu.Unlock()
	mqttPublishLamp(bi, addr)
}

// воркер коалесит серии яркости (слайдер HA шлёт много значений подряд)
func mqttWorker() {
	for {
		<-pendKick
		for {
			pendMu.Lock()
			if len(pendLevels) == 0 {
				pendMu.Unlock()
				break
			}
			var key string
			var lv byte
			for k, v := range pendLevels {
				key, lv = k, v
				break
			}
			delete(pendLevels, key)
			pendMu.Unlock()

			bi, addr, ok := parseLampKey(key)
			if ok {
				execLampLevel(bi, addr, lv)
			}
		}
	}
}
