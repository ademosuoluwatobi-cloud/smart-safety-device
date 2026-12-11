/**
 * Smart Safety Device: Google Sheets backend (Google Apps Script web app)
 * ------------------------------------------------------------------------
 * The secondary unit posts events + location history here over HTTPS. The app (when hosted on HTTPS)
 * can read them back with a separate read-only key.
 *
 * Keys are stored in Script Properties, never in code or in the app:
 *   DEVICE_KEY  - typed into the secondary unit's settings (write access)
 *   READ_KEY    - typed into the app on the owner's phone (read access)
 * Run setup() once from the editor: it creates the sheets and generates both keys.
 */

const SHEET_EVENTS = 'Events';
const SHEET_TRACK = 'Location history';
const SHEET_STATUS = 'Device status';

const EVENT_HEADERS = ['Event ID', 'Seq', 'Device', 'Date', 'Time', 'Timestamp (UTC)', 'Event type', 'Trigger',
  'Status', 'Response', 'Location source', 'Latitude', 'Longitude', 'Accuracy (m)', 'Map link', 'Band event #',
  'SMS ok', 'SMS total', 'Seconds after alert', 'Band link (dBm)', 'GSM signal (0-31)', 'Band battery (%)',
  'Refers to', 'Note', 'Received by sheet'];
const TRACK_HEADERS = ['Point ID', 'Device', 'Date', 'Time', 'Timestamp (UTC)', 'Latitude', 'Longitude',
  'Accuracy (m)', 'Source', 'Speed (km/h)', 'Satellites', 'Map link'];
const STATUS_HEADERS = ['Device', 'Name', 'Firmware', 'Last seen', 'Band linked', 'Band state', 'Band battery (%)',
  'GSM', 'GSM signal', 'Operator', 'Location source', 'Fresh fix', 'Latitude', 'Longitude', 'Accuracy (m)',
  'Alert active', 'Trigger', 'Wearer', 'Unit battery (%)', 'Safe zone'];   // new columns go at the end so old sheets keep working

function setup() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  [[SHEET_EVENTS, EVENT_HEADERS], [SHEET_TRACK, TRACK_HEADERS], [SHEET_STATUS, STATUS_HEADERS]].forEach(([name, headers]) => {
    const sh = ss.getSheetByName(name) || ss.insertSheet(name);
    sh.getRange(1, 1, 1, headers.length).setValues([headers]).setFontWeight('bold');
    sh.setFrozenRows(1);
  });
  const props = PropertiesService.getScriptProperties();
  if (!props.getProperty('DEVICE_KEY')) props.setProperty('DEVICE_KEY', Utilities.getUuid().replace(/-/g, ''));
  if (!props.getProperty('READ_KEY')) props.setProperty('READ_KEY', Utilities.getUuid().replace(/-/g, ''));
  Logger.log('DEVICE_KEY (secondary unit settings): ' + props.getProperty('DEVICE_KEY'));
  Logger.log('READ_KEY (app on your phone): ' + props.getProperty('READ_KEY'));
}

/**
 * Test without the device: select testUpload in the editor and click Run. It sends the same kind of
 * request the secondary unit sends, with the real DEVICE_KEY. A row with Device = TEST appears in
 * "Device status" (delete it afterwards). If this works, the script and Sheet are fine and the problem
 * is on the unit's side (Wi-Fi, link or key typed there). The log also prints the web app link in use.
 */
function testUpload() {
  const key = PropertiesService.getScriptProperties().getProperty('DEVICE_KEY');
  const body = { key: key, device: { tag: 'TEST', name: 'Test from Apps Script', fw: 'test', t: Math.floor(Date.now() / 1000),
    bandLinked: false, bandState: 'UNKNOWN', bandBattery: null, gsm: '', csq: 99, operator: '', loc: 'NONE', fresh: false,
    lat: '', lon: '', acc: 0, alert: false, trigger: '', owner: '', unitBattery: null, zone: '' }, events: [], track: [] };
  const out = doPost({ postData: { contents: JSON.stringify(body) } });
  Logger.log('Result: ' + out.getContent());
  Logger.log('Web app link of this deployment: ' + (ScriptApp.getService().getUrl() || '(not deployed as a web app yet)'));
}

function json(obj) {
  return ContentService.createTextOutput(JSON.stringify(obj)).setMimeType(ContentService.MimeType.JSON);
}

function localParts(epoch) {
  if (!epoch) return ['', '', ''];
  const d = new Date(epoch * 1000), tz = Session.getScriptTimeZone();
  return [Utilities.formatDate(d, tz, 'yyyy-MM-dd'), Utilities.formatDate(d, tz, 'h:mm:ss a'), d.toISOString()];
}

function mapLink(lat, lon) { return lat == null || lon == null ? '' : 'https://maps.google.com/?q=' + lat + ',' + lon; }

const DANGER_TYPES = ['DANGER_CONFIRMED'];

function doPost(e) {
  let body;
  try { body = JSON.parse(e.postData.contents); } catch (err) { return json({ ok: false, error: 'invalid JSON' }); }
  const key = PropertiesService.getScriptProperties().getProperty('DEVICE_KEY');
  if (!key || body.key !== key) return json({ ok: false, error: 'wrong device key' });

  const lock = LockService.getScriptLock();
  if (!lock.tryLock(20000)) return json({ ok: false, error: 'busy, retry' });
  try {
    const ss = SpreadsheetApp.getActiveSpreadsheet();
    const tag = (body.device && body.device.tag) || 'unknown';
    const added = appendEvents(ss.getSheetByName(SHEET_EVENTS), tag, body.events || []);
    const addedTrack = appendTrack(ss.getSheetByName(SHEET_TRACK), tag, body.track || []);
    if (body.device) updateStatus(ss.getSheetByName(SHEET_STATUS), body.device);
    return json({ ok: true, events: added, track: addedTrack });
  } catch (err) {
    return json({ ok: false, error: String(err).slice(0, 120) });
  } finally {
    lock.releaseLock();
  }
}

function existingIds(sh) {
  const n = sh.getLastRow() - 1;
  if (n <= 0) return new Map();
  const ids = sh.getRange(2, 1, n, 1).getValues();
  const map = new Map();
  ids.forEach((r, i) => map.set(String(r[0]), i + 2));   // id -> row number
  return map;
}

function appendEvents(sh, tag, events) {
  if (!events.length) return 0;
  const ids = existingIds(sh);
  const rows = [], updates = [];
  const now = new Date();
  events.forEach((ev) => {
    if (ids.has(ev.uid)) return;                         // duplicate upload: ignore
    const [date, time, iso] = localParts(ev.t);
    const isDanger = DANGER_TYPES.indexOf(ev.type) >= 0;
    rows.push([ev.uid, ev.seq, tag, date, time, iso, ev.type, ev.src, isDanger ? 'CONFIRMED' : '', '',
      ev.loc, ev.lat, ev.lon, ev.acc || '', mapLink(ev.lat, ev.lon), ev.band || '', ev.smsOk || '', ev.smsTotal || '',
      ev.delay >= 0 ? ev.delay : '', ev.rssi || '', ev.csq === 99 ? '' : ev.csq, ev.bat == null ? '' : ev.bat,
      ev.ref ? tag + '-' + ev.ref : '', ev.note, now]);
    ids.set(ev.uid, -1);
    if (ev.ref) updates.push(ev);                       // follow-ups that change the alert's row
  });
  if (rows.length) sh.getRange(sh.getLastRow() + 1, 1, rows.length, EVENT_HEADERS.length).setValues(rows);
  // Keep each alert row's Status / Response columns current
  if (updates.length) {
    const fresh = existingIds(sh);
    updates.forEach((ev) => {
      const row = fresh.get(tag + '-' + ev.ref);
      if (!row || row < 2) return;
      const statusCell = sh.getRange(row, 9), respCell = sh.getRange(row, 10);
      if (ev.type === 'ALERT_CANCELLED') statusCell.setValue('CANCELLED (false alarm)');
      else if (ev.type === 'ALERT_ACKNOWLEDGED' && statusCell.getValue() === 'CONFIRMED') statusCell.setValue('ACKNOWLEDGED');
      else if (ev.type === 'BOTH_PATHWAYS_CONFIRMED') sh.getRange(row, 8).setValue('BOTH');
      else if (ev.type === 'SMS_SENT' || ev.type === 'SMS_FAILED') {
        if (ev.smsTotal) respCell.setValue('SMS ' + ev.smsOk + '/' + ev.smsTotal + ' after ' + ev.delay + ' s');
        else if (ev.type === 'SMS_FAILED') respCell.setValue('SMS failed: ' + ev.note);
      }
    });
  }
  return rows.length;
}

function appendTrack(sh, tag, points) {
  if (!points.length) return 0;
  const ids = existingIds(sh);
  const rows = [];
  points.forEach((p) => {
    if (ids.has(p.uid)) return;
    const [date, time, iso] = localParts(p.t);
    rows.push([p.uid, tag, date, time, iso, p.lat, p.lon, p.acc || '', p.loc, p.spd, p.sats, mapLink(p.lat, p.lon)]);
    ids.set(p.uid, -1);
  });
  if (rows.length) sh.getRange(sh.getLastRow() + 1, 1, rows.length, TRACK_HEADERS.length).setValues(rows);
  return rows.length;
}

function updateStatus(sh, d) {
  const ids = existingIds(sh);
  const row = [d.tag, d.name, d.fw, d.t ? new Date(d.t * 1000) : new Date(), d.bandLinked, d.bandState, d.bandBattery == null ? '' : d.bandBattery,
    d.gsm, d.csq === 99 ? '' : d.csq, d.operator, d.loc, d.fresh, d.lat, d.lon, d.acc || '', d.alert, d.trigger,
    d.owner || '', d.unitBattery == null ? '' : d.unitBattery, d.zone || ''];
  const r = ids.get(d.tag) || sh.getLastRow() + 1;
  sh.getRange(r, 1, 1, row.length).setValues([row]);
}

/**
 * GET ?key=READ_KEY&after=<event seq>&since=<unix seconds for track>
 * Used by the app when it is hosted on HTTPS (away from the secondary unit).
 */
function doGet(e) {
  const p = e.parameter || {};
  const key = PropertiesService.getScriptProperties().getProperty('READ_KEY');
  if (!key || p.key !== key) return json({ ok: false, error: 'wrong read key' });
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  const after = Number(p.after || 0), since = Number(p.since || 0), limit = Math.min(Number(p.limit || 500), 2000);

  const evSh = ss.getSheetByName(SHEET_EVENTS), trSh = ss.getSheetByName(SHEET_TRACK), stSh = ss.getSheetByName(SHEET_STATUS);
  const rowsOf = (sh, n) => (sh.getLastRow() > 1 ? sh.getRange(2, 1, sh.getLastRow() - 1, n).getValues() : []);
  const events = rowsOf(evSh, EVENT_HEADERS.length)
    .filter((r) => Number(r[1]) > after)
    .slice(-limit)
    .map((r) => ({ uid: r[0], seq: r[1], device: r[2], t: r[5] ? Math.floor(new Date(r[5]).getTime() / 1000) : 0,
      type: r[6], src: r[7], status: r[8], response: r[9], loc: r[10], lat: r[11] === '' ? null : r[11], lon: r[12] === '' ? null : r[12],
      acc: r[13] || 0, band: r[15] || 0, smsOk: r[16] || 0, smsTotal: r[17] || 0, delay: r[18] === '' ? -1 : r[18],
      rssi: r[19] || 0, csq: r[20] === '' ? 99 : r[20], bat: r[21] === '' ? null : r[21], ref: r[22] ? Number(String(r[22]).split('-').pop()) : 0, note: r[23] }));
  const track = rowsOf(trSh, TRACK_HEADERS.length)
    .map((r) => ({ uid: r[0], t: r[4] ? Math.floor(new Date(r[4]).getTime() / 1000) : 0, lat: r[5], lon: r[6], acc: r[7] || 0, loc: r[8], spd: r[9], sats: r[10] }))
    .filter((t) => t.t > since)
    .slice(-limit);
  const st = rowsOf(stSh, STATUS_HEADERS.length).map((r) => {
    const o = {};
    STATUS_HEADERS.forEach((h, i) => (o[h] = r[i]));
    return o;
  });
  return json({ ok: true, status: st, events: events, track: track, serverTime: Math.floor(Date.now() / 1000) });
}
