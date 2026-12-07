#include "core0.h"

#include <EEManager.h>
#include <EncButton.h>
#include <FastLED.h>
#include <GyverMAX7219.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <VolAnalyzer.h>

#include "soc/timer_group_reg.h"
#include "soc/timer_group_struct.h"
#include "tmr.h"

// data
MAX7219<5, 1, MTRX_CS, MTRX_DAT, MTRX_CLK> mtrx;
Tmr square_tmr;
Data data;
EEManager memory(data);
StationData stationData;
EEManager stationMemory(stationData);
Audio audio;
String streamname;
const char* reconnect = nullptr;
WebServer server(80);
DNSServer dnsServer;
const char* ap_ssid = "BendeRadio_Setup";
const IPAddress ap_ip(192, 168, 4, 1);
bool wifi_fallback = false;
String ip_str;
int8_t ip_scroll_x = 0;
Tmr ip_scroll_tmr(150);

const char HTML_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>BendeRadio Setup</title>
<style>*{box-sizing:border-box}body{font-family:sans-serif;background:#1a1a1a;color:#eee;padding:20px;max-width:420px;margin:0 auto}h1{color:#00ff88;margin-bottom:8px}.nav{display:inline-block;margin-bottom:14px;color:#00ff88;text-decoration:none}form{background:#333;padding:20px;border-radius:8px}label{display:block;margin-top:12px;margin-bottom:4px;font-size:14px}label:first-child{margin-top:0}input,select{width:100%;padding:10px;border:none;border-radius:4px;background:#444;color:#eee;font-size:15px}.ssid-row{display:flex;gap:8px;align-items:stretch}.ssid-row select{flex:1;min-width:0}button{width:100%;padding:12px;margin-top:16px;background:#00ff88;border:none;border-radius:4px;color:#000;font-weight:bold;font-size:15px;cursor:pointer}button:hover{background:#00cc6a}button:disabled{opacity:.6;cursor:default}button.sec{width:auto;margin-top:0;padding:0 12px;background:#555;color:#eee;font-weight:normal;white-space:nowrap}button.sec:hover{background:#666}#scanHint{display:block;margin-top:6px;color:#aaa;font-size:12px}#ssidManual{display:none;margin-top:8px}#status{margin-top:15px;padding:10px;background:#444;border-radius:4px;display:none}</style></head><body>
<h1>BendeRadio Setup</h1>
<a class="nav" href="/manage">Управление станциями →</a>
<form id="cfgForm">
<label for="ssid">WiFi сеть:</label>
<div class="ssid-row">
<select id="ssid" name="ssid"></select>
<button type="button" class="sec" id="scanBtn" onclick="scan()">↻ Обновить</button>
</div>
<input type="text" id="ssidManual" placeholder="Введите имя сети (SSID)">
<small id="scanHint">Поиск сетей...</small>
<label for="pass">Пароль WiFi:</label>
<input type="password" id="pass" name="pass" placeholder="пароль (пусто = открытая сеть)">
<button type="submit" id="saveBtn">Сохранить и перезагрузить</button>
</form>
<div id="status"></div>
<script>
const sel=document.getElementById('ssid'),manual=document.getElementById('ssidManual'),hint=document.getElementById('scanHint'),scanBtn=document.getElementById('scanBtn'),saveBtn=document.getElementById('saveBtn'),st=document.getElementById('status');
function syncManual(){manual.style.display=(sel.value==='__manual__'||sel.options.length===0)?'block':'none';}
sel.onchange=syncManual;
async function scan(){
  scanBtn.disabled=true;
  hint.textContent='Поиск сетей...';
  try{
    const r=await fetch('/scan');
    if(!r.ok)throw new Error('HTTP '+r.status);
    const nets=await r.json();
    sel.innerHTML='';
    nets.forEach(n=>{const o=document.createElement('option');o.value=n;o.textContent=n;sel.appendChild(o);});
    const mo=document.createElement('option');mo.value='__manual__';mo.textContent='Ввести вручную...';sel.appendChild(mo);
    if(nets.length===0){sel.value='__manual__';hint.textContent='Сети не найдены — введите имя сети вручную или нажмите «Обновить»';}
    else{hint.textContent='Найдено сетей: '+nets.length;}
  }catch(e){
    sel.innerHTML='<option value="__manual__">Ввести вручную...</option>';
    hint.textContent='Ошибка поиска сетей. Нажмите «Обновить» или введите вручную';
  }finally{
    syncManual();
    scanBtn.disabled=false;
  }
}
scan();
document.getElementById('cfgForm').onsubmit=async(e)=>{
  e.preventDefault();
  const ssid=(sel.value==='__manual__'?manual.value:sel.value).trim(),pass=document.getElementById('pass').value;
  if(!ssid){st.style.display='block';st.textContent='Ошибка: выберите или введите WiFi сеть';return;}
  saveBtn.disabled=true;
  st.style.display='block';
  st.textContent='Сохранение...';
  try{
    const res=await fetch('/save',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'ssid='+encodeURIComponent(ssid)+'&pass='+encodeURIComponent(pass)});
    const t=await res.text();
    st.textContent=t.includes('OK')?'Сохранено! Перезагрузка...':t;
  }catch(e){
    st.textContent='Ошибка отправки настроек';
  }finally{
    saveBtn.disabled=false;
  }
};
</script></body></html>)rawliteral";

const char HTML_STATIONS[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>BendeRadio - Станции</title>
<style>*{box-sizing:border-box}body{font-family:sans-serif;background:#1a1a1a;color:#eee;padding:15px;max-width:540px;margin:0 auto}h1{color:#00ff88;margin-bottom:8px}.nav{display:inline-block;margin-bottom:12px;color:#00ff88;text-decoration:none}form{background:#333;padding:15px;border-radius:8px;margin-top:15px;margin-bottom:15px}input,select,button{width:100%;padding:10px;margin:6px 0;border:none;border-radius:4px;background:#444;color:#eee}button{background:#00ff88;color:#000;font-weight:bold;cursor:pointer}button:hover{background:#00cc6a}button.danger{background:#ff4444;color:#fff}button.danger:hover{background:#cc3333}button.small{width:auto;padding:6px 10px;margin:2px}table{width:100%;border-collapse:collapse;margin-top:10px}td,th{border:1px solid #555;padding:6px;text-align:left}th{color:#00ff88}.row{background:#2a2a2a}.row.active{background:#1f3a2e}.acts{white-space:nowrap;width:1%}#status{margin-top:10px;padding:10px;background:#444;border-radius:4px;display:none}</style></head><body>
<h1>BendeRadio - Станции</h1>
<a class="nav" href="/wifi">← На WiFi настройку</a>
<table id="stationsTable"><thead><tr><th>#</th><th>URL станции</th><th>Действия</th></tr></thead><tbody id="stationsBody"></tbody></table>
<form id="addForm">
<label>Новая станция (URL):</label>
<input type="text" id="newUrl" placeholder="https://stream.url" required>
<button type="submit">Добавить станцию</button>
</form>
<div id="status"></div>
<script>
function showStatus(t){const s=document.getElementById('status');s.textContent=t;s.style.display='block';}
async function loadStations(){
  const r=await fetch('/stations');const d=await r.json();const t=document.getElementById('stationsBody');t.innerHTML='';
  d.stations.forEach((s,i)=>{
    const tr=document.createElement('tr');tr.className='row'+(i===d.current?' active':'');
    const tdIdx=document.createElement('td');tdIdx.textContent=i+1;
    const tdUrl=document.createElement('td');
    const inp=document.createElement('input');inp.type='text';inp.value=s;inp.style.cssText='width:100%;margin:0;background:#444;border:none;color:#eee;padding:6px';
    inp.onchange=()=>updateStation(i,inp.value);
    tdUrl.appendChild(inp);
    const tdAct=document.createElement('td');tdAct.className='acts';
    const bPlay=document.createElement('button');bPlay.className='small';bPlay.textContent='▶';bPlay.title='Включить';bPlay.onclick=()=>selectStation(i);
    const bUp=document.createElement('button');bUp.className='small';bUp.textContent='↑';bUp.onclick=()=>moveStation(i,-1);
    const bDn=document.createElement('button');bDn.className='small';bDn.textContent='↓';bDn.onclick=()=>moveStation(i,1);
    const bDel=document.createElement('button');bDel.className='small danger';bDel.textContent='✕';bDel.onclick=()=>deleteStation(i);
    tdAct.append(bPlay,bUp,bDn,bDel);
    tr.append(tdIdx,tdUrl,tdAct);
    t.appendChild(tr);
  });
}
async function selectStation(i){const r=await fetch('/stations/select',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'idx='+i});const t=await r.text();showStatus(t);if(t.includes('OK'))loadStations();}
async function addStation(e){e.preventDefault();const u=document.getElementById('newUrl').value;const r=await fetch('/stations/add',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'url='+encodeURIComponent(u)});const t=await r.text();showStatus(t);if(t.includes('OK')){document.getElementById('newUrl').value='';loadStations();}}
async function deleteStation(i){if(!confirm('Удалить станцию?'))return;const r=await fetch('/stations/delete',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'idx='+i});const t=await r.text();showStatus(t);if(t.includes('OK'))loadStations();}
async function moveStation(i,dir){const r=await fetch('/stations/move',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'idx='+i+'&dir='+dir});const t=await r.text();if(t.includes('OK'))loadStations();else showStatus(t);}
async function updateStation(i,url){const r=await fetch('/stations/update',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'idx='+i+'&url='+encodeURIComponent(url)});showStatus(await r.text());}
document.getElementById('addForm').onsubmit=addStation;
loadStations();
</script>
</body></html>)rawliteral";

// func
// ========================= MATRIX =========================
void upd_bright() {
    uint8_t m = data.bright_mouth, e = data.bright_eyes;
    uint8_t br[] = {m, m, m, e, e};
    mtrx.setBright(br);
}
void print_val(char c, uint8_t v) {
    mtrx.rect(0, 0, ANALYZ_WIDTH - 1, 7, GFX_CLEAR);
    mtrx.setCursor(8 * 0 + 2, 1);
    mtrx.print(c);
    mtrx.setCursor(8 * 1 + 2, 1);
    mtrx.print(v / 10);
    mtrx.setCursor(8 * 2 + 2, 1);
    mtrx.print(v % 10);
    mtrx.update();
}
// ========================= EYES =========================
void draw_eye(uint8_t i) {
    uint8_t x = ANALYZ_WIDTH + i * 8;
    mtrx.rect(1 + x, 1, 6 + x, 6, GFX_FILL);
    mtrx.lineV(0 + x, 2, 5);
    mtrx.lineV(7 + x, 2, 5);
    mtrx.lineH(0, 2 + x, 5 + x);
    mtrx.lineH(7, 2 + x, 5 + x);
}
void draw_eyeb(uint8_t i, int x, int y, int w = 2) {
    x += ANALYZ_WIDTH + i * 8;
    mtrx.rect(x, y, x + w - 1, y + w - 1, GFX_CLEAR);
}
void anim_search() {
    static int8_t pos = 4, dir = 1;
    static Tmr tmr(50);
    if (tmr) {
        pos += dir;
        if (pos >= 6) dir = -1;
        if (pos <= 0) dir = 1;
        mtrx.rect(ANALYZ_WIDTH, 2, ANALYZ_WIDTH + 16 - 1, 5, GFX_FILL);
        draw_eyeb(0, pos, 3);
        draw_eyeb(1, pos, 3);
        mtrx.update();
    }
}
void change_state() {
    mtrx.clear();
    if (data.state) {
        upd_bright();
        square_tmr.start(600);
        draw_eye(0);
        draw_eye(1);
        draw_eyeb(0, 2, 2, 4);
        draw_eyeb(1, 2, 2, 4);
    } else {
        mtrx.setBright((uint8_t)0);
        draw_eye(0);
        draw_eye(1);
        mtrx.rect(ANALYZ_WIDTH, 0, ANALYZ_WIDTH + 16 - 1, 3, GFX_CLEAR);
        draw_eyeb(0, 3, 5);
        draw_eyeb(1, 3, 5);
    }
    mtrx.update();
}

static String json_escape(const String& s) {
    String out;
    out.reserve(s.length());
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if ((uint8_t)c >= 0x20) {
            out += c;
        }
    }
    return out;
}

void start_web_server(bool ap_mode) {
    server.on("/", ap_mode ? handle_root : handle_stations_page);
    server.on("/wifi", handle_root);
    server.on("/scan", handle_scan);
    server.on("/save", HTTP_POST, save_config);
    server.on("/stations", handle_stations_get);
    server.on("/stations/add", HTTP_POST, handle_station_add);
    server.on("/stations/delete", HTTP_POST, handle_station_delete);
    server.on("/stations/move", HTTP_POST, handle_station_move);
    server.on("/stations/update", HTTP_POST, handle_station_update);
    server.on("/stations/select", HTTP_POST, handle_station_select);
    server.on("/manage", handle_stations_page);
    if (ap_mode) {
        server.onNotFound(handle_root);
    } else {
        server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
    }
    server.begin();
}

void start_ap_mode() {
    // Останавливаем фоновые попытки STA-подключения, иначе WiFi.scanNetworks() вернёт ошибку состояния
    WiFi.setAutoReconnect(false);
    WiFi.mode(WIFI_AP_STA);
    WiFi.disconnect(false);
    delay(100);
    WiFi.softAPConfig(ap_ip, ap_ip, IPAddress(255, 255, 255, 0));
    WiFi.softAP(ap_ssid, nullptr);
    ip_str = WiFi.softAPIP().toString();
    ip_scroll_x = ANALYZ_WIDTH;  // начинаем с правого края области рта
    ip_scroll_tmr.start(150);
    dnsServer.start(53, "*", ap_ip);
    start_web_server(true);
}

void handle_root() {
    server.send_P(200, "text/html; charset=utf-8", HTML_PAGE);
}

void handle_scan() {
    if (wifi_fallback) {
        WiFi.setAutoReconnect(false);
        WiFi.disconnect(false);
    }
    WiFi.scanDelete();
    int n = WiFi.scanNetworks(false, false);
    if (n < 0) {
        delay(200);
        if (wifi_fallback) WiFi.disconnect(false);
        WiFi.scanDelete();
        n = WiFi.scanNetworks(false, false);
    }
    if (n < 0) {
        server.send(503, "application/json; charset=utf-8", "{\"error\":\"scan_failed\"}");
        return;
    }

    String json = "[";
    int added = 0;
    for (int i = 0; i < n; i++) {
        String ssid = WiFi.SSID(i);
        if (ssid.length() == 0) continue;
        bool dup = false;
        for (int j = 0; j < i; j++) {
            if (WiFi.SSID(j) == ssid) {
                dup = true;
                break;
            }
        }
        if (dup) continue;
        if (added++) json += ",";
        json += "\"" + json_escape(ssid) + "\"";
    }
    json += "]";
    WiFi.scanDelete();
    server.send(200, "application/json; charset=utf-8", json);
}

void save_config() {
    // читаем POST параметры
    String ssid = server.arg("ssid");
    String pass = server.arg("pass");

    if (ssid.length() == 0) {
        server.send(400, "text/plain; charset=utf-8", "Ошибка: не выбрана WiFi сеть");
        return;
    }

    // копируем в Data
    strncpy(data.wifi_ssid, ssid.c_str(), sizeof(data.wifi_ssid) - 1);
    data.wifi_ssid[sizeof(data.wifi_ssid) - 1] = '\0';
    strncpy(data.wifi_pass, pass.c_str(), sizeof(data.wifi_pass) - 1);
    data.wifi_pass[sizeof(data.wifi_pass) - 1] = '\0';
    data.wifi_configured = 1;

    // сохраняем в EEPROM
    memory.updateNow();

    // отвечаем и перезагружаемся
    server.send(200, "text/plain; charset=utf-8", "OK: настройки сохранены, перезагрузка...");
    delay(1000);
    ESP.restart();
}

void handle_stations_get() {
    String json = "{\"current\":";
    json += String(stationData.current);
    json += ",\"stations\":[";
    for (uint8_t i = 0; i < stationData.count; i++) {
        if (i) json += ",";
        json += "\"" + json_escape(String(stationData.urls[i])) + "\"";
    }
    json += "]}";
    server.send(200, "application/json; charset=utf-8", json);
}

void handle_station_add() {
    String url = server.arg("url");
    if (url.length() == 0 || stationData.count >= MAX_STATIONS) {
        server.send(400, "text/plain; charset=utf-8", "Ошибка: нет места или пустой URL");
        return;
    }
    strncpy(stationData.urls[stationData.count], url.c_str(), MAX_URL_LEN - 1);
    stationData.urls[stationData.count][MAX_URL_LEN - 1] = '\0';
    stationData.count++;
    stationData.initialized = 1;
    stationMemory.updateNow();
    server.send(200, "text/plain; charset=utf-8", "OK: станция добавлена");
}

void handle_station_delete() {
    String idxStr = server.arg("idx");
    int idx = idxStr.toInt();
    if (idx < 0 || idx >= stationData.count) {
        server.send(400, "text/plain; charset=utf-8", "Ошибка индекса");
        return;
    }
    for (uint8_t i = idx; i < stationData.count - 1; i++) {
        strncpy(stationData.urls[i], stationData.urls[i + 1], MAX_URL_LEN - 1);
        stationData.urls[i][MAX_URL_LEN - 1] = '\0';
    }
    stationData.count--;
    if (idx < stationData.current) stationData.current--;
    if (stationData.current >= stationData.count) stationData.current = stationData.count > 0 ? stationData.count - 1 : 0;
    stationMemory.updateNow();
    server.send(200, "text/plain; charset=utf-8", "OK: станция удалена");
}

void handle_station_move() {
    String idxStr = server.arg("idx");
    String dirStr = server.arg("dir");
    int idx = idxStr.toInt();
    int dir = dirStr.toInt();
    if (idx < 0 || idx >= stationData.count) {
        server.send(400, "text/plain; charset=utf-8", "Ошибка индекса");
        return;
    }
    int newIdx = idx + dir;
    if (newIdx < 0 || newIdx >= stationData.count) {
        server.send(400, "text/plain; charset=utf-8", "Нельзя переместить");
        return;
    }
    char temp[MAX_URL_LEN];
    strncpy(temp, stationData.urls[idx], MAX_URL_LEN - 1);
    temp[MAX_URL_LEN - 1] = '\0';
    strncpy(stationData.urls[idx], stationData.urls[newIdx], MAX_URL_LEN - 1);
    stationData.urls[idx][MAX_URL_LEN - 1] = '\0';
    strncpy(stationData.urls[newIdx], temp, MAX_URL_LEN - 1);
    stationData.urls[newIdx][MAX_URL_LEN - 1] = '\0';
    if (stationData.current == idx) stationData.current = newIdx;
    else if (stationData.current == newIdx) stationData.current = idx;
    stationMemory.updateNow();
    server.send(200, "text/plain; charset=utf-8", "OK: перемещено");
}

void handle_station_update() {
    String idxStr = server.arg("idx");
    String url = server.arg("url");
    int idx = idxStr.toInt();
    if (idx < 0 || idx >= stationData.count || url.length() == 0) {
        server.send(400, "text/plain; charset=utf-8", "Ошибка");
        return;
    }
    strncpy(stationData.urls[idx], url.c_str(), MAX_URL_LEN - 1);
    stationData.urls[idx][MAX_URL_LEN - 1] = '\0';
    stationMemory.updateNow();
    if (!wifi_fallback && idx == stationData.current) {
        reconnect = stationData.urls[stationData.current];
        if (audio.isRunning()) audio.pauseResume();
    }
    server.send(200, "text/plain; charset=utf-8", "OK: обновлено");
}

void handle_station_select() {
    String idxStr = server.arg("idx");
    int idx = idxStr.toInt();
    if (idx < 0 || idx >= stationData.count) {
        server.send(400, "text/plain; charset=utf-8", "Ошибка индекса");
        return;
    }
    stationData.current = idx;
    stationMemory.updateNow();
    if (!wifi_fallback) {
        reconnect = stationData.urls[stationData.current];
        if (audio.isRunning()) audio.pauseResume();
    }
    server.send(200, "text/plain; charset=utf-8", "OK: станция выбрана");
}

void handle_stations_page() {
    server.send_P(200, "text/html; charset=utf-8", HTML_STATIONS);
}

// ========================= ANALYZ =========================
void analyz0(uint8_t vol) {
    static uint16_t offs;
    offs += 20 * vol / 100;
    for (uint8_t i = 0; i < ANALYZ_WIDTH; i++) {
        int16_t val = inoise8(i * 50, offs);
        val -= 128;
        val = val * vol / 100;
        val += 128;
        val = map(val, 45, 255 - 45, 0, 7);
        mtrx.dot(i, val);
    }
}
void analyz1(uint8_t vol) {
    static uint8_t prevs[ANALYZ_WIDTH];
    for (uint8_t i = 0; i < ANALYZ_WIDTH - 1; i++) prevs[i] = prevs[i + 1];
    prevs[ANALYZ_WIDTH - 1] = 9 * vol / (100 + 1);
    for (uint8_t i = 0; i < ANALYZ_WIDTH; i++) {
        uint8_t mask = ((1 << prevs[i]) - 1) << ((8 - prevs[i]) >> 1);
        // 0-00000000-4
        // 1-00001000-3
        // 2-00011000-3
        // 3-00011100-2
        // 4-00111100-2
        // 5-00111110-1
        // 6-01111110-1
        // 7-01111111-0
        // 8-11111111-0
        for (uint8_t n = 0; n < 8; n++) {
            if (mask & 1) mtrx.dot(i, n);
            mask >>= 1;
        }
    }
}

// ========================= SYSTEM =========================
void audio_showstreamtitle(const char* info) {
}

void core0(void* p) {
    // ========================= SETUP =========================
    EncButton eb(ENC_S1, ENC_S2, ENC_BTN);
    VolAnalyzer sound(ANALYZ_PIN);
    sound.setAmpliDt(300);

    Tmr eye_tmr(150);
    Tmr matrix_tmr(1000);
    Tmr angry_tmr(800);
    square_tmr.timerMode(1);
    matrix_tmr.timerMode(1);
    angry_tmr.timerMode(1);
    bool pulse = 0;

    EEPROM.begin(memory.blockSize() + stationMemory.blockSize());
    memory.begin(0, 'b');
    sound.setTrsh(data.trsh);
    sound.setPulseMin(40);
    sound.setPulseMax(80);

    // Инициализация списка станций из EEPROM
    uint8_t st_code = stationMemory.begin(memory.nextAddr(), 's');
    if (st_code == 2) Serial.println("STATION EEPROM: not enough space!");
    if (!stationData.initialized) {
        // Первый запуск — заполняем дефолтными станциями
        const char* default_stations[] = {
            "https://uk3.internet-radio.com/proxy/majesticjukebox?mp=/live",
            "http://prmstrm.1.fm:8000/electronica",
            "http://prmstrm.1.fm:8000/x",
            "http://stream81.metacast.eu/radio1rock128",
        };
        for (int i = 0; i < 4; i++) {
            strncpy(stationData.urls[i], default_stations[i], MAX_URL_LEN - 1);
            stationData.urls[i][MAX_URL_LEN - 1] = '\0';
        }
        stationData.count = 4;
        stationData.current = 0;
        stationData.initialized = 1;
        stationMemory.updateNow();
    }

    btStop();  // отключаем Bluetooth Classic, не используется в прошивке

    // Проверка кнопки энкодера при старте — вход в fallback AP
    pinMode(ENC_BTN, INPUT_PULLUP);
    if (digitalRead(ENC_BTN) == LOW) {
        wifi_fallback = true;
    }

    mtrx.begin();
    upd_bright();
    mtrx.clear();
    mtrx.update();
    mtrx.setTextBound(0, ANALYZ_WIDTH - 1);

    // Определяем учётные данные WiFi
    const char* use_ssid = AP_SSID;
    const char* use_pass = AP_PASS;
    if (data.wifi_configured && data.wifi_ssid[0] != '\0') {
        use_ssid = data.wifi_ssid;
        use_pass = data.wifi_pass;
    }

    if (wifi_fallback) {
        // Кнопка зажата при старте — сразу в fallback AP
        start_ap_mode();
        change_state();
    } else {
        WiFi.mode(WIFI_STA);
        WiFi.begin(use_ssid, use_pass);

        // Неблокирующее ожидание подключения (таймаут 15 сек)
        unsigned long wifi_start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - wifi_start < 15000) {
            anim_search();
            delay(100);
        }

        if (WiFi.status() == WL_CONNECTED) {
            Serial.println();
            Serial.println(WiFi.localIP());
            if (MDNS.begin("benderadio")) {
                MDNS.addService("http", "tcp", 80);
                Serial.println("mDNS: http://benderadio.local");
            }
            start_web_server(false);
            change_state();
        } else {
            wifi_fallback = true;
            start_ap_mode();
            change_state(); // показываем состояние "выключен/без сети"
        }
    }

    audio.setBufsize(RADIO_BUFFER, -1);
    audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
    audio.setVolume(data.state ? data.vol : 0);
    stationData.current = constrain(stationData.current, 0, stationData.count > 0 ? stationData.count - 1 : 0);
    reconnect = stationData.count > 0 ? stationData.urls[stationData.current] : nullptr;

    // ========================= LOOP =========================
    for (;;) {
        square_tmr.tick();
        matrix_tmr.tick();
        angry_tmr.tick();
        memory.tick();
        stationMemory.tick();

        server.handleClient();

        if (wifi_fallback) {
            dnsServer.processNextRequest();

            // Бегущая строка с IP на области рта
            if (ip_scroll_tmr) {
                mtrx.rect(0, 0, ANALYZ_WIDTH - 1, 7, GFX_CLEAR);
                mtrx.setCursor(ip_scroll_x, 1);
                mtrx.print(ip_str);
                mtrx.update();

                ip_scroll_x--;
                int16_t text_width = ip_str.length() * 6;  // шрифт 5x8 + 1 пробел = 6 px/char
                if (ip_scroll_x < -text_width) {
                    ip_scroll_x = ANALYZ_WIDTH;
                }
            }
        }

        if (data.state && !square_tmr.state()) {
            if (eye_tmr) {
                draw_eye(0);
                draw_eye(1);
                if (angry_tmr.state()) {
                    draw_eyeb(0, 3, 3);
                    draw_eyeb(1, 3, 3);
                    mtrx.lineH(0, ANALYZ_WIDTH, ANALYZ_WIDTH + 16 - 1, GFX_CLEAR);
                    mtrx.lineH(1, ANALYZ_WIDTH + 5, ANALYZ_WIDTH + 5 + 6 - 1, GFX_CLEAR);
                    mtrx.lineH(2, ANALYZ_WIDTH + 6, ANALYZ_WIDTH + 6 + 4 - 1, GFX_CLEAR);
                    mtrx.lineH(3, ANALYZ_WIDTH + 7, ANALYZ_WIDTH + 7 + 2 - 1, GFX_CLEAR);
                } else {
                    if (eb.pressing()) {
                        draw_eyeb(0, 4, 3, 3);
                        draw_eyeb(1, 1, 3, 3);
                    } else {
                        static uint16_t pos;
                        pos += 15;
                        uint8_t x = inoise8(pos);
                        uint8_t y = inoise8(pos + UINT16_MAX / 4);
                        x = constrain(x, 40, 255 - 40);
                        y = constrain(y, 40, 255 - 40);
                        x = map(x, 40, 255 - 40, 2, 5);
                        y = map(y, 40, 255 - 40, 2, 5);
                        if (pulse) {
                            pulse = 0;
                            int8_t sx = random(-1, 1);
                            int8_t sy = random(-1, 1);
                            draw_eyeb(0, x + sx, y + sy, 3);
                            draw_eyeb(1, x + sx, y + sy, 3);
                        } else {
                            draw_eyeb(0, x, y);
                            draw_eyeb(1, x, y);
                        }
                    }
                }
                mtrx.update();
            }
        }

        if (sound.tick() && data.state && !matrix_tmr.state() && !wifi_fallback) {
            if (sound.pulse()) pulse = 1;
            // Serial.print(sound.getVol());  // громкость 0-100
            // Serial.print(',');
            // Serial.print(sound.getRaw());  // сырая величина
            // Serial.print(',');
            // Serial.print(sound.getTrsh());
            // Serial.print(',');
            // Serial.println(sound.getMax());  // амплитудная огибающая

            mtrx.rect(0, 0, ANALYZ_WIDTH - 1, 7, GFX_CLEAR);
            switch (data.mode) {
                case 0:
                    analyz0(sound.getVol());
                    break;
                case 1:
                    analyz1(sound.getVol());
                    break;
            }
            mtrx.update();
        }

        if (eb.tick()) {
            static bool station_changed = 0;

            if (eb.turn()) {
                if (eb.pressing()) {
                    switch (eb.getClicks()) {
                        case 0:
                            stationData.current += eb.dir();
                            stationData.current = constrain(stationData.current, 0, stationData.count > 0 ? stationData.count - 1 : 0);
                            print_val('s', stationData.current);
                            matrix_tmr.start();
                            station_changed = 1;
                            break;
                        case 1:
                            data.bright_mouth += eb.dir();
                            data.bright_mouth = constrain(data.bright_mouth, 0, 16);
                            upd_bright();
                            break;
                        case 2:
                            data.bright_eyes += eb.dir();
                            data.bright_eyes = constrain(data.bright_eyes, 0, 16);
                            upd_bright();
                            break;
                    }
                } else {
                    if (data.state) {
                        angry_tmr.start();
                        data.vol += eb.dir();
                        data.vol = constrain(data.vol, 0, 21);
                        audio.setVolume(data.vol);
                        print_val('v', data.vol);
                        matrix_tmr.start();
                    }
                }
            }

            if (eb.hasClicks()) {
                switch (eb.getClicks()) {
                    case 1:
                        data.state = !data.state;
                        audio.setVolume(data.state ? data.vol : 0);
                        change_state();
                        break;
                    case 2:
                        if (++data.mode >= 2) data.mode = 0;
                        break;
                    case 3:
                        data.trsh = sound.getMax() * 2 / 3;
                        sound.setTrsh(data.trsh);
                        break;
                }
            }

            if (eb.release()) {
                if (station_changed) {
                    station_changed = 0;
                    reconnect = stationData.count > 0 ? stationData.urls[stationData.current] : nullptr;
                    if (audio.isRunning()) audio.pauseResume();
                }
            }
            memory.update();
            stationMemory.update();
        }

        // vTaskDelay(1);
        TIMERG0.wdt_wprotect = TIMG_WDT_WKEY_VALUE;  // write enable
        TIMERG0.wdt_feed = 1;                        // feed dog
        TIMERG0.wdt_wprotect = 0;                    // write protect
    }
}