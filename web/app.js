const BL_JSON_HDR = {'Content-Type': 'application/json', 'X-BrewLink-Req': '1'};
const BL_REQ_HDR = {'X-BrewLink-Req': '1'};
const GAUGE_CIRC = 301.59;

let gActiveTab = 'tab-overview';
let gBleConnectedCount = 0;
let gBlePeersCache = [];
let gG30Connected = false;
let gG30AutoMode = false;
let gG30InterCode = 0;
let gG30LastData = null;
let gParsedRecipe = null;
let gPairWindowOpen = false;
const gTempHistory = [];
const MAX_TEMP_SAMPLES = 60;

function isSafeGitHubUrl(u) {
  if (typeof u !== 'string') return false;
  return u.startsWith('https://github.com/JakeMannen/BrewLink/') ||
    u.startsWith('https://objects.githubusercontent.com/') ||
    u.startsWith('https://release-assets.githubusercontent.com/') ||
    u.startsWith('https://github-releases.githubusercontent.com/');
}

function setRadialGauge(id, pct) {
  const el = document.getElementById(id);
  if (!el) return;
  const clamped = Math.max(0, Math.min(100, Number(pct) || 0));
  el.setAttribute('stroke-dashoffset', (GAUGE_CIRC * (1 - clamped / 100)).toFixed(2));
}

function initSegMeter(id, count) {
  const el = document.getElementById(id);
  if (!el || el.children.length === count) return;
  el.textContent = '';
  for (let i = 0; i < count; i++) {
    const d = document.createElement('div');
    d.className = 'seg-bar';
    el.appendChild(d);
  }
}

function setSegMeter(id, pct, count) {
  const el = document.getElementById(id);
  if (!el) return;
  if (el.children.length !== count) initSegMeter(id, count);
  const active = Math.round((Math.max(0, Math.min(100, Number(pct) || 0)) / 100) * count);
  for (let i = 0; i < count; i++) {
    el.children[i].className = i < active ? (i >= count - 2 ? 'seg-bar hi' : 'seg-bar on') : 'seg-bar';
  }
}

function formatUptime(sec) {
  const s = Math.max(0, parseInt(sec, 10) || 0);
  const d = Math.floor(s / 86400);
  const h = Math.floor((s % 86400) / 3600);
  const m = Math.floor((s % 3600) / 60);
  if (d > 0) return d + 'd ' + h + 'h';
  if (h > 0) return h + 'h ' + m + 'm';
  return m + 'm ' + (s % 60) + 's';
}

function pushTempSample(tempC) {
  if (typeof tempC !== 'number' || isNaN(tempC)) return;
  gTempHistory.push(tempC);
  if (gTempHistory.length > MAX_TEMP_SAMPLES) gTempHistory.shift();
  renderSparkline('g30-spark-line', 'g30-spark-dot', 'g30-spark-range');
  renderSparkline('ov-g30-spark-line', 'ov-g30-spark-dot', null);
}

function renderSparkline(lineId, dotId, rangeId) {
  const line = document.getElementById(lineId);
  const dot = document.getElementById(dotId);
  if (!line || gTempHistory.length < 2) return;
  const w = 220, h = 44, pad = 4;
  let min = gTempHistory[0], max = gTempHistory[0];
  for (let i = 1; i < gTempHistory.length; i++) {
    if (gTempHistory[i] < min) min = gTempHistory[i];
    if (gTempHistory[i] > max) max = gTempHistory[i];
  }
  const span = Math.max(1.0, max - min);
  const pts = [];
  let lx = 0, ly = h / 2;
  for (let i = 0; i < gTempHistory.length; i++) {
    const x = pad + (i / (gTempHistory.length - 1)) * (w - pad * 2);
    const y = h - pad - ((gTempHistory[i] - min) / span) * (h - pad * 2);
    pts.push(x.toFixed(1) + ',' + y.toFixed(1));
    lx = x;
    ly = y;
  }
  line.setAttribute('points', pts.join(' '));
  if (dot) {
    dot.setAttribute('cx', lx.toFixed(1));
    dot.setAttribute('cy', ly.toFixed(1));
  }
  if (rangeId) {
    const rEl = document.getElementById(rangeId);
    if (rEl) rEl.textContent = min.toFixed(1) + ' - ' + max.toFixed(1) + ' °C';
  }
}

/* Extensible per-equipment overview card registry */
const EQUIPMENT_RENDERERS = {
  g30: function(data) {
    const card = document.createElement('div');
    card.className = 'eq-tile';
    const connected = !!(data && data.connected);
    const st = (data && data.state) || {};
    const curT = typeof st.current_temp_c === 'number' ? st.current_temp_c : null;
    const tgtT = typeof st.target_temp_c === 'number' ? st.target_temp_c : null;
    const boilT = typeof st.boil_temp_c === 'number' ? st.boil_temp_c : 100.0;
    const pct = curT !== null ? Math.min(100, Math.max(0, (curT / Math.max(1, boilT)) * 100)) : 0;
    const offset = (GAUGE_CIRC * (1 - pct / 100)).toFixed(2);
    const stage = (st.stage && st.stage.step_name) ? st.stage.step_name : (connected ? 'Idle' : 'Offline');

    card.innerHTML =
      '<div class="eq-row">' +
        '<strong class="mono" style="font-size:0.82rem;letter-spacing:0.06em;">GRAINFATHER G30</strong>' +
        '<span class="tag ' + (connected ? 'tag-green' : 'tag-muted') + '">' + (connected ? stage : 'OFFLINE') + '</span>' +
      '</div>' +
      '<div style="display:flex;align-items:center;gap:14px;">' +
        '<div class="gauge-wrap sm" style="margin:0;flex-shrink:0;">' +
          '<svg class="gauge-svg" viewBox="0 0 120 120">' +
            '<circle class="gauge-bg" cx="60" cy="60" r="48"></circle>' +
            '<circle class="gauge-fg" cx="60" cy="60" r="48" stroke-dasharray="301.59" stroke-dashoffset="' + offset + '"></circle>' +
          '</svg>' +
          '<div class="gauge-center">' +
            '<div class="gauge-num">' + (curT !== null ? curT.toFixed(1) : '--.-') + '</div>' +
            '<div class="gauge-lbl">°C KETTLE</div>' +
          '</div>' +
        '</div>' +
        '<div style="flex:1;min-width:0;display:flex;flex-direction:column;gap:6px;">' +
          '<div class="ov-item"><span style="color:var(--muted);">Target</span><strong style="color:var(--accent-bright);">' + (tgtT !== null ? tgtT.toFixed(1) + ' °C' : '--.-') + '</strong></div>' +
          '<div class="ov-item"><span style="color:var(--muted);">Heat</span><strong>' + (st.heat_active ? (st.heat_power_pct + '% ON') : 'OFF') + '</strong></div>' +
          '<div class="ov-item"><span style="color:var(--muted);">Pump</span><strong>' + (st.pump_active ? 'RUN' : 'OFF') + '</strong></div>' +
        '</div>' +
      '</div>' +
      '<div class="spark-wrap" style="margin-top:2px;">' +
        '<svg class="spark-svg" viewBox="0 0 220 44" preserveAspectRatio="none">' +
          '<polyline id="ov-g30-spark-line" fill="none" stroke="#38bdf8" stroke-width="2" stroke-linejoin="round" stroke-linecap="round" points=""></polyline>' +
          '<circle id="ov-g30-spark-dot" cx="-10" cy="-10" r="3" fill="#38bdf8"></circle>' +
        '</svg>' +
      '</div>' +
      '<div class="eq-row">' +
        '<span class="mono" style="font-size:0.72rem;color:var(--muted);">' + (connected ? (data.mac || 'Connected') : 'Pair via Bluetooth tab') + '</span>' +
        '<button class="btn btn-sm" onclick="switchTabDirect(\'tab-g30\')">Open G30</button>' +
      '</div>';
    return card;
  }
};

function renderOverviewEquipment() {
  const grid = document.getElementById('ov-equipment-grid');
  if (!grid) return;
  grid.textContent = '';
  grid.appendChild(EQUIPMENT_RENDERERS.g30(gG30LastData));

  const slotCard = document.createElement('div');
  slotCard.className = 'eq-tile';
  slotCard.style.justifyContent = 'space-between';
  const remSlots = Math.max(0, 3 - gBleConnectedCount);
  slotCard.innerHTML =
    '<div class="eq-row">' +
      '<strong class="mono" style="font-size:0.82rem;letter-spacing:0.06em;">EXPANSION SLOTS</strong>' +
      '<span class="tag tag-blue">' + remSlots + ' AVAILABLE</span>' +
    '</div>' +
    '<div style="font-size:0.82rem;color:var(--muted);line-height:1.6;">' +
      'BrewLink supports up to <strong>3 simultaneous BLE peripherals</strong> (Boilers, Fermenters, Chillers), each backed by its own per-equipment schema.' +
    '</div>' +
    '<div class="ov-item"><span style="color:var(--muted);">Active Links</span><strong style="color:var(--accent-bright);">' + gBleConnectedCount + ' / 3</strong></div>' +
    '<div class="eq-row">' +
      '<span class="mono" style="font-size:0.72rem;color:var(--muted);">NimBLE Multi-Central</span>' +
      '<button class="btn btn-sm btn-secondary" onclick="switchTabDirect(\'tab-ble\')">Add Device</button>' +
    '</div>';
  grid.appendChild(slotCard);
  renderSparkline('ov-g30-spark-line', 'ov-g30-spark-dot', null);
}

function switchTab(tabId, el) {
  gActiveTab = tabId;
  document.querySelectorAll('.tab-btn').forEach(b => b.classList.remove('active'));
  document.querySelectorAll('.panel').forEach(p => p.classList.remove('active'));
  const btn = el || document.querySelector('[data-tab="' + tabId + '"]');
  if (btn) btn.classList.add('active');
  const p = document.getElementById(tabId);
  if (p) p.classList.add('active');
  triggerTabRefresh(tabId);
}

function switchTabDirect(tabId) {
  switchTab(tabId, document.querySelector('[data-tab="' + tabId + '"]'));
}

function showAlert(id, type, msg) {
  const el = document.getElementById(id);
  if (!el) return;
  el.className = 'alert alert-' + type;
  el.textContent = msg;
  el.style.display = 'block';
  setTimeout(() => { el.style.display = 'none'; }, 6000);
}

async function fetchStatus() {
  try {
    const res = await fetch('/api/status');
    const d = await res.json();
    const wDot = document.getElementById('badge-wifi-dot');
    const wText = document.getElementById('badge-wifi-text');
    const ovNetBadge = document.getElementById('ov-net-badge');
    if (d.wifi.connected) {
      wDot.className = 'dot green';
      wText.textContent = d.wifi.ssid + ' (' + d.wifi.ip + ')';
      const staEl = document.getElementById('sta-status-text');
      staEl.textContent = '';
      const sp = document.createElement('span');
      sp.style.color = 'var(--success)';
      sp.textContent = 'Connected';
      staEl.appendChild(sp);
      staEl.appendChild(document.createTextNode(' (' + d.wifi.ssid + ')'));
      document.getElementById('sta-ip-text').textContent = d.wifi.ip;
      document.getElementById('ov-wifi-ssid').textContent = d.wifi.ssid;
      document.getElementById('ov-wifi-ip').textContent = d.wifi.ip;
      if (ovNetBadge) { ovNetBadge.className = 'tag tag-green'; ovNetBadge.textContent = 'ONLINE'; }
    } else if (d.wifi.ap_active) {
      wDot.className = 'dot blue';
      wText.textContent = 'AP: ' + d.wifi.ap_ssid;
      const staEl = document.getElementById('sta-status-text');
      staEl.textContent = '';
      const sp = document.createElement('span');
      sp.style.color = 'var(--accent-bright)';
      sp.textContent = 'SoftAP Broadcasting';
      staEl.appendChild(sp);
      staEl.appendChild(document.createTextNode(' (No STA)'));
      document.getElementById('sta-ip-text').textContent = 'Not Connected';
      document.getElementById('ov-wifi-ssid').textContent = 'SoftAP Only';
      document.getElementById('ov-wifi-ip').textContent = '192.168.4.1';
      if (ovNetBadge) { ovNetBadge.className = 'tag tag-blue'; ovNetBadge.textContent = 'SOFTAP'; }
    } else {
      wDot.className = 'dot red';
      wText.textContent = 'Wi-Fi Offline';
      if (ovNetBadge) { ovNetBadge.className = 'tag tag-danger'; ovNetBadge.textContent = 'OFFLINE'; }
    }
    document.getElementById('ap-ssid-text').textContent = d.wifi.ap_ssid;
    document.getElementById('ov-ap-ssid').textContent = d.wifi.ap_ssid;

    const mDot = document.getElementById('badge-mqtt-dot');
    const mText = document.getElementById('badge-mqtt-text');
    const ovMqtt = document.getElementById('ov-mqtt-state');
    if (d.mqtt.connected) {
      mDot.className = 'dot green';
      mText.textContent = 'MQTT: Online';
      if (ovMqtt) { ovMqtt.textContent = 'Connected'; ovMqtt.style.color = 'var(--success)'; }
    } else {
      mDot.className = 'dot red';
      mText.textContent = 'MQTT: Offline';
      if (ovMqtt) { ovMqtt.textContent = 'Offline'; ovMqtt.style.color = 'var(--muted)'; }
    }

    gBleConnectedCount = d.ble.connected_count || 0;
    document.getElementById('badge-ble-text').textContent = 'BLE: ' + gBleConnectedCount + ' / 3';
    document.getElementById('ble-conn-badge').textContent = gBleConnectedCount + ' / 3 Active';
    document.getElementById('ov-ble-badge').textContent = gBleConnectedCount + ' / 3';
    document.getElementById('ov-ble-count').textContent = gBleConnectedCount + '/3';
    setRadialGauge('ov-ble-ring', (gBleConnectedCount / 3) * 100);

    const heapKb = Math.round(d.system.free_heap / 1024);
    const minHeapKb = Math.round(d.system.min_free_heap / 1024);
    document.getElementById('sys-heap').textContent = heapKb;
    document.getElementById('sys-min-heap').textContent = minHeapKb;
    document.getElementById('sys-uptime').textContent = d.system.uptime_s;
    document.getElementById('ov-heap-kb').textContent = heapKb;
    document.getElementById('ov-min-heap-kb').textContent = minHeapKb + ' KB';
    document.getElementById('ov-uptime').textContent = formatUptime(d.system.uptime_s);
    setSegMeter('ov-heap-meter', Math.min(100, (heapKb / 200) * 100), 12);

    if (d.system.firmware_version) {
      document.getElementById('header-version-tag').textContent = 'v' + d.system.firmware_version;
      document.getElementById('ota-cur-ver').textContent = 'v' + d.system.firmware_version;
      document.getElementById('ov-fw-ver').textContent = 'v' + d.system.firmware_version;
    }
    if (d.system.running_partition) {
      document.getElementById('ota-cur-part').textContent = d.system.running_partition;
      document.getElementById('ov-fw-part').textContent = d.system.running_partition;
    }
    if (d.led) {
      updateLedOverview(d.led);
    }
  } catch (e) { console.error(e); }
}

async function scanWiFi() {
  const btn = document.getElementById('btn-scan-wifi');
  btn.disabled = true;
  btn.textContent = 'Scanning...';
  try {
    const res = await fetch('/api/wifi/scan');
    const list = await res.json();
    const tbody = document.getElementById('wifi-scan-tbody');
    tbody.innerHTML = '';
    if (!list || list.length === 0) {
      tbody.innerHTML = '<tr><td colspan="4" class="empty-state">No networks found.</td></tr>';
      return;
    }
    const seen = new Set();
    list.forEach(ap => {
      if (!ap.ssid || seen.has(ap.ssid)) return;
      seen.add(ap.ssid);
      const tr = document.createElement('tr');
      const tdName = document.createElement('td');
      const strong = document.createElement('strong');
      strong.textContent = ap.ssid;
      tdName.appendChild(strong);
      const tdRssi = document.createElement('td');
      tdRssi.className = 'mono';
      tdRssi.textContent = ap.rssi + ' dBm';
      const tdAuth = document.createElement('td');
      tdAuth.textContent = (ap.auth > 0 ? 'WPA/WPA2' : 'Open');
      const tdBtn = document.createElement('td');
      const btnSel = document.createElement('button');
      btnSel.className = 'btn btn-sm btn-secondary';
      btnSel.textContent = 'Select';
      btnSel.onclick = () => selectWiFi(ap.ssid);
      tdBtn.appendChild(btnSel);
      tr.append(tdName, tdRssi, tdAuth, tdBtn);
      tbody.appendChild(tr);
    });
  } catch (e) { showAlert('alert-wifi', 'danger', 'Failed to scan Wi-Fi: ' + e); }
  finally { btn.disabled = false; btn.textContent = 'Scan Networks'; }
}

function selectWiFi(ssid) {
  document.getElementById('wifi-ssid').value = ssid;
  document.getElementById('wifi-pass').focus();
}

async function connectWiFi() {
  const ssid = document.getElementById('wifi-ssid').value.trim();
  const pass = document.getElementById('wifi-pass').value;
  if (!ssid) { showAlert('alert-wifi', 'danger', 'Please enter an SSID'); return; }
  showAlert('alert-wifi', 'info', 'Connecting to ' + ssid + '... Please wait.');
  try {
    const res = await fetch('/api/wifi/connect', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({ssid: ssid, password: pass})});
    await res.json();
    showAlert('alert-wifi', 'success', 'Credentials saved! Gateway connecting to ' + ssid + '...');
    setTimeout(fetchStatus, 3000);
  } catch (e) { showAlert('alert-wifi', 'danger', 'Connection error: ' + e); }
}

async function fetchMQTTConfig() {
  try {
    const res = await fetch('/api/mqtt');
    const data = await res.json();
    if (data.broker_uri) document.getElementById('mqtt-uri').value = data.broker_uri;
    if (data.username) document.getElementById('mqtt-user').value = data.username;
    if (data.topic_prefix) document.getElementById('mqtt-prefix').value = data.topic_prefix;
  } catch (e) { console.error(e); }
}

async function saveMQTT() {
  const uri = document.getElementById('mqtt-uri').value.trim();
  const user = document.getElementById('mqtt-user').value.trim();
  const pass = document.getElementById('mqtt-pass').value;
  const prefix = document.getElementById('mqtt-prefix').value.trim();
  if (!uri) { showAlert('alert-mqtt', 'danger', 'Please enter Broker URI'); return; }
  try {
    await fetch('/api/mqtt', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({broker_uri: uri, username: user, password: pass, topic_prefix: prefix})});
    showAlert('alert-mqtt', 'success', 'MQTT configuration updated and reconnecting!');
    setTimeout(fetchStatus, 2000);
  } catch (e) { showAlert('alert-mqtt', 'danger', 'Failed to save MQTT: ' + e); }
}

async function fetchBLEPeers() {
  try {
    const res = await fetch('/api/ble/peers');
    const peers = await res.json();
    gBlePeersCache = Array.isArray(peers) ? peers : [];
    const tbody = document.getElementById('ble-peers-tbody');
    tbody.innerHTML = '';
    const ovList = document.getElementById('ov-ble-list');
    if (ovList) ovList.textContent = '';

    if (gBlePeersCache.length === 0) {
      tbody.innerHTML = '<tr><td colspan="7" class="empty-state">No Bluetooth equipment paired</td></tr>';
      if (ovList) ovList.innerHTML = '<div class="ov-item"><span style="color:var(--muted);">No equipment paired</span></div>';
      return;
    }
    gBlePeersCache.forEach(p => {
      const tr = document.createElement('tr');
      const td1 = document.createElement('td'); td1.className = 'mono'; td1.textContent = '#' + p.slot;
      const td2 = document.createElement('td'); const st = document.createElement('strong'); st.textContent = p.name || 'Device'; td2.appendChild(st);
      const td3 = document.createElement('td'); const tEq = document.createElement('span'); tEq.className = 'tag tag-blue'; tEq.textContent = p.equipment_type || 'generic'; td3.appendChild(tEq);
      const td4 = document.createElement('td'); const tSt = document.createElement('span'); tSt.className = p.connected ? 'tag tag-green' : 'tag tag-warn'; tSt.textContent = p.connected ? 'Active (Online)' : 'Offline (Auto-Reconnect)'; td4.appendChild(tSt);
      const td5 = document.createElement('td'); const cd = document.createElement('code'); cd.textContent = p.addr || ''; td5.appendChild(cd);
      const td6 = document.createElement('td'); td6.className = 'mono'; td6.textContent = (p.connected && p.rssi) ? (p.rssi + ' dBm') : '--';
      const td7 = document.createElement('td'); const btn = document.createElement('button'); btn.className = 'btn btn-sm btn-danger'; btn.textContent = p.connected ? 'Disconnect' : 'Unpair'; btn.onclick = () => disconnectBLE(p.addr, p.conn_handle); td7.appendChild(btn);
      tr.append(td1, td2, td3, td4, td5, td6, td7);
      tbody.appendChild(tr);

      if (ovList) {
        const item = document.createElement('div');
        item.className = 'ov-item';
        const left = document.createElement('span');
        left.style.display = 'inline-flex'; left.style.alignItems = 'center'; left.style.gap = '6px';
        const dot = document.createElement('span'); dot.className = 'dot ' + (p.connected ? 'green' : 'amber');
        left.append(dot, document.createTextNode(p.name || 'Device'));
        const right = document.createElement('span');
        right.style.color = 'var(--muted)';
        right.textContent = (p.connected && p.rssi) ? (p.rssi + ' dBm') : 'offline';
        item.append(left, right);
        ovList.appendChild(item);
      }
    });
  } catch (e) { console.error(e); }
}

async function scanBLE() {
  const btn = document.getElementById('btn-scan-ble');
  btn.disabled = true;
  btn.textContent = 'Scanning BLE...';
  try {
    const res = await fetch('/api/ble/scan');
    const list = await res.json();
    const tbody = document.getElementById('ble-scan-tbody');
    tbody.innerHTML = '';
    if (!list || list.length === 0) {
      tbody.innerHTML = '<tr><td colspan="5" class="empty-state">No Bluetooth devices discovered.</td></tr>';
      return;
    }
    list.forEach(dev => {
      const tr = document.createElement('tr');
      const td1 = document.createElement('td'); const st = document.createElement('strong'); st.textContent = dev.name || 'Unknown'; td1.appendChild(st);
      const td2 = document.createElement('td'); const cd = document.createElement('code'); cd.textContent = dev.addr || ''; td2.appendChild(cd);
      const td3 = document.createElement('td'); td3.className = 'mono'; td3.textContent = dev.rssi + ' dBm';
      const td4 = document.createElement('td'); const bdg = document.createElement('span');
      if (dev.is_grainfather) { bdg.className = 'tag tag-green'; bdg.textContent = 'Grainfather G30'; }
      else if (dev.is_compatible) { bdg.className = 'tag tag-green'; bdg.textContent = dev.model || 'Compatible'; }
      else { bdg.className = 'tag tag-muted'; bdg.textContent = 'Incompatible'; }
      td4.appendChild(bdg);
      const td5 = document.createElement('td');
      if (dev.is_connected) { const sp = document.createElement('span'); sp.className = 'tag tag-green'; sp.textContent = 'Connected'; td5.appendChild(sp); }
      else if (dev.is_compatible) { const b = document.createElement('button'); b.className = 'btn btn-sm btn-success'; b.textContent = 'Connect'; b.onclick = () => connectBLE(dev.addr, dev.addr_type); td5.appendChild(b); }
      else { const sp = document.createElement('span'); sp.className = 'tag tag-muted'; sp.textContent = 'Not Connectable'; td5.appendChild(sp); }
      tr.append(td1, td2, td3, td4, td5);
      tbody.appendChild(tr);
    });
  } catch (e) { showAlert('alert-ble', 'danger', 'BLE scan error: ' + e); }
  finally { btn.disabled = false; btn.textContent = 'Scan for Devices'; }
}

async function connectBLE(addr, addr_type) {
  showAlert('alert-ble', 'info', 'Connecting to ' + addr + '...');
  try {
    await fetch('/api/ble/connect', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({addr: addr, addr_type: addr_type})});
    showAlert('alert-ble', 'success', 'Connection initiated for ' + addr + '!');
    setTimeout(() => { fetchBLEPeers(); fetchStatus(); }, 3000);
  } catch (e) { showAlert('alert-ble', 'danger', 'Failed to connect BLE: ' + e); }
}

async function disconnectBLE(addr, connHandle) {
  if (!confirm('Disconnect and unpair equipment ' + addr + '?')) return;
  try {
    await fetch('/api/ble/disconnect', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({addr: addr, conn_handle: connHandle})});
    setTimeout(() => { fetchBLEPeers(); fetchStatus(); }, 1000);
  } catch (e) { console.error(e); }
}

async function restartGateway() {
  if (!confirm('Restart ESP32 Gateway?')) return;
  try { await fetch('/api/system/restart', {method: 'POST', headers: BL_REQ_HDR}); alert('Gateway is restarting...'); }
  catch (e) { alert('Restart triggered'); }
}

async function fetchG30Status() {
  try {
    const res = await fetch('/api/g30/status');
    const data = await res.json();
    gG30LastData = data;
    const ctrlBox = document.getElementById('g30-control-container');
    const warnBanner = document.getElementById('g30-disconnected-banner');
    const connBanner = document.getElementById('g30-connected-banner');
    if (data.connected) {
      gG30Connected = true;
      ctrlBox.classList.remove('g30-disabled');
      warnBanner.style.display = 'none';
      connBanner.style.display = 'flex';
      document.getElementById('g30-conn-detail').textContent = '(' + data.mac + ' | RSSI: ' + (data.rssi ? data.rssi + ' dBm' : '--') + ')';
      const st = data.state;
      gG30AutoMode = !!st.auto_mode;
      gG30InterCode = (st.interaction && st.interaction.code) ? st.interaction.code : 0;
      const masterBanner = document.getElementById('g30-auto-master-banner');
      const tempGrp = document.getElementById('g30-manual-temp-group');
      const timerGrp = document.getElementById('g30-manual-timer-group');
      if (gG30AutoMode) {
        if (masterBanner) masterBanner.style.display = 'block';
        if (tempGrp) tempGrp.classList.add('g30-disabled');
        if (timerGrp) timerGrp.classList.add('g30-disabled');
      } else {
        if (masterBanner) masterBanner.style.display = 'none';
        if (tempGrp) tempGrp.classList.remove('g30-disabled');
        if (timerGrp) timerGrp.classList.remove('g30-disabled');
      }
      document.getElementById('g30-cur-temp').textContent = st.current_temp_c.toFixed(1);
      document.getElementById('g30-tgt-temp').textContent = st.target_temp_c.toFixed(1);
      const boilT = (typeof st.boil_temp_c === 'number') ? st.boil_temp_c : 100.0;
      document.getElementById('g30-boil-temp').textContent = boilT.toFixed(1);
      setRadialGauge('g30-temp-ring', (st.current_temp_c / Math.max(1, boilT)) * 100);
      pushTempSample(st.current_temp_c);

      const hBadge = document.getElementById('g30-heat-badge');
      if (st.heat_active) { hBadge.className = 'tag tag-blue'; hBadge.textContent = 'Heating ON'; }
      else { hBadge.className = 'tag tag-muted'; hBadge.textContent = 'Heat OFF'; }
      document.getElementById('g30-heat-pwr').textContent = st.heat_power_pct + '%';
      setSegMeter('g30-power-meter', st.heat_active ? st.heat_power_pct : 0, 10);

      const pBadge = document.getElementById('g30-pump-badge');
      if (st.pump_active) { pBadge.className = 'tag tag-green'; pBadge.textContent = 'Pump Running'; }
      else { pBadge.className = 'tag tag-muted'; pBadge.textContent = 'Pump OFF'; }
      document.getElementById('g30-mode-tag').textContent = st.auto_mode ? 'Auto Recipe (G30 Master)' : 'Manual Mode';
      document.getElementById('g30-stage-tag').textContent = (st.stage && st.stage.step_name) || 'Idle';

      const tm = st.timer || {};
      const tBadge = document.getElementById('g30-timer-badge');
      const tClock = document.getElementById('g30-timer-clock');
      const tTotal = document.getElementById('g30-timer-total');
      const tBar = document.getElementById('g30-timer-bar');
      const tSub = document.getElementById('g30-timer-subtext');
      const btnT = document.getElementById('btn-g30-timer-toggle');
      if (tm.active || tm.paused) {
        tClock.textContent = formatTimerSec(tm.remaining_seconds);
        if (tm.paused) {
          tBadge.className = 'tag tag-warn'; tBadge.textContent = 'Paused'; tSub.textContent = 'paused';
          btnT.textContent = 'Resume'; btnT.className = 'btn btn-sm btn-success';
        } else {
          tBadge.className = 'tag tag-green'; tBadge.textContent = 'Active'; tSub.textContent = 'remaining';
          btnT.textContent = 'Pause'; btnT.className = 'btn btn-sm btn-secondary';
        }
        btnT.style.display = 'inline-flex';
        const totMin = Math.round(tm.total_seconds / 60);
        tTotal.textContent = totMin > 0 ? (totMin + ' min') : '--';
        const el = (tm.total_seconds > tm.remaining_seconds) ? (tm.total_seconds - tm.remaining_seconds) : 0;
        const pct = tm.total_seconds > 0 ? Math.min(100, Math.max(0, Math.round((el / tm.total_seconds) * 100))) : 0;
        tBar.style.width = pct + '%';
      } else if (st.ramp_active) {
        tClock.textContent = (tm.total_seconds > 0) ? formatTimerSec(tm.total_seconds) : '--:--';
        tBadge.className = 'tag tag-blue'; tBadge.textContent = 'Heating to Setpoint'; tSub.textContent = 'starts at temp';
        const totMin = Math.round(tm.total_seconds / 60);
        tTotal.textContent = totMin > 0 ? (totMin + ' min scheduled') : '--';
        tBar.style.width = '0%';
        btnT.style.display = 'none';
      } else {
        tClock.textContent = '--:--'; tBadge.className = 'tag tag-muted'; tBadge.textContent = 'Inactive';
        tSub.textContent = 'no timer'; tTotal.textContent = '--'; tBar.style.width = '0%';
        btnT.style.display = 'none';
      }
      const alertBox = document.getElementById('g30-alert-box');
      if (st.interaction && st.interaction.required) {
        alertBox.style.display = 'block';
        document.getElementById('g30-alert-msg').textContent = st.interaction.message;
        const btnSet = document.getElementById('btn-g30-press-set');
        if (btnSet) btnSet.style.display = (st.interaction.message && st.interaction.message.indexOf('Press SET') !== -1) ? 'inline-flex' : 'none';
      } else {
        alertBox.style.display = 'none';
      }
    } else {
      gG30Connected = false;
      ctrlBox.classList.add('g30-disabled');
      warnBanner.style.display = 'flex';
      connBanner.style.display = 'none';
      setRadialGauge('g30-temp-ring', 0);
      setSegMeter('g30-power-meter', 0, 10);
    }
    renderOverviewEquipment();
  } catch (e) { console.error('G30 status error:', e); }
}

async function setG30Pump(state) {
  if (!gG30Connected) { showAlert('alert-g30-control', 'danger', 'Grainfather G30 is not connected'); return; }
  try {
    const res = await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'set_pump', state: state})});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-control', 'success', 'Pump set to ' + (state ? 'ON' : 'OFF')); setTimeout(fetchG30Status, 300); }
    else { showAlert('alert-g30-control', 'danger', d.message || 'Failed to toggle pump'); }
  } catch (e) { showAlert('alert-g30-control', 'danger', 'Network error: ' + e); }
}

async function setG30Heat(state) {
  if (!gG30Connected) { showAlert('alert-g30-control', 'danger', 'Grainfather G30 is not connected'); return; }
  try {
    const res = await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'set_heat', state: state, power_pct: 100})});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-control', 'success', 'Heating set to ' + (state ? 'ON' : 'OFF')); setTimeout(fetchG30Status, 300); }
    else { showAlert('alert-g30-control', 'danger', d.message || 'Failed to toggle heat'); }
  } catch (e) { showAlert('alert-g30-control', 'danger', 'Network error: ' + e); }
}

function fillTargetTemp(val) {
  document.getElementById('g30-set-temp-input').value = val.toFixed(1);
  document.getElementById('g30-set-temp-input').focus();
}

async function setG30TargetTemp() {
  if (!gG30Connected) { showAlert('alert-g30-control', 'danger', 'Grainfather G30 is not connected'); return; }
  if (gG30AutoMode) { showAlert('alert-g30-control', 'danger', 'G30 controller is master during an ongoing recipe; manual temperature steps are disabled'); return; }
  const val = parseFloat(document.getElementById('g30-set-temp-input').value);
  if (isNaN(val) || val < 20 || val > 100) { showAlert('alert-g30-control', 'danger', 'Temperature must be between 20.0 and 100.0 °C'); return; }
  try {
    const res = await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'set_target_temp', temp_c: val})});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-control', 'success', 'Target temp set to ' + val.toFixed(1) + ' °C'); setTimeout(fetchG30Status, 300); }
    else { showAlert('alert-g30-control', 'danger', d.message || 'Failed to set target temp'); }
  } catch (e) { showAlert('alert-g30-control', 'danger', 'Network error: ' + e); }
}

function fillBoilTemp(val) {
  document.getElementById('g30-set-boil-input').value = val.toFixed(1);
  document.getElementById('g30-set-boil-input').focus();
}

async function setG30BoilTemp() {
  if (!gG30Connected) { showAlert('alert-g30-control', 'danger', 'Grainfather G30 is not connected'); return; }
  const val = parseFloat(document.getElementById('g30-set-boil-input').value);
  if (isNaN(val) || val < 80 || val > 105) { showAlert('alert-g30-control', 'danger', 'Boil point must be between 80.0 and 105.0 °C'); return; }
  try {
    const res = await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'set_boil_temp', temp_c: val})});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-control', 'success', 'Local boil point set to ' + val.toFixed(1) + ' °C'); setTimeout(fetchG30Status, 500); }
    else { showAlert('alert-g30-control', 'danger', d.message || 'Failed to set boil point'); }
  } catch (e) { showAlert('alert-g30-control', 'danger', 'Network error: ' + e); }
}

async function queryG30BoilTemp() {
  if (!gG30Connected) { showAlert('alert-g30-control', 'danger', 'Grainfather G30 is not connected'); return; }
  try {
    const res = await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'query_boil_temp'})});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-control', 'success', 'Queried local boil point from G30'); setTimeout(fetchG30Status, 400); }
    else { showAlert('alert-g30-control', 'danger', d.message || 'Failed to query boil point'); }
  } catch (e) { showAlert('alert-g30-control', 'danger', 'Network error: ' + e); }
}

async function pressG30Set() {
  if (gG30InterCode > 0) return ackG30Prompt();
  try {
    await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'press_set'})});
    document.getElementById('g30-alert-box').style.display = 'none';
    setTimeout(fetchG30Status, 400);
  } catch (e) { console.error(e); }
}

async function ackG30Prompt() {
  const act = (gG30InterCode === 5) ? 'dismiss_alert' : 'ack_interaction';
  try {
    await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: act})});
    document.getElementById('g30-alert-box').style.display = 'none';
    setTimeout(fetchG30Status, 400);
  } catch (e) { console.error(e); }
}

function formatTimerSec(sec) {
  if (sec == null || isNaN(sec) || sec <= 0) return '00:00';
  const h = Math.floor(sec / 3600), m = Math.floor((sec % 3600) / 60), s = Math.floor(sec % 60);
  const pad = n => (n < 10 ? '0' + n : '' + n);
  return h > 0 ? (h + ':' + pad(m) + ':' + pad(s)) : (pad(m) + ':' + pad(s));
}

async function toggleG30Timer() {
  if (!gG30Connected) return;
  try { await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'toggle_timer'})}); setTimeout(fetchG30Status, 300); }
  catch (e) { console.error(e); }
}

function fillManualTimer(min) {
  document.getElementById('g30-set-timer-input').value = min;
  document.getElementById('g30-set-timer-input').focus();
}

async function setG30ManualTimer() {
  if (!gG30Connected) { showAlert('alert-g30-control', 'danger', 'Grainfather G30 is not connected'); return; }
  if (gG30AutoMode) { showAlert('alert-g30-control', 'danger', 'G30 controller is master during an ongoing recipe; manual timers are disabled'); return; }
  const val = parseInt(document.getElementById('g30-set-timer-input').value, 10);
  if (isNaN(val) || val < 1 || val > 180) { showAlert('alert-g30-control', 'danger', 'Timer must be between 1 and 180 minutes'); return; }
  try {
    const res = await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'set_timer', duration_min: val})});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-control', 'success', 'Timer set to ' + val + ' minutes'); setTimeout(fetchG30Status, 300); }
    else { showAlert('alert-g30-control', 'danger', d.message || 'Failed to set timer'); }
  } catch (e) { showAlert('alert-g30-control', 'danger', 'Network error: ' + e); }
}

async function cancelG30ManualTimer() {
  if (!gG30Connected) { showAlert('alert-g30-control', 'danger', 'Grainfather G30 is not connected'); return; }
  if (gG30AutoMode) { showAlert('alert-g30-control', 'danger', 'G30 controller is master during an ongoing recipe; manual timers are disabled'); return; }
  try {
    const res = await fetch('/api/g30/control', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({action: 'cancel_timer'})});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-control', 'success', 'Timer cancelled'); setTimeout(fetchG30Status, 300); }
    else { showAlert('alert-g30-control', 'danger', d.message || 'Failed to cancel timer'); }
  } catch (e) { showAlert('alert-g30-control', 'danger', 'Network error: ' + e); }
}

function parseBeerXML(xmlStr) {
  if (!xmlStr || !xmlStr.trim()) throw new Error('Please paste a BeerXML document first');
  const xmlDoc = new DOMParser().parseFromString(xmlStr, 'text/xml');
  const errNode = xmlDoc.querySelector('parsererror');
  if (errNode) throw new Error('Invalid XML: ' + errNode.textContent.substring(0, 80));
  const rec = xmlDoc.querySelector('RECIPE');
  if (!rec) throw new Error('No <RECIPE> tag found in BeerXML');
  const name = rec.querySelector('NAME')?.textContent?.trim() || 'Beer Recipe';
  const boilTime = parseInt(rec.querySelector('BOIL_TIME')?.textContent || '60', 10);
  const mashSteps = [];
  const stepNodes = rec.querySelectorAll('MASH_STEP');
  for (let i = 0; i < stepNodes.length && i < 8; i++) {
    const s = stepNodes[i];
    mashSteps.push({
      name: s.querySelector('NAME')?.textContent?.trim() || ('Step ' + (i + 1)),
      temp_c: parseFloat(s.querySelector('STEP_TEMP')?.textContent || '65.0'),
      duration_min: parseInt(s.querySelector('STEP_TIME')?.textContent || '60', 10)
    });
  }
  const additionsSet = new Set();
  let hopStandMin = 0;
  rec.querySelectorAll('HOP').forEach(h => {
    const use = h.querySelector('USE')?.textContent?.trim().toLowerCase();
    const t = parseInt(h.querySelector('TIME')?.textContent || '0', 10);
    if (use === 'boil' && t > 0) additionsSet.add(t);
    else if ((use === 'aroma' || use === 'whirlpool') && t > hopStandMin) hopStandMin = t;
  });
  rec.querySelectorAll('MISC').forEach(m => {
    const use = m.querySelector('USE')?.textContent?.trim().toLowerCase();
    if (use === 'boil') {
      const t = parseInt(m.querySelector('TIME')?.textContent || '0', 10);
      if (t > 0) additionsSet.add(t);
    }
  });
  const additions = Array.from(additionsSet).sort((a, b) => b - a).slice(0, 8);
  let totalGrainKg = 0;
  rec.querySelectorAll('FERMENTABLE').forEach(f => {
    const amt = parseFloat(f.querySelector('AMOUNT')?.textContent || '0');
    if (amt > 0) totalGrainKg += amt;
  });
  let mashWater = 16.5, spargeWater = 14.0;
  if (totalGrainKg > 0) {
    mashWater = Math.round(((totalGrainKg * 2.7) + 3.5) * 10) / 10;
    const boilSize = parseFloat(rec.querySelector('BOIL_SIZE')?.textContent || '0');
    const batchSize = parseFloat(rec.querySelector('BATCH_SIZE')?.textContent || '20.0');
    const targetPreBoil = boilSize > 0 ? boilSize : (batchSize * 1.15);
    spargeWater = Math.max(0, Math.round((targetPreBoil - mashWater + (totalGrainKg * 0.8)) * 10) / 10);
  }
  const firstInfuse = parseFloat(stepNodes[0]?.querySelector('INFUSE_AMOUNT')?.textContent || '0');
  if (firstInfuse > 0) mashWater = Math.round(firstInfuse * 10) / 10;
  const xmlMashW = parseFloat(rec.querySelector('MASH_WATER')?.textContent || 'NaN');
  if (!isNaN(xmlMashW) && xmlMashW >= 0) mashWater = Math.round(xmlMashW * 10) / 10;
  const xmlSpargeW = parseFloat(rec.querySelector('SPARGE_WATER')?.textContent || 'NaN');
  if (!isNaN(xmlSpargeW) && xmlSpargeW >= 0) spargeWater = Math.round(xmlSpargeW * 10) / 10;
  return {
    name: name.substring(0, 31),
    boil_time_min: boilTime > 0 ? boilTime : 60,
    hop_stand_min: hopStandMin,
    mash_water_l: mashWater,
    sparge_water_l: spargeWater,
    mash_steps: mashSteps,
    boil_additions_min: additions
  };
}

function parseAndPreviewBeerXML() {
  const xml = document.getElementById('g30-beerxml-input').value;
  try {
    gParsedRecipe = parseBeerXML(xml);
    document.getElementById('prev-name').textContent = gParsedRecipe.name;
    document.getElementById('prev-boil').textContent = gParsedRecipe.boil_time_min;
    document.getElementById('prev-mash-vol').value = gParsedRecipe.mash_water_l;
    document.getElementById('prev-sparge-vol').value = gParsedRecipe.sparge_water_l;

    const track = document.getElementById('prev-step-track');
    if (track) {
      track.textContent = '';
      const stages = gParsedRecipe.mash_steps.map(s => s.temp_c.toFixed(0) + '°C/' + s.duration_min + 'm');
      stages.push('Boil ' + gParsedRecipe.boil_time_min + 'm');
      stages.forEach((lbl, idx) => {
        if (idx > 0) {
          const ln = document.createElement('div'); ln.className = 'step-line done'; track.appendChild(ln);
        }
        const nd = document.createElement('div'); nd.className = 'step-node done';
        nd.innerHTML = '<div class="step-dot">' + (idx + 1) + '</div><div class="step-lbl"></div>';
        nd.querySelector('.step-lbl').textContent = lbl;
        track.appendChild(nd);
      });
    }

    const sTbody = document.getElementById('prev-steps-tbody');
    sTbody.innerHTML = '';
    document.getElementById('prev-step-count').textContent = gParsedRecipe.mash_steps.length;
    gParsedRecipe.mash_steps.forEach((s, idx) => {
      const tr = document.createElement('tr');
      const td1 = document.createElement('td'); td1.textContent = '#' + (idx + 1) + ' ' + s.name;
      const td2 = document.createElement('td'); const st = document.createElement('strong'); st.textContent = s.temp_c.toFixed(1) + '°C'; td2.appendChild(st);
      const td3 = document.createElement('td'); td3.textContent = s.duration_min + ' min';
      tr.append(td1, td2, td3);
      sTbody.appendChild(tr);
    });
    const hTbody = document.getElementById('prev-hops-tbody');
    hTbody.innerHTML = '';
    document.getElementById('prev-hop-count').textContent = gParsedRecipe.boil_additions_min.length;
    gParsedRecipe.boil_additions_min.forEach((time, idx) => {
      const tr = document.createElement('tr');
      tr.innerHTML = '<td>#' + (idx + 1) + '</td><td><strong>' + time + ' min remaining</strong></td>';
      hTbody.appendChild(tr);
    });
    document.getElementById('g30-recipe-preview').style.display = 'block';
    showAlert('alert-g30-recipe', 'success', 'BeerXML parsed and ready to send to Grainfather G30.');
  } catch (err) { showAlert('alert-g30-recipe', 'danger', err.message); }
}

async function sendParsedRecipe() {
  if (!gG30Connected) { showAlert('alert-g30-recipe', 'danger', 'Grainfather G30 is not connected. Connect in Bluetooth tab first.'); return; }
  if (!gParsedRecipe || !gParsedRecipe.mash_steps || gParsedRecipe.mash_steps.length === 0) { showAlert('alert-g30-recipe', 'danger', 'Please parse a recipe with at least one mash step first.'); return; }
  const mVol = parseFloat(document.getElementById('prev-mash-vol').value);
  const sVol = parseFloat(document.getElementById('prev-sparge-vol').value);
  gParsedRecipe.mash_water_l = isNaN(mVol) ? 16.5 : mVol;
  gParsedRecipe.sparge_water_l = isNaN(sVol) ? 14.0 : sVol;
  const btn = document.getElementById('btn-send-recipe');
  btn.disabled = true; btn.textContent = 'Transmitting to G30...';
  showAlert('alert-g30-recipe', 'info', 'Transmitting recipe sequence to Grainfather G30...');
  try {
    const res = await fetch('/api/g30/recipe', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify(gParsedRecipe)});
    const d = await res.json();
    if (res.ok) { showAlert('alert-g30-recipe', 'success', 'Recipe "' + gParsedRecipe.name + '" uploaded! G30 controller is now master. Add ' + gParsedRecipe.mash_water_l.toFixed(1) + ' L water & Press SET to start heating.'); setTimeout(fetchG30Status, 300); }
    else { showAlert('alert-g30-recipe', 'danger', d.message || 'Failed to upload recipe'); }
  } catch (e) { showAlert('alert-g30-recipe', 'danger', 'Transmission error: ' + e); }
  finally { btn.disabled = false; btn.textContent = 'Send Recipe to Grainfather G30'; }
}

function loadSampleBeerXML() {
  const sample = '<?xml version="1.0" encoding="UTF-8"?>\n' +
    '<RECIPES>\n  <RECIPE>\n    <NAME>Grainfather Pale Ale</NAME>\n    <VERSION>1</VERSION>\n    <TYPE>All Grain</TYPE>\n    <BOIL_TIME>60.0</BOIL_TIME>\n' +
    '    <MASH>\n      <NAME>Standard Infusion</NAME>\n      <MASH_STEPS>\n' +
    '        <MASH_STEP>\n          <NAME>Saccharification</NAME>\n          <STEP_TEMP>65.0</STEP_TEMP>\n          <STEP_TIME>60.0</STEP_TIME>\n        </MASH_STEP>\n' +
    '        <MASH_STEP>\n          <NAME>Mash Out</NAME>\n          <STEP_TEMP>75.0</STEP_TEMP>\n          <STEP_TIME>10.0</STEP_TIME>\n        </MASH_STEP>\n' +
    '      </MASH_STEPS>\n    </MASH>\n    <HOPS>\n' +
    '      <HOP>\n        <NAME>Cascade</NAME>\n        <USE>Boil</USE>\n        <TIME>60.0</TIME>\n      </HOP>\n' +
    '      <HOP>\n        <NAME>Centennial</NAME>\n        <USE>Boil</USE>\n        <TIME>15.0</TIME>\n      </HOP>\n' +
    '    </HOPS>\n  </RECIPE>\n</RECIPES>';
  document.getElementById('g30-beerxml-input').value = sample;
  showAlert('alert-g30-recipe', 'info', 'Sample Pale Ale BeerXML loaded. Click "Parse & Preview Recipe".');
}

async function fetchPairStatus() {
  try {
    const res = await fetch('/api/pair/status');
    const d = await res.json();
    gPairWindowOpen = !!d.window_open;
    const badge = document.getElementById('pair-status-badge');
    const cName = document.getElementById('pair-client-name');
    const pinBox = document.getElementById('pair-pin-box');
    const pDot = document.getElementById('badge-pair-dot');
    const pText = document.getElementById('badge-pair-text');
    const tbody = document.getElementById('pair-clients-tbody');
    const ovPairBadge = document.getElementById('ov-pair-badge');
    const ovPairClient = document.getElementById('ov-pair-client');
    const ovPairWin = document.getElementById('ov-pair-win');

    const clients = Array.isArray(d.clients) ? d.clients : [];
    const activeName = d.paired_client_name || d.client_name || (clients.length ? clients[0].client_name : '');
    if (d.client_paired || clients.length > 0) {
      badge.className = 'tag tag-green'; badge.textContent = 'Paired (' + (clients.length || 1) + ')';
      cName.textContent = activeName || 'External Client';
      if (ovPairBadge) { ovPairBadge.className = 'tag tag-green'; ovPairBadge.textContent = 'PAIRED (' + (clients.length || 1) + ')'; }
      if (ovPairClient) ovPairClient.textContent = activeName || 'External Client';
      if (pDot && pText) { pDot.className = 'dot green'; pText.textContent = 'Client: ' + (activeName || 'Paired'); }
    } else {
      badge.className = 'tag tag-muted'; badge.textContent = 'Unpaired';
      cName.textContent = 'None';
      if (ovPairBadge) { ovPairBadge.className = 'tag tag-muted'; ovPairBadge.textContent = 'UNPAIRED'; }
      if (ovPairClient) ovPairClient.textContent = 'None';
      if (pDot && pText) {
        if (d.window_open) { pDot.className = 'dot blue'; pText.textContent = 'Pairing (' + d.remaining_sec + 's)'; }
        else { pDot.className = 'dot'; pText.textContent = 'Client: Unpaired'; }
      }
    }
    if (tbody) {
      tbody.innerHTML = '';
      if (clients.length === 0) {
        tbody.innerHTML = '<tr><td colspan="4" class="empty-state">No external clients currently paired</td></tr>';
      } else {
        clients.forEach(c => {
          const tr = document.createElement('tr');
          const cname = c.client_name || 'External-Client';
          const td1 = document.createElement('td'); const st = document.createElement('strong'); st.textContent = cname; td1.appendChild(st);
          const td2 = document.createElement('td'); const cd = document.createElement('code'); cd.textContent = c.mqtt_topic_key || '--'; td2.appendChild(cd);
          const td3 = document.createElement('td'); const sp = document.createElement('span'); sp.className = 'tag tag-green'; sp.textContent = 'Authorized'; td3.appendChild(sp);
          const td4 = document.createElement('td'); const btn = document.createElement('button'); btn.className = 'btn btn-sm btn-danger'; btn.textContent = 'Delete'; btn.onclick = () => deletePairedClient(cname); td4.appendChild(btn);
          tr.append(td1, td2, td3, td4);
          tbody.appendChild(tr);
        });
      }
    }
    if (d.window_open) {
      pinBox.style.display = 'block';
      document.getElementById('pair-pin-code').textContent = d.pin || '------';
      document.getElementById('pair-rem-sec').textContent = d.remaining_sec;
      if (ovPairWin) ovPairWin.textContent = 'Open (' + d.remaining_sec + 's)';
    } else {
      pinBox.style.display = 'none';
      if (ovPairWin) ovPairWin.textContent = 'Closed';
    }
    const epWs = document.getElementById('pair-ep-ws');
    const epHttp = document.getElementById('pair-ep-http');
    if (epWs && window.location.host) epWs.textContent = 'ws://' + window.location.host + '/ws';
    if (epHttp && window.location.host) epHttp.textContent = 'http://' + window.location.host + '/api/equipment/recipe';
  } catch (e) {}
}

async function deletePairedClient(clientName) {
  if (!confirm('Delete paired external client "' + clientName + '" and revoke its API token?')) return;
  try {
    const res = await fetch('/api/pair/delete', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({client_name: clientName})});
    if (res.ok) { fetchPairStatus(); fetchStatus(); showAlert('alert-pair', 'success', 'Deleted paired client: ' + clientName); }
    else { showAlert('alert-pair', 'danger', 'Failed to delete paired client'); }
  } catch (e) { showAlert('alert-pair', 'danger', 'Error deleting client: ' + e); }
}

async function startPairingWindow() {
  try {
    const res = await fetch('/api/pair/start', {method: 'POST', headers: BL_REQ_HDR});
    await res.json();
    if (res.ok) { fetchPairStatus(); showAlert('alert-pair', 'info', 'Pairing mode active for 60s! Broadcasting discovery beacon over UDP :53540 & MQTT.'); }
  } catch (e) { showAlert('alert-pair', 'danger', 'Failed to start pairing: ' + e); }
}

/* OTA & Binary Verification */
let otaVerifiedBlob = null;
let otaVerifiedSigHex = '';
let otaLatestRelease = null;
let otaGatewayHasInternet = false;
let otaBoilerActive = false;
let otaBoilerTempC = 0;
let otaRunningPart = '';
let otaPollTimer = null;
let otaModalPollTimer = null;
let otaGlobalDoneTimer = null;
let otaActiveBackground = false;

function readU16LE(b, o) { return b[o] | (b[o + 1] << 8); }
function readU32LE(b, o) { return (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0; }
function readCStr(b, o, maxLen) {
  let end = o;
  while (end < o + maxLen && end < b.length && b[end] !== 0) end++;
  return new TextDecoder().decode(b.subarray(o, end));
}

function compareSemVer(a, b) {
  const parse = v => {
    const s = String(v || '').trim().replace(/^v/i, '').split('+')[0];
    const dash = s.indexOf('-');
    const core = (dash >= 0 ? s.slice(0, dash) : s).split('.').map(n => parseInt(n, 10) || 0);
    const pre = dash >= 0 ? s.slice(dash + 1).split('.') : [];
    return {maj: core[0] || 0, min: core[1] || 0, pat: core[2] || 0, pre};
  };
  const pa = parse(a), pb = parse(b);
  if (pa.maj !== pb.maj) return pa.maj < pb.maj ? -1 : 1;
  if (pa.min !== pb.min) return pa.min < pb.min ? -1 : 1;
  if (pa.pat !== pb.pat) return pa.pat < pb.pat ? -1 : 1;
  if (pa.pre.length === 0 && pb.pre.length === 0) return 0;
  if (pa.pre.length === 0) return 1;
  if (pb.pre.length === 0) return -1;
  const n = Math.max(pa.pre.length, pb.pre.length);
  for (let i = 0; i < n; i++) {
    if (i >= pa.pre.length) return -1;
    if (i >= pb.pre.length) return 1;
    const x = pa.pre[i], y = pb.pre[i];
    const nx = /^[0-9]+$/.test(x), ny = /^[0-9]+$/.test(y);
    if (nx && ny) { const ix = parseInt(x, 10), iy = parseInt(y, 10); if (ix !== iy) return ix < iy ? -1 : 1; }
    else if (nx !== ny) return nx ? -1 : 1;
    else if (x !== y) return x < y ? -1 : 1;
  }
  return 0;
}

function sha256Bytes(u8) {
  const K = new Uint32Array([
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
  ]);
  const H = new Uint32Array([0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19]);
  const len = u8.length;
  const paddedLen = ((len + 9 + 63) >> 6) << 6;
  const buf = new Uint8Array(paddedLen);
  buf.set(u8); buf[len] = 0x80;
  const bitLo = (len * 8) >>> 0, bitHi = Math.floor((len * 8) / 0x100000000);
  const dv = new DataView(buf.buffer);
  dv.setUint32(paddedLen - 8, bitHi, false); dv.setUint32(paddedLen - 4, bitLo, false);
  const W = new Uint32Array(64);
  const rotr = (x, n) => (x >>> n) | (x << (32 - n));
  for (let off = 0; off < paddedLen; off += 64) {
    for (let i = 0; i < 16; i++) W[i] = dv.getUint32(off + i * 4, false);
    for (let i = 16; i < 64; i++) {
      const s0 = rotr(W[i - 15], 7) ^ rotr(W[i - 15], 18) ^ (W[i - 15] >>> 3);
      const s1 = rotr(W[i - 2], 17) ^ rotr(W[i - 2], 19) ^ (W[i - 2] >>> 10);
      W[i] = (W[i - 16] + s0 + W[i - 7] + s1) >>> 0;
    }
    let a = H[0], b = H[1], c = H[2], d = H[3], e = H[4], f = H[5], g = H[6], h = H[7];
    for (let i = 0; i < 64; i++) {
      const S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      const ch = (e & f) ^ ((~e) & g);
      const t1 = (h + S1 + ch + K[i] + W[i]) >>> 0;
      const S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      const maj = (a & b) ^ (a & c) ^ (b & c);
      const t2 = (S0 + maj) >>> 0;
      h = g; g = f; f = e; e = (d + t1) >>> 0; d = c; c = b; b = a; a = (t1 + t2) >>> 0;
    }
    H[0] = (H[0] + a) >>> 0; H[1] = (H[1] + b) >>> 0; H[2] = (H[2] + c) >>> 0; H[3] = (H[3] + d) >>> 0;
    H[4] = (H[4] + e) >>> 0; H[5] = (H[5] + f) >>> 0; H[6] = (H[6] + g) >>> 0; H[7] = (H[7] + h) >>> 0;
  }
  const out = new Uint8Array(32), odv = new DataView(out.buffer);
  for (let i = 0; i < 8; i++) odv.setUint32(i * 4, H[i], false);
  return out;
}

async function extractZipEntry(u8, entry, maxOut) {
  const lo = entry.locOff;
  if (lo + 30 > u8.length || readU32LE(u8, lo) !== 0x04034b50) throw new Error('Invalid ZIP local file header');
  const lName = readU16LE(u8, lo + 26), lExtra = readU16LE(u8, lo + 28);
  const start = lo + 30 + lName + lExtra;
  if (start < lo || start + entry.compSz > u8.length) throw new Error('Corrupt ZIP entry bounds');
  if (entry.uncompSz > maxOut) throw new Error('ZIP entry exceeds maximum allowed size (' + Math.round(maxOut / 1024) + ' KB)');
  const compSlice = u8.subarray(start, start + entry.compSz);
  if (entry.method === 0) return compSlice;
  if (entry.method === 8) {
    if (typeof DecompressionStream === 'undefined') throw new Error('Browser lacks Deflate DecompressionStream; unzip manually and upload *-firmware.bin');
    const ds = new DecompressionStream('deflate-raw');
    const reader = new Blob([compSlice]).stream().pipeThrough(ds).getReader();
    const chunks = []; let total = 0;
    while (true) {
      const {done, value} = await reader.read();
      if (done) break;
      total += value.length;
      if (total > maxOut) { try { reader.cancel(); } catch (e) {} throw new Error('Decompressed ZIP entry exceeds safety limit'); }
      chunks.push(value);
    }
    const out = new Uint8Array(total); let off = 0;
    for (const c of chunks) { out.set(c, off); off += c.length; }
    return out;
  }
  throw new Error('Unsupported ZIP compression method ' + entry.method);
}

async function extractFirmwareFromZip(u8) {
  let eocd = -1;
  const minOff = Math.max(0, u8.length - 65557);
  for (let i = u8.length - 22; i >= minOff; i--) {
    if (readU32LE(u8, i) === 0x06054b50) { eocd = i; break; }
  }
  if (eocd < 0) throw new Error('Corrupt ZIP archive (missing End of Central Directory)');
  const cdCount = readU16LE(u8, eocd + 10);
  let pos = readU32LE(u8, eocd + 16);
  let best = null, bestScore = 0, names = [], entries = [];
  for (let i = 0; i < cdCount && pos + 46 <= u8.length; i++) {
    if (readU32LE(u8, pos) !== 0x02014b50) break;
    const method = readU16LE(u8, pos + 10);
    const compSz = readU32LE(u8, pos + 20);
    const uncompSz = readU32LE(u8, pos + 24);
    const nLen = readU16LE(u8, pos + 28), exLen = readU16LE(u8, pos + 30), cLen = readU16LE(u8, pos + 32);
    const locOff = readU32LE(u8, pos + 42);
    if (pos + 46 + nLen > u8.length) break;
    const fname = new TextDecoder().decode(u8.subarray(pos + 46, pos + 46 + nLen));
    names.push(fname);
    const ent = {fname, method, compSz, uncompSz, locOff};
    entries.push(ent);
    let score = 0;
    if (fname.endsWith('-firmware.bin')) score = 100;
    else if (fname.endsWith('-factory.bin')) score = 50;
    if (score > bestScore) { bestScore = score; best = ent; }
    pos += 46 + nLen + exLen + cLen;
  }
  if (!best) throw new Error('No *-firmware.bin or *-factory.bin found inside ZIP (entries: ' + names.join(', ') + ')');
  const extracted = await extractZipEntry(u8, best, 4718592);
  let sigHex = '';
  const sigEnt = entries.find(e => e.fname === best.fname + '.sig');
  if (sigEnt) {
    const sb = await extractZipEntry(u8, sigEnt, 256);
    sigHex = Array.from(sb).map(b => b.toString(16).padStart(2, '0')).join('');
  }
  return {name: best.fname, data: extracted, sigHex};
}

async function verifyFirmwareBuffer(rawU8, fileName) {
  let curName = fileName, u8 = rawU8, viaZip = false, sigHex = '';
  if (u8.length >= 4 && u8[0] === 0x50 && u8[1] === 0x4B && (u8[2] === 0x03 || u8[2] === 0x05)) {
    const z = await extractFirmwareFromZip(u8);
    u8 = z.data; curName = fileName + ' -> ' + z.name; viaZip = true; sigHex = z.sigHex || '';
  }
  if (u8.length >= 4 && u8[0] === 0x7F && u8[1] === 0x45 && u8[2] === 0x4C && u8[3] === 0x46) {
    return {valid: false, format: 'firmware.elf', displayName: curName, error: 'ELF debug executable (-firmware.elf) cannot be flashed. Select -firmware.bin, -factory.bin, or .zip.'};
  }
  if (u8.length >= 32 && u8[0] === 0xAA && u8[1] === 0x50) {
    return {valid: false, format: 'partitions.bin', displayName: curName, error: 'Partition table binary (-partitions.bin) cannot be flashed via OTA.'};
  }
  let appOff = 0, fmt = viaZip ? 'zip -> firmware.bin' : 'firmware.bin';
  let ffPrefix = u8.length >= 16;
  for (let i = 0; i < 16 && ffPrefix; i++) { if (u8[i] !== 0xFF) ffPrefix = false; }
  if (ffPrefix || (u8.length > 0x1000 && u8[0x1000] === 0xE9)) {
    if (u8.length < 0x10000 + 288) return {valid: false, format: 'factory.bin (truncated)', displayName: curName, error: 'Merged factory image is truncated before 0x10000.'};
    appOff = 0x10000; fmt = viaZip ? 'zip -> factory.bin' : 'factory.bin';
  }
  const app = u8.subarray(appOff);
  if (app.length < 288 || app[0] !== 0xE9) return {valid: false, format: 'unknown', displayName: curName, error: 'Unrecognized binary header (expected ESP-IDF 0xE9 magic).'};
  if (readU32LE(app, 32) !== 0xABCD5432) {
    const isBoot = (appOff === 0 && app[0] === 0xE9);
    return {valid: false, format: isBoot ? 'bootloader.bin' : 'non-app image', displayName: curName, error: isBoot ? 'Bootloader binary (-bootloader.bin) cannot be flashed via OTA.' : 'Missing ESP-IDF esp_app_desc_t header.'};
  }
  const segCount = app[1], chipId = readU16LE(app, 12), hashAppended = (app[23] === 1);
  const version = readCStr(app, 48, 32), project = readCStr(app, 80, 32);
  const bTime = readCStr(app, 112, 16), bDate = readCStr(app, 128, 16), idfVer = readCStr(app, 144, 32);
  if (chipId !== 0x0000) return {valid: false, format: 'wrong chip', displayName: curName, project, version, error: 'Wrong ESP target chip ID 0x' + chipId.toString(16) + ' (expected ESP32).'};
  if (project !== 'BrewLink') return {valid: false, format: 'foreign firmware', displayName: curName, project, version, error: 'Firmware project is "' + project + '", expected "BrewLink".'};
  if (!hashAppended) return {valid: false, format: fmt, displayName: curName, project, version, error: 'Firmware image missing mandatory trailing SHA-256 hash.'};
  let pos = 24, xorSum = 0xEF;
  for (let s = 0; s < segCount; s++) {
    if (pos + 8 > app.length) return {valid: false, format: fmt, displayName: curName, project, version, error: 'Truncated segment table.'};
    const segLen = readU32LE(app, pos + 4); pos += 8;
    if (segLen > app.length - pos) return {valid: false, format: fmt, displayName: curName, project, version, error: 'Truncated segment #' + s + '.'};
    for (let k = 0; k < segLen; k++) xorSum ^= app[pos + k];
    pos += segLen;
  }
  const cksumIdx = ((pos + 16) & ~15) - 1;
  if (cksumIdx >= app.length) return {valid: false, format: fmt, displayName: curName, project, version, error: 'Image truncated before checksum.'};
  if (app[cksumIdx] !== xorSum) return {valid: false, format: fmt, displayName: curName, project, version, error: 'XOR checksum mismatch (corrupt firmware file).'};
  let imgEnd = cksumIdx + 1;
  if (imgEnd + 32 > app.length) return {valid: false, format: fmt, displayName: curName, project, version, error: 'Image truncated before trailing SHA-256.'};
  const calc = sha256Bytes(app.subarray(0, imgEnd));
  for (let k = 0; k < 32; k++) if (calc[k] !== app[imgEnd + k]) return {valid: false, format: fmt, displayName: curName, project, version, error: 'SHA-256 integrity hash mismatch (corrupt firmware file).'};
  imgEnd += 32;
  if (imgEnd > 0x1E0000) return {valid: false, format: fmt, displayName: curName, project, version, error: 'Application size (' + Math.round(imgEnd / 1024) + ' KB) exceeds 1920 KB OTA slot.'};
  return {valid: true, format: fmt, displayName: curName, project, version, chip: 'ESP32', bDate, bTime, idfVer, hashAppended, payload: app.subarray(0, imgEnd), sigHex};
}

function setIntegrityText(colorVar, text) {
  const el = document.getElementById('ota-file-integrity');
  el.textContent = '';
  const sp = document.createElement('span'); sp.style.color = 'var(' + colorVar + ')'; sp.textContent = text;
  el.appendChild(sp);
}

async function handleOtaFileSelect(file) {
  if (!file) return;
  otaVerifiedBlob = null; otaVerifiedSigHex = '';
  document.getElementById('btn-ota-upload').disabled = true;
  document.getElementById('ota-verify-box').style.display = 'block';
  document.getElementById('ota-file-name').textContent = file.name + ' (' + Math.round(file.size / 1024) + ' KB)';
  document.getElementById('ota-file-format').textContent = 'Verifying...';
  document.getElementById('ota-file-format').className = 'tag tag-muted';
  setIntegrityText('--accent-bright', 'Reading & verifying checksum / SHA-256...');
  try {
    const rawU8 = new Uint8Array(await file.arrayBuffer());
    const res = await verifyFirmwareBuffer(rawU8, file.name);
    document.getElementById('ota-file-format').textContent = res.format.toUpperCase();
    document.getElementById('ota-file-proj').textContent = res.project || 'N/A';
    document.getElementById('ota-file-ver').textContent = res.version ? 'v' + res.version : 'N/A';
    document.getElementById('ota-file-chip').textContent = res.chip || 'N/A';
    if (!res.valid) {
      document.getElementById('ota-file-format').className = 'tag tag-danger';
      document.getElementById('ota-file-build').textContent = '--';
      document.getElementById('ota-file-size').textContent = Math.round(file.size / 1024) + ' KB';
      setIntegrityText('--danger', 'Failed: ' + res.error);
      showAlert('alert-ota', 'danger', 'Verification failed: ' + res.error);
      return;
    }
    otaVerifiedBlob = new Blob([res.payload], {type: 'application/octet-stream'});
    otaVerifiedSigHex = res.sigHex || '';
    document.getElementById('ota-file-name').textContent = res.displayName;
    document.getElementById('ota-file-format').className = 'tag tag-green';
    document.getElementById('ota-file-build').textContent = (res.bDate || '') + ' ' + (res.bTime || '') + ' (IDF ' + res.idfVer + ')';
    document.getElementById('ota-file-size').textContent = Math.round(res.payload.length / 1024) + ' KB (' + res.payload.length + ' bytes)';
    setIntegrityText('--success', 'Valid BrewLink ESP32 image (Header + XOR + SHA-256' + (otaVerifiedSigHex ? ' + .sig' : '') + ')');
    document.getElementById('btn-ota-upload').disabled = false;
    showAlert('alert-ota', 'success', 'Firmware verified (v' + res.version + '). Ready to flash!');
  } catch (e) {
    document.getElementById('ota-file-format').textContent = 'ERROR';
    document.getElementById('ota-file-format').className = 'tag tag-danger';
    setIntegrityText('--danger', 'Error: ' + e.message);
    showAlert('alert-ota', 'danger', 'File inspection error: ' + e.message);
  }
  document.getElementById('ota-file-input').value = '';
}

function updateOtaStageTrack(state) {
  const track = document.getElementById('ota-stage-track');
  if (!track) return;
  const order = {idle: 0, checking: 0, downloading: 1, uploading: 1, verifying: 2, rebooting: 3};
  const idx = (state in order) ? order[state] : 0;
  const nodes = track.querySelectorAll('.step-node');
  const lines = track.querySelectorAll('.step-line');
  nodes.forEach((n, i) => {
    n.className = 'step-node' + (i < idx ? ' done' : (i === idx ? ' active' : ''));
    if (idx === 0 && i === 0) n.className = 'step-node done';
  });
  lines.forEach((l, i) => { l.className = 'step-line' + (i < idx ? ' done' : ''); });
}

function showGlobalOtaBanner(mode, title, msg, pct) {
  const bar = document.getElementById('ota-global-bar');
  if (!bar) return;
  if (otaGlobalDoneTimer) { clearTimeout(otaGlobalDoneTimer); otaGlobalDoneTimer = null; }
  bar.className = 'ota-global-bar' + (mode === 'done' ? ' done' : (mode === 'err' ? ' err' : ''));
  document.getElementById('ota-global-title').textContent = title;
  document.getElementById('ota-global-msg').textContent = msg;
  const pctEl = document.getElementById('ota-global-pct');
  const pWrap = document.getElementById('ota-global-prog-wrap');
  if (mode === 'active') {
    pctEl.textContent = (pct || 0) + '%';
    document.getElementById('ota-global-progress').style.width = (pct || 0) + '%';
    pWrap.style.display = 'block';
  } else {
    pctEl.textContent = '';
    pWrap.style.display = 'none';
    otaGlobalDoneTimer = setTimeout(() => { bar.style.display = 'none'; otaGlobalDoneTimer = null; }, 9000);
  }
  bar.style.display = 'block';
}

function syncOtaModalSecurityState() {
  const modal = document.getElementById('ota-confirm-modal');
  if (!modal || !modal.classList.contains('open')) return;
  const boilBox = document.getElementById('ota-modal-boiler-warn');
  const btnConfirm = document.getElementById('btn-ota-modal-confirm');
  const foot = document.getElementById('ota-modal-foot');
  if (otaBoilerActive) {
    boilBox.textContent = 'Grainfather G30 boiler is actively heating or running a recipe (' + otaBoilerTempC.toFixed(1) + ' °C). Firmware will stage safely in the background WITHOUT auto-rebooting until you reboot manually after brewing.';
    boilBox.style.display = 'block';
    btnConfirm.textContent = 'Stage Update in Background (No Auto-Reboot)';
    foot.textContent = 'Download, verification, and flashing run in the background without interrupting your active brew session.';
  } else {
    boilBox.style.display = 'none';
    btnConfirm.textContent = 'Update in Background & Reboot';
    foot.textContent = 'The ESP32 will download, verify, and flash the firmware in the background, then reboot automatically once verified. You can keep using other tabs or close this page.';
  }
  btnConfirm.disabled = false;
}

function applyOtaStatusUI(d) {
  if (!d) return;
  if (typeof d.gateway_reachable === 'boolean') otaGatewayHasInternet = d.gateway_reachable;
  otaBoilerActive = !!d.boiler_active;
  otaBoilerTempC = typeof d.boiler_temp_c === 'number' ? d.boiler_temp_c : 0;
  if (d.running_partition) otaRunningPart = d.running_partition;

  const ovState = document.getElementById('ov-ota-state');
  if (ovState) {
    const st = d.state || 'idle';
    if (st === 'downloading' || st === 'uploading' || st === 'verifying') {
      ovState.textContent = 'Updating (' + (d.progress_pct || 0) + '%)';
      ovState.style.color = 'var(--accent-bright)';
    } else if (st === 'rebooting') {
      ovState.textContent = 'Rebooting';
      ovState.style.color = 'var(--accent-bright)';
    } else if (st === 'error') {
      ovState.textContent = 'Error';
      ovState.style.color = 'var(--danger)';
    } else if (d.reboot_deferred) {
      ovState.textContent = 'Staged';
      ovState.style.color = 'var(--success)';
    } else {
      ovState.textContent = 'Ready';
      ovState.style.color = 'var(--success)';
    }
  }
  const stg = document.getElementById('ota-staged-banner');
  if (stg) {
    if (d.reboot_deferred && d.state === 'idle') {
      document.getElementById('ota-staged-msg').textContent = d.message || 'Verified firmware staged on inactive slot.';
      stg.style.display = 'block';
    } else { stg.style.display = 'none'; }
  }
  if (d.current_version) {
    document.getElementById('ota-cur-ver').textContent = 'v' + d.current_version;
    document.getElementById('header-version-tag').textContent = 'v' + d.current_version;
    document.getElementById('ov-fw-ver').textContent = 'v' + d.current_version;
  }
  if (d.running_partition) {
    document.getElementById('ota-cur-part').textContent = d.running_partition;
    document.getElementById('ov-fw-part').textContent = d.running_partition;
  }
  if (d.target_partition) document.getElementById('ota-next-part').textContent = d.target_partition;
  const sb = document.getElementById('ota-state-badge');
  sb.textContent = (d.state || 'idle').toUpperCase();
  const active = (d.state === 'downloading' || d.state === 'uploading' || d.state === 'verifying' || d.state === 'rebooting');
  otaActiveBackground = active;
  sb.className = 'tag ' + (d.state === 'error' ? 'tag-danger' : (active || d.state === 'checking' ? 'tag-blue' : 'tag-green'));
  updateOtaStageTrack(d.state || 'idle');

  const pWrap = document.getElementById('ota-progress-wrap');
  const gBar = document.getElementById('ota-global-bar');
  if (active) {
    pWrap.style.display = 'block';
    document.getElementById('ota-progress-bar').style.width = (d.progress_pct || 0) + '%';
    document.getElementById('ota-progress-pct').textContent = (d.progress_pct || 0) + '%';
    document.getElementById('ota-progress-msg').textContent = d.message || 'Updating...';
    showGlobalOtaBanner('active', 'Background Firmware Update:', d.message || 'Updating...', d.progress_pct || 0);
    if (!otaPollTimer) {
      const tVer = (d.latest_release && d.latest_release.version) ? d.latest_release.version : '';
      startOtaPollAndReconnect(tVer);
    }
  } else if (d.state === 'idle') {
    pWrap.style.display = 'none';
    if (gBar && !otaGlobalDoneTimer) gBar.style.display = 'none';
    const btnInst = document.getElementById('btn-ota-install');
    if (btnInst) btnInst.disabled = false;
  } else if (d.state === 'error') {
    pWrap.style.display = 'none';
    const btnInst = document.getElementById('btn-ota-install');
    if (btnInst) btnInst.disabled = false;
  }
  if (d.latest_release && d.latest_release.tag_name) renderReleaseBox(d.latest_release, d.current_version);
  syncOtaModalSecurityState();
}

async function fetchOtaStatus() {
  try { const res = await fetch('/api/ota/status', {cache: 'no-store'}); if (res.ok) applyOtaStatusUI(await res.json()); } catch (e) {}
}

function renderReleaseBox(rel, curVer) {
  otaLatestRelease = rel;
  const box = document.getElementById('ota-release-box'); box.style.display = 'block';
  const relVer = rel.version || String(rel.tag_name || '').replace(/^v/i, '');
  const isNew = rel.update_available || (curVer && compareSemVer(relVer, curVer) > 0);
  document.getElementById('ota-rel-title').textContent = (rel.release_name || rel.tag_name) + ' (v' + relVer + ')';
  const badge = document.getElementById('ota-rel-badge');
  badge.textContent = isNew ? 'Update Available' : (rel.prerelease ? 'Pre-release' : 'Up to Date');
  badge.className = 'tag ' + (isNew ? 'tag-blue' : 'tag-green');
  const lnk = document.getElementById('ota-rel-link');
  lnk.href = isSafeGitHubUrl(rel.html_url) ? rel.html_url : 'https://github.com/JakeMannen/BrewLink/releases';
  const sz = rel.asset_size ? (' (' + Math.round(rel.asset_size / 1024) + ' KB)') : '';
  document.getElementById('ota-rel-meta').textContent = 'Asset: ' + (rel.asset_name || 'None found') + sz + (rel.published_at ? ' | Published: ' + rel.published_at.slice(0, 10) : '');
  const notes = document.getElementById('ota-rel-notes');
  if (rel.notes) { notes.textContent = rel.notes; notes.style.display = 'block'; } else { notes.style.display = 'none'; }
  const btnInst = document.getElementById('btn-ota-install');
  const btnDl = document.getElementById('btn-ota-dl-local');
  if (isSafeGitHubUrl(rel.download_url)) {
    btnInst.style.display = otaGatewayHasInternet ? 'inline-flex' : 'none';
    btnInst.textContent = isNew ? ('Update to v' + relVer + ' (Background)') : ('Reinstall v' + relVer);
    btnDl.href = rel.download_url; btnDl.style.display = 'inline-flex';
  } else { btnInst.style.display = 'none'; btnDl.style.display = 'none'; }
}

function openOtaConfirmModal(rel, curVer, isReinstall) {
  if (!rel || !isSafeGitHubUrl(rel.download_url)) return;
  const relVer = rel.version || String(rel.tag_name || '').replace(/^v/i, '');
  const cur = String(curVer || document.getElementById('ota-cur-ver').textContent || '').replace(/^v/i, '');
  document.getElementById('ota-modal-title').textContent = isReinstall ? 'Confirm Firmware Reinstall' : 'New Firmware Available';
  document.getElementById('ota-modal-ver-badge').textContent = (cur ? ('v' + cur + ' -> ') : '') + 'v' + relVer;
  document.getElementById('ota-modal-summary').textContent = isReinstall
    ? ('Reinstall BrewLink v' + relVer + ' directly onto the gateway in the background?')
    : ('A newer BrewLink firmware (v' + relVer + ') is available. Start updating in the background now?');
  const sz = rel.asset_size ? (' (' + Math.round(rel.asset_size / 1024) + ' KB)') : '';
  document.getElementById('ota-modal-meta').textContent = 'Asset: ' + (rel.asset_name || 'firmware.bin') + sz + (rel.published_at ? ' | Published: ' + rel.published_at.slice(0, 10) : '');
  const nEl = document.getElementById('ota-modal-notes');
  if (rel.notes) { nEl.textContent = rel.notes; nEl.style.display = 'block'; } else { nEl.style.display = 'none'; }
  const warnEl = document.getElementById('ota-modal-ble-warn');
  const bleCnt = Math.max(gBleConnectedCount, gG30Connected ? 1 : 0);
  if (bleCnt > 0 && !otaBoilerActive) {
    warnEl.textContent = bleCnt + ' Bluetooth equipment device(s) currently connected. Download & flashing run in the background, and the automatic reboot at completion will briefly interrupt BLE/MQTT (~10s).';
    warnEl.style.display = 'block';
  } else { warnEl.style.display = 'none'; }
  document.getElementById('ota-confirm-modal').classList.add('open');
  syncOtaModalSecurityState();
  if (otaModalPollTimer) clearInterval(otaModalPollTimer);
  otaModalPollTimer = setInterval(fetchOtaStatus, 1500);
}

function closeOtaConfirmModal() {
  document.getElementById('ota-confirm-modal').classList.remove('open');
  if (otaModalPollTimer) { clearInterval(otaModalPollTimer); otaModalPollTimer = null; }
}

function promptRemoteReleaseConfirm() {
  if (!otaLatestRelease || !isSafeGitHubUrl(otaLatestRelease.download_url)) return;
  const curVer = document.getElementById('ota-cur-ver').textContent.replace(/^v/i, '');
  const relVer = otaLatestRelease.version || String(otaLatestRelease.tag_name || '').replace(/^v/i, '');
  const isNew = otaLatestRelease.update_available || (curVer && compareSemVer(relVer, curVer) > 0);
  openOtaConfirmModal(otaLatestRelease, curVer, !isNew);
}

function confirmAndInstallRemoteRelease() {
  closeOtaConfirmModal();
  installRemoteRelease();
}

async function waitForGatewayCheckResult(prevSeq) {
  for (let i = 0; i < 50; i++) {
    await new Promise(r => setTimeout(r, 600));
    const r = await fetch('/api/ota/status', {cache: 'no-store'});
    if (!r.ok) continue;
    const st = await r.json();
    if (st.state !== 'checking' || (prevSeq !== undefined && st.check_seq > prevSeq)) return st;
  }
  throw new Error('Timed out waiting for gateway release check');
}

async function checkFirmwareRelease() {
  const btn = document.getElementById('btn-ota-check');
  btn.disabled = true; btn.textContent = 'Checking...';
  showAlert('alert-ota', 'info', 'Checking JakeMannen/BrewLink releases via ESP32 gateway...');
  let espErr = '';
  try {
    try {
      const res = await fetch('/api/ota/check', {method: 'POST', headers: BL_REQ_HDR});
      const d = await res.json();
      if (res.status === 409 || res.status === 429) {
        applyOtaStatusUI(d);
        showAlert('alert-ota', 'info', d.error || 'Please wait before checking again.');
        return;
      }
      if (res.ok && d.status === 'ok') {
        const st = (d.state === 'checking') ? (await waitForGatewayCheckResult(d.check_seq)) : d;
        if (st && st.gateway_reachable && st.state !== 'error' && st.latest_release && st.latest_release.tag_name) {
          otaGatewayHasInternet = true;
          applyOtaStatusUI(st);
          const r = st.latest_release;
          if (r.update_available && isSafeGitHubUrl(r.download_url)) {
            showAlert('alert-ota', 'success', 'New release v' + r.version + ' available! Confirm to update in background.');
            openOtaConfirmModal(r, st.current_version, false);
          } else {
            showAlert('alert-ota', 'info', 'Up to date (latest: v' + r.version + ').');
          }
          return;
        }
        espErr = (st && (st.last_error || st.message)) || 'Gateway could not reach GitHub';
      } else {
        espErr = (d && d.error) || ('Gateway check HTTP ' + res.status);
      }
    } catch (e) { espErr = e.message || 'Gateway unreachable'; }
    otaGatewayHasInternet = false;
    const ghRes = await fetch('https://api.github.com/repos/JakeMannen/BrewLink/releases/latest', {headers: {'Accept': 'application/vnd.github+json'}});
    if (!ghRes.ok) throw new Error('GitHub API HTTP ' + ghRes.status);
    const gh = await ghRes.json();
    const assets = gh.assets || [];
    const fwAsset = assets.find(a => a.name.endsWith('-firmware.bin')) || assets.find(a => a.name.endsWith('-factory.bin'));
    const curVer = document.getElementById('ota-cur-ver').textContent.replace(/^v/i, '');
    const relVer = String(gh.tag_name || '').replace(/^v/i, '');
    const safeDl = (fwAsset && isSafeGitHubUrl(fwAsset.browser_download_url)) ? fwAsset.browser_download_url : '';
    const safeHtml = isSafeGitHubUrl(gh.html_url) ? gh.html_url : 'https://github.com/JakeMannen/BrewLink/releases';
    renderReleaseBox({
      tag_name: gh.tag_name, version: relVer, release_name: gh.name || gh.tag_name,
      published_at: gh.published_at, html_url: safeHtml,
      asset_name: fwAsset ? fwAsset.name : '', download_url: safeDl,
      asset_size: fwAsset ? fwAsset.size : 0, notes: (gh.body || '').slice(0, 500), prerelease: !!gh.prerelease
    }, curVer);
    showAlert('alert-ota', 'info', 'Gateway check failed (' + espErr + '). Checked via browser — download the release asset below and upload it manually.');
  } catch (err) { showAlert('alert-ota', 'danger', 'Release check failed: ' + err.message); }
  finally { btn.disabled = false; btn.textContent = 'Check for New Release'; }
}

function startOtaPollAndReconnect(targetVer) {
  if (otaPollTimer) clearInterval(otaPollTimer);
  let offlineSeen = false, ticks = 0;
  const initPart = otaRunningPart;
  otaPollTimer = setInterval(async () => {
    ticks++;
    try {
      const r = await fetch('/api/ota/status', {cache: 'no-store'});
      if (r.ok) {
        const st = await r.json();
        applyOtaStatusUI(st);
        if (st.state === 'idle' && st.reboot_deferred) {
          clearInterval(otaPollTimer); otaPollTimer = null;
          const defMsg = st.message || 'Firmware verified & staged safely (auto-reboot deferred while G30 is active).';
          showAlert('alert-ota', 'success', defMsg);
          showGlobalOtaBanner('done', 'Firmware Staged (Reboot Deferred):', defMsg, 100);
          return;
        }
        if (offlineSeen || (initPart && st.running_partition && st.running_partition !== initPart && st.state === 'idle')) {
          clearInterval(otaPollTimer); otaPollTimer = null;
          const okMsg = 'Gateway rebooted onto BrewLink v' + st.current_version + ' (' + st.running_partition + ')!';
          showAlert('alert-ota', 'success', okMsg);
          showGlobalOtaBanner('done', 'Firmware Update Complete:', okMsg, 100);
          fetchStatus();
          return;
        }
        if (st.state === 'error') {
          clearInterval(otaPollTimer); otaPollTimer = null;
          const errMsg = st.last_error || 'OTA update failed';
          showAlert('alert-ota', 'danger', errMsg);
          showGlobalOtaBanner('err', 'Firmware Update Failed:', errMsg, 0);
          return;
        }
      }
    } catch (e) {
      offlineSeen = true;
      const rMsg = 'Rebooting gateway... waiting for reconnect...';
      document.getElementById('ota-progress-msg').textContent = rMsg;
      showGlobalOtaBanner('active', 'Background Firmware Update:', rMsg, 100);
    }
    if (ticks > 150) { clearInterval(otaPollTimer); otaPollTimer = null; showAlert('alert-ota', 'info', 'Still updating/rebooting — reload this page shortly.'); }
  }, 2000);
}

async function installRemoteRelease() {
  if (!otaLatestRelease || !isSafeGitHubUrl(otaLatestRelease.download_url)) return;
  const btn = document.getElementById('btn-ota-install'); if (btn) btn.disabled = true;
  showAlert('alert-ota', 'info', 'Starting background OTA update to v' + otaLatestRelease.version + '...');
  try {
    const res = await fetch('/api/ota/update', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({})});
    const d = await res.json();
    if (!res.ok || d.status !== 'ok') { showAlert('alert-ota', 'danger', d.error || 'Failed to start OTA update'); if (btn) btn.disabled = false; return; }
    applyOtaStatusUI(d);
    showAlert('alert-ota', 'success', 'Background update started for v' + otaLatestRelease.version + '! You can switch tabs or close this page.');
    startOtaPollAndReconnect(otaLatestRelease.version);
  } catch (e) { showAlert('alert-ota', 'danger', 'Error: ' + e); if (btn) btn.disabled = false; }
}

function uploadVerifiedFirmware() {
  if (!otaVerifiedBlob) return;
  const btn = document.getElementById('btn-ota-upload'); btn.disabled = true;
  const pWrap = document.getElementById('ota-progress-wrap'); pWrap.style.display = 'block';
  document.getElementById('ota-progress-bar').style.width = '0%';
  document.getElementById('ota-progress-pct').textContent = '0%';
  document.getElementById('ota-progress-msg').textContent = 'Uploading & flashing firmware to ESP32...';
  showAlert('alert-ota', 'info', 'Uploading verified firmware... Do not power off the gateway.');
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/api/ota/upload', true);
  xhr.setRequestHeader('Content-Type', 'application/octet-stream');
  xhr.setRequestHeader('X-BrewLink-Req', '1');
  if (otaVerifiedSigHex) xhr.setRequestHeader('X-Firmware-Signature', otaVerifiedSigHex);
  xhr.upload.onprogress = e => {
    if (e.lengthComputable) {
      const pct = Math.min(95, Math.round((e.loaded * 95) / e.total));
      document.getElementById('ota-progress-bar').style.width = pct + '%';
      document.getElementById('ota-progress-pct').textContent = pct + '%';
    }
  };
  xhr.onload = () => {
    try {
      const d = JSON.parse(xhr.responseText || '{}');
      if (xhr.status >= 200 && xhr.status < 300 && d.status === 'ok') {
        document.getElementById('ota-progress-bar').style.width = '100%';
        document.getElementById('ota-progress-pct').textContent = '100%';
        document.getElementById('ota-progress-msg').textContent = d.message || 'Verified! Rebooting...';
        showAlert('alert-ota', 'success', 'Firmware flashed & verified! Rebooting gateway...');
        startOtaPollAndReconnect(d.uploaded_version || '');
      } else {
        pWrap.style.display = 'none'; btn.disabled = false;
        showAlert('alert-ota', 'danger', d.error || ('Upload rejected (HTTP ' + xhr.status + ')'));
      }
    } catch (err) { pWrap.style.display = 'none'; btn.disabled = false; showAlert('alert-ota', 'danger', 'Upload response error: ' + err); }
  };
  xhr.onerror = () => { pWrap.style.display = 'none'; btn.disabled = false; showAlert('alert-ota', 'danger', 'Network connection interrupted during upload.'); };
  xhr.send(otaVerifiedBlob);
}

/* Status LED Configuration & Live Preview */
const LED_SAFE_GPIOS_DEFAULT = [2, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33];
const LED_STRAPPING_GPIOS = new Set([2, 5, 12, 15]);
const LED_STATE_LABELS = {
  error: 'Critical Error',
  ota_updating: 'Firmware OTA Updating',
  boot_hold: 'BOOT Button Held',
  pairing: 'Client Pairing / OTA Unlock',
  ble_pairing: 'BLE Scanning / Connecting',
  interaction_required: 'Equipment Prompt Required',
  wifi_setup_ap: 'Wi-Fi Setup SoftAP',
  wifi_connecting: 'Wi-Fi Connecting',
  mqtt_degraded: 'MQTT Broker Offline',
  connected_active: 'Connected (BLE Active)',
  connected_idle: 'Connected Wi-Fi (Idle)',
  booting: 'Booting'
};
const LED_MODE_LABELS = {
  disabled: 'Disabled',
  onboard: 'Onboard Single-Color',
  rgb_pwm: 'External 4-Pin RGB (PWM)',
  ws2812: 'External WS2812 / NeoPixel'
};
let gLedFormLoaded = false;

function populateLedGpioSelects(gpios) {
  const list = (Array.isArray(gpios) && gpios.length > 0) ? gpios : LED_SAFE_GPIOS_DEFAULT;
  const ids = ['led-pin-onboard', 'led-pin-r', 'led-pin-g', 'led-pin-b', 'led-pin-ws2812'];
  ids.forEach(id => {
    const sel = document.getElementById(id);
    if (!sel || sel.options.length === list.length) return;
    const prev = sel.value;
    sel.innerHTML = '';
    list.forEach(pin => {
      const opt = document.createElement('option');
      opt.value = String(pin);
      let lbl = 'GPIO ' + pin;
      if (pin === 13) lbl += ' (HUZZAH32 LED)';
      else if (pin === 2) lbl += ' (DevKitC LED / strapping)';
      else if (LED_STRAPPING_GPIOS.has(pin)) lbl += ' (strapping)';
      opt.textContent = lbl;
      sel.appendChild(opt);
    });
    if (prev) sel.value = prev;
  });
}

function updateLedOverview(led) {
  if (!led) return;
  const rgb = Array.isArray(led.rgb) && led.rgb.length === 3 ? led.rgb : [0, 0, 0];
  const color = 'rgb(' + rgb[0] + ',' + rgb[1] + ',' + rgb[2] + ')';
  const lit = (rgb[0] + rgb[1] + rgb[2]) > 0 && led.mode !== 'disabled';

  const ovDot = document.getElementById('ov-led-dot');
  const ovTxt = document.getElementById('ov-led-text');
  if (ovDot) {
    ovDot.style.background = lit ? color : '#27303d';
    ovDot.style.boxShadow = lit ? ('0 0 8px ' + color) : 'none';
  }
  if (ovTxt) {
    ovTxt.textContent = led.mode === 'disabled' ? 'Disabled' : (LED_STATE_LABELS[led.state] || led.state || '--');
  }

  const orb = document.getElementById('led-live-orb');
  const stTxt = document.getElementById('led-live-state-text');
  const stBadge = document.getElementById('led-live-state-badge');
  if (orb) {
    orb.style.background = lit ? color : '#1e2530';
    orb.style.boxShadow = lit ? ('0 0 16px ' + color) : 'none';
  }
  if (stTxt) stTxt.textContent = LED_STATE_LABELS[led.state] || led.state || '--';
  if (stBadge) stBadge.textContent = (led.state || '--').toUpperCase().replace(/_/g, ' ');
}

function applyLedFormVisibility() {
  const mode = document.getElementById('led-mode').value;
  document.getElementById('led-sec-onboard').style.display = (mode === 'onboard') ? 'grid' : 'none';
  document.getElementById('led-sec-rgb-pwm').style.display = (mode === 'rgb_pwm') ? 'block' : 'none';
  document.getElementById('led-sec-ws2812').style.display  = (mode === 'ws2812')  ? 'grid' : 'none';
}

function applyLedPreset(preset) {
  populateLedGpioSelects(LED_SAFE_GPIOS_DEFAULT);
  const modeEl = document.getElementById('led-mode');
  if (preset === 'huzzah32') {
    modeEl.value = 'onboard';
    document.getElementById('led-pin-onboard').value = '13';
    document.getElementById('led-onboard-polarity').value = '0';
  } else if (preset === 'devkitc') {
    modeEl.value = 'onboard';
    document.getElementById('led-pin-onboard').value = '2';
    document.getElementById('led-onboard-polarity').value = '0';
  } else if (preset === 'rgb_pwm') {
    modeEl.value = 'rgb_pwm';
    document.getElementById('led-pin-r').value = '25';
    document.getElementById('led-pin-g').value = '26';
    document.getElementById('led-pin-b').value = '27';
    document.getElementById('led-rgb-polarity').value = '0';
  } else if (preset === 'ws2812') {
    modeEl.value = 'ws2812';
    document.getElementById('led-pin-ws2812').value = '14';
    document.getElementById('led-color-order').value = 'grb';
  } else if (preset === 'disabled') {
    modeEl.value = 'disabled';
  }
  applyLedFormVisibility();
  showAlert('alert-led', 'info', 'Preset loaded — click "Save & Apply LED Config" to activate.');
}

async function fetchLedConfig(forcePopulate) {
  try {
    const res = await fetch('/api/led', {cache: 'no-store'});
    if (!res.ok) return;
    const d = await res.json();
    populateLedGpioSelects(d.safe_gpios);
    updateLedOverview(d);

    const sumEl = document.getElementById('led-live-mode-summary');
    if (sumEl) {
      let pinDesc = '';
      if (d.mode === 'onboard') pinDesc = ' · GPIO ' + d.pin_onboard + (d.active_low ? ' (active-low)' : ' (active-high)');
      else if (d.mode === 'rgb_pwm') pinDesc = ' · R=' + d.pin_r + ' G=' + d.pin_g + ' B=' + d.pin_b + (d.active_low ? ' (CA)' : ' (CC)');
      else if (d.mode === 'ws2812') pinDesc = ' · GPIO ' + d.pin_ws2812 + ' (' + String(d.color_order || 'grb').toUpperCase() + ')';
      sumEl.textContent = 'Mode: ' + (LED_MODE_LABELS[d.mode] || d.mode) + pinDesc + ' · Brightness ' + d.brightness_pct + '%';
    }

    if (forcePopulate || !gLedFormLoaded) {
      document.getElementById('led-mode').value = d.mode || 'onboard';
      document.getElementById('led-pin-onboard').value = String(d.pin_onboard);
      document.getElementById('led-pin-r').value = String(d.pin_r);
      document.getElementById('led-pin-g').value = String(d.pin_g);
      document.getElementById('led-pin-b').value = String(d.pin_b);
      document.getElementById('led-pin-ws2812').value = String(d.pin_ws2812);
      document.getElementById('led-onboard-polarity').value = d.active_low ? '1' : '0';
      document.getElementById('led-rgb-polarity').value = d.active_low ? '1' : '0';
      document.getElementById('led-color-order').value = d.color_order || 'grb';
      document.getElementById('led-brightness').value = String(d.brightness_pct);
      document.getElementById('led-brightness-val').textContent = d.brightness_pct + '%';
      applyLedFormVisibility();
      gLedFormLoaded = true;
    }
  } catch (e) { console.error(e); }
}

async function saveLedConfig() {
  const mode = document.getElementById('led-mode').value;
  const pinR = parseInt(document.getElementById('led-pin-r').value, 10);
  const pinG = parseInt(document.getElementById('led-pin-g').value, 10);
  const pinB = parseInt(document.getElementById('led-pin-b').value, 10);
  if (mode === 'rgb_pwm' && (pinR === pinG || pinR === pinB || pinG === pinB)) {
    showAlert('alert-led', 'danger', 'Red, Green, and Blue GPIOs must be three distinct pins.');
    return;
  }

  const activeLow = (mode === 'rgb_pwm')
    ? (document.getElementById('led-rgb-polarity').value === '1')
    : (document.getElementById('led-onboard-polarity').value === '1');

  const payload = {
    mode: mode,
    pin_onboard: parseInt(document.getElementById('led-pin-onboard').value, 10),
    pin_r: pinR,
    pin_g: pinG,
    pin_b: pinB,
    pin_ws2812: parseInt(document.getElementById('led-pin-ws2812').value, 10),
    active_low: activeLow,
    color_order: document.getElementById('led-color-order').value,
    brightness_pct: parseInt(document.getElementById('led-brightness').value, 10)
  };

  const btn = document.getElementById('btn-save-led');
  if (btn) btn.disabled = true;
  try {
    const res = await fetch('/api/led', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify(payload)});
    const d = await res.json();
    if (!res.ok || d.status !== 'ok') {
      showAlert('alert-led', 'danger', d.error || 'Failed to save LED settings');
      return;
    }
    gLedFormLoaded = false;
    await fetchLedConfig(true);
    showAlert('alert-led', 'success', d.message || 'LED settings saved and applied!');
  } catch (e) {
    showAlert('alert-led', 'danger', 'Error saving LED settings: ' + e);
  } finally {
    if (btn) btn.disabled = false;
  }
}

async function testLedIdentify() {
  try {
    const res = await fetch('/api/led/test', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify({})});
    const d = await res.json();
    if (res.ok && d.status === 'ok') {
      showAlert('alert-led', 'info', d.message || 'Running 4s R->G->B->W identify sequence...');
    } else {
      showAlert('alert-led', 'danger', d.error || 'Failed to trigger LED test');
    }
  } catch (e) { showAlert('alert-led', 'danger', 'LED test error: ' + e); }
}

async function testLedColor(r, g, b) {
  try {
    const res = await fetch('/api/led/test', {
      method: 'POST',
      headers: BL_JSON_HDR,
      body: JSON.stringify({r: r, g: g, b: b, duration_ms: 3000})
    });
    const d = await res.json();
    if (res.ok && d.status === 'ok') {
      showAlert('alert-led', 'info', 'Previewing RGB(' + r + ', ' + g + ', ' + b + ') for 3 seconds...');
    } else {
      showAlert('alert-led', 'danger', d.error || 'Failed to preview LED color');
    }
  } catch (e) { showAlert('alert-led', 'danger', 'LED preview error: ' + e); }
}

/* Physical Pairing / Setup Button Configuration */
const BTN_SAFE_GPIOS_DEFAULT = [0, 2, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39];
const BTN_INPUT_ONLY_GPIOS = new Set([34, 35, 36, 39]);
let gBtnFormLoaded = false;

function populateButtonGpioSelect(gpios) {
  const sel = document.getElementById('btn-pin');
  if (!sel) return;
  const list = (Array.isArray(gpios) && gpios.length > 0) ? gpios : BTN_SAFE_GPIOS_DEFAULT;
  if (sel.options.length === list.length + 1) return;
  const prev = sel.value;
  sel.innerHTML = '';
  const disOpt = document.createElement('option');
  disOpt.value = '-1';
  disOpt.textContent = 'Disabled (No physical button)';
  sel.appendChild(disOpt);
  list.forEach(pin => {
    const opt = document.createElement('option');
    opt.value = String(pin);
    let lbl = 'GPIO ' + pin;
    if (pin === 0) lbl += ' (Onboard BOOT — strapping)';
    else if (pin === 32 || pin === 33) lbl += ' (Recommended external)';
    else if (BTN_INPUT_ONLY_GPIOS.has(pin)) lbl += ' (input-only, ext. 10k pull)';
    else if (LED_STRAPPING_GPIOS.has(pin)) lbl += ' (strapping)';
    opt.textContent = lbl;
    sel.appendChild(opt);
  });
  if (prev !== '') sel.value = prev;
}

function updateButtonPullHint() {
  const pin = parseInt(document.getElementById('btn-pin').value, 10);
  const pullSel = document.getElementById('btn-pull');
  const note = document.getElementById('btn-pull-note');
  if (!pullSel || !note) return;
  if (pin < 0) {
    pullSel.disabled = true;
    note.textContent = 'Physical button monitoring is disabled. Pairing and OTA unlock can still be started from the Web UI.';
  } else if (BTN_INPUT_ONLY_GPIOS.has(pin)) {
    pullSel.value = '0';
    pullSel.disabled = true;
    note.textContent = 'GPIO ' + pin + ' is input-only on ESP32 and has NO internal pull-up/pull-down — wire an external 10 kΩ pull resistor.';
  } else if (pin === 0) {
    pullSel.disabled = false;
    note.textContent = 'GPIO 0 is the onboard BOOT strapping pin. Fine for a DevKitC onboard button, but avoid long external enclosure wires that could trigger download mode on reset.';
  } else {
    pullSel.disabled = false;
    note.textContent = 'GPIO ' + pin + ' supports internal pull-up/pull-down (connect a momentary switch directly between GPIO ' + pin + ' and GND for Active-Low).';
  }
}

function applyButtonPreset(preset) {
  populateButtonGpioSelect(BTN_SAFE_GPIOS_DEFAULT);
  if (preset === 'ext32') {
    document.getElementById('btn-pin').value = '32';
    document.getElementById('btn-polarity').value = '1';
    document.getElementById('btn-pull').value = '1';
  } else if (preset === 'ext33') {
    document.getElementById('btn-pin').value = '33';
    document.getElementById('btn-polarity').value = '1';
    document.getElementById('btn-pull').value = '1';
  } else if (preset === 'ext34') {
    document.getElementById('btn-pin').value = '34';
    document.getElementById('btn-polarity').value = '1';
    document.getElementById('btn-pull').value = '0';
  } else if (preset === 'boot0') {
    document.getElementById('btn-pin').value = '0';
    document.getElementById('btn-polarity').value = '1';
    document.getElementById('btn-pull').value = '1';
  } else if (preset === 'disabled') {
    document.getElementById('btn-pin').value = '-1';
  }
  updateButtonPullHint();
  showAlert('alert-btn', 'info', 'Preset loaded — click "Save & Apply Button Config" to activate.');
}

async function fetchButtonConfig(forcePopulate) {
  try {
    const res = await fetch('/api/button', {cache: 'no-store'});
    if (!res.ok) return;
    const d = await res.json();
    populateButtonGpioSelect(d.safe_gpios);

    const badge = document.getElementById('btn-live-badge');
    if (badge) {
      if (d.pin < 0) {
        badge.className = 'tag tag-muted';
        badge.textContent = 'DISABLED';
      } else {
        badge.className = d.held ? 'tag tag-blue' : 'tag tag-green';
        badge.textContent = 'GPIO ' + d.pin + (d.held ? ' · HELD' : '');
      }
    }

    if (forcePopulate || !gBtnFormLoaded) {
      document.getElementById('btn-pin').value = String(d.pin);
      document.getElementById('btn-polarity').value = d.active_low ? '1' : '0';
      document.getElementById('btn-pull').value = (d.internal_pull && d.has_internal_pull) ? '1' : '0';
      updateButtonPullHint();
      gBtnFormLoaded = true;
    }
  } catch (e) { console.error(e); }
}

async function saveButtonConfig() {
  const pin = parseInt(document.getElementById('btn-pin').value, 10);
  const payload = {
    pin: pin,
    active_low: document.getElementById('btn-polarity').value === '1',
    internal_pull: (pin >= 0 && !BTN_INPUT_ONLY_GPIOS.has(pin)) ? (document.getElementById('btn-pull').value === '1') : false
  };
  const btn = document.getElementById('btn-save-button');
  if (btn) btn.disabled = true;
  try {
    const res = await fetch('/api/button', {method: 'POST', headers: BL_JSON_HDR, body: JSON.stringify(payload)});
    const d = await res.json();
    if (!res.ok || d.status !== 'ok') {
      showAlert('alert-btn', 'danger', d.error || 'Failed to save button settings');
      return;
    }
    gBtnFormLoaded = false;
    await fetchButtonConfig(true);
    showAlert('alert-btn', 'success', d.message || 'Button GPIO settings saved and applied!');
  } catch (e) {
    showAlert('alert-btn', 'danger', 'Error saving button settings: ' + e);
  } finally {
    if (btn) btn.disabled = false;
  }
}

/* Visibility-Aware & Tab-Aware Polling Scheduler (Minimizes Core 0 HTTP Load) */
const POLL_TASKS = {
  status: {fn: fetchStatus, last: 0, busy: false},
  pair: {fn: fetchPairStatus, last: 0, busy: false},
  ble: {fn: fetchBLEPeers, last: 0, busy: false},
  g30: {fn: fetchG30Status, last: 0, busy: false},
  ota: {fn: fetchOtaStatus, last: 0, busy: false},
  led: {fn: () => fetchLedConfig(false), last: 0, busy: false}
};

function runPoller(key) {
  const t = POLL_TASKS[key];
  if (!t || t.busy) return;
  t.busy = true;
  t.last = Date.now();
  Promise.resolve(t.fn()).finally(() => { t.busy = false; });
}

function triggerTabRefresh(tabId) {
  if (tabId === 'tab-overview') { runPoller('status'); runPoller('ble'); runPoller('g30'); runPoller('pair'); runPoller('ota'); }
  else if (tabId === 'tab-wifi') { runPoller('status'); }
  else if (tabId === 'tab-mqtt') { fetchMQTTConfig(); runPoller('status'); }
  else if (tabId === 'tab-pairing') { runPoller('pair'); }
  else if (tabId === 'tab-ble') { runPoller('ble'); }
  else if (tabId === 'tab-g30') { runPoller('g30'); }
  else if (tabId === 'tab-firmware') { runPoller('ota'); }
  else if (tabId === 'tab-led') { fetchLedConfig(true); fetchButtonConfig(true); }
}

function pollTick() {
  if (document.hidden && !otaActiveBackground) return;
  const now = Date.now();
  if (now - POLL_TASKS.status.last >= 4000) runPoller('status');
  if ((gActiveTab === 'tab-g30' || gActiveTab === 'tab-overview') && now - POLL_TASKS.g30.last >= 1500) runPoller('g30');
  if ((gActiveTab === 'tab-pairing' || gPairWindowOpen) && now - POLL_TASKS.pair.last >= 2000) runPoller('pair');
  else if (gActiveTab === 'tab-overview' && now - POLL_TASKS.pair.last >= 6000) runPoller('pair');
  if ((gActiveTab === 'tab-ble' || gActiveTab === 'tab-overview') && now - POLL_TASKS.ble.last >= 4000) runPoller('ble');
  if ((gActiveTab === 'tab-firmware' || otaActiveBackground) && now - POLL_TASKS.ota.last >= 2500) runPoller('ota');
  else if (gActiveTab === 'tab-overview' && now - POLL_TASKS.ota.last >= 8000) runPoller('ota');
  if (gActiveTab === 'tab-led' && now - POLL_TASKS.led.last >= 1500) runPoller('led');
}

window.onload = () => {
  initSegMeter('ov-heap-meter', 12);
  initSegMeter('g30-power-meter', 10);
  renderOverviewEquipment();
  fetchMQTTConfig();
  triggerTabRefresh(gActiveTab);

  document.addEventListener('keydown', e => { if (e.key === 'Escape') closeOtaConfirmModal(); });
  document.addEventListener('visibilitychange', () => { if (!document.hidden) triggerTabRefresh(gActiveTab); });

  const dz = document.getElementById('ota-drop-zone');
  if (dz) {
    dz.addEventListener('dragover', e => { e.preventDefault(); dz.classList.add('dragover'); });
    dz.addEventListener('dragleave', () => dz.classList.remove('dragover'));
    dz.addEventListener('drop', e => {
      e.preventDefault(); dz.classList.remove('dragover');
      if (e.dataTransfer.files && e.dataTransfer.files[0]) handleOtaFileSelect(e.dataTransfer.files[0]);
    });
  }
  setInterval(pollTick, 500);
};
