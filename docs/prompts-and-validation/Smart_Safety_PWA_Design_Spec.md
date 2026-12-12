# Prompt for Google AI Studio (Build mode, Gemini 4 Argon)

Paste everything below the line into the AI Studio Build prompt box.

---

## 1. What to build

Build **Smart Safety**: a mobile-first, installable Progressive Web App (PWA), with a Node.js backend and a PostgreSQL database. It is the monitoring and configuration app for a final-year academic prototype titled "Design and Implementation of a Smart Safety System Using Location Intelligence". The pilot area is Ibadan, Oyo State, Nigeria.

### The hardware this app serves (already built; do not build it)

- **Wearable unit** (ESP32-S3):
  - Has an SOS button, a microphone for shout detection, a vibration sensor and an OLED display.
  - Detects emergencies and sends them to the secondary unit over ESP-NOW.
- **Secondary unit** (ESP32 DevKit V1):
  - Carries a NEO-6 type GPS module, an A9 GSM/GPRS module (the A9 has NO GPS), a 16x2 LCD and a buzzer.
  - Sends the emergency SMS itself, through the A9, with no dependence on this app.
  - When it has internet (Wi-Fi or GPRS), it uploads events, location records and status to this app's backend.

### What the app does

- User registration and sign-in.
- Emergency contacts.
- Safety zones (geofences).
- Live and last-known location on a map.
- Emergency history with notification outcomes.
- Nearby hospitals and police stations.
- Device status.
- Telegram alerts to contacts.
- A short rule-based "location context" attached to each emergency event.

The app is NOT the emergency trigger. It has **no software SOS button**.

## 2. Non-negotiable rules

1. **No AI or machine learning features.** Do not call the Gemini API or any AI model from the app. Do not add chatbots, predictions, risk scores, crime prediction or AI summaries. All location intelligence is the fixed rules in section 7.
2. **No secrets in the client.**
   - API keys, the Telegram bot token, database credentials and signing secrets live only in server environment variables (AI Studio Settings > Secrets).
   - The browser bundle must contain none of them.
   - The map uses OpenStreetMap tiles, which need no key.
3. **Never show fabricated or estimated positions as current.**
   - Show every position with the time it was recorded and its source: "GPS" or "Approximate (cell tower)".
   - When no current fix exists, show "Last known position, recorded 14 min ago" or "No location received yet".
   - Never use sample coordinates, a default city centre or a placeholder pin as if it were the user's position.
4. **Never claim that a notification was delivered unless the service confirmed delivery.**
   - SMS records can only be "sent" (the network accepted the message) or "failed". The device gets no delivery receipt, so never mark an SMS "delivered".
   - Telegram records are "sent" when the Bot API returns `"ok": true`, otherwise "failed". The Bot API gives no delivery receipt, so never mark one "delivered".
   - The UI wording must match: "Sent (accepted by network)", "Sent (accepted by Telegram)", "Failed: <reason>".
5. **Never claim that an emergency service has been contacted.**
   - The system notifies the user's own contacts only.
   - Every alert message and the alert banner must include the sentence: "Emergency services have not been contacted by this system."
6. **Do not fake hardware capabilities.**
   - Show only fields the device actually reports (section 5).
   - The secondary unit does not measure its own battery: show "Not measured", never a number.
   - The wearable battery is shown only when the device reports a value from 0 to 100.
7. **No native Android or iOS app.** The deliverable is a responsive PWA that installs from the browser.
8. **Data privacy.**
   - Every query is scoped to the signed-in user.
   - A user can never read another user's devices, contacts, zones, locations, events or notifications.
9. **Plain, professional wording** in the whole UI: short, factual labels and messages, no marketing language.

## 3. Stack

- **Front end:** React with TypeScript (Vite).
  - Map: Leaflet, with OpenStreetMap tiles and attribution "© OpenStreetMap contributors".
  - PWA: a web app manifest and a service worker that caches the app shell, so the interface opens offline and shows the last loaded data with an "Offline, showing data from <time>" banner.
- **Server:** Node.js with Express, in the same AI Studio project.
- **Database:**
  - Use the **Cloud SQL for PostgreSQL** option in AI Studio ("Add a database"). The design is relational, so do not substitute Firestore.
  - If Cloud SQL is not available in this workspace, stop and tell me instead of switching databases.
- **Authentication:** my own email or phone + password scheme (FR01), not Firebase Auth or Google sign-in.
  - Hash passwords with bcrypt (cost 12).
  - Sessions: signed JWT in an httpOnly, Secure, SameSite=Strict cookie, 7-day expiry.
- **Server secrets (environment variables):**
  - `DATABASE_URL`, `JWT_SECRET`, `DEVICE_KEY_SECRET`
  - `TELEGRAM_BOT_TOKEN`, `TELEGRAM_BOT_USERNAME`
  - optional `GOOGLE_MAPS_SERVER_KEY`
- **Time:**
  - Store all times in UTC (`TIMESTAMPTZ`).
  - Display in West Africa Time (Africa/Lagos) as "9:41 PM, 24 Oct 2026".
  - Units are metres and kilometres.

## 4. Database (PostgreSQL)

Create exactly these nine tables with these columns and constraints. This is the design in the project report, and the names must match.

```sql
CREATE TABLE users (
  user_id        INTEGER GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  full_name      VARCHAR(100) NOT NULL,
  email          VARCHAR(150) NOT NULL UNIQUE,
  phone_number   VARCHAR(20)  NOT NULL UNIQUE,
  password_hash  VARCHAR(255) NOT NULL,
  created_at     TIMESTAMPTZ  NOT NULL DEFAULT now()
);
CREATE TABLE devices (
  device_id          INTEGER GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  user_id            INTEGER NOT NULL REFERENCES users(user_id) ON DELETE CASCADE,
  device_name        VARCHAR(60) NOT NULL,
  device_type        VARCHAR(20) NOT NULL CHECK (device_type IN ('wearable','secondary')),
  device_identifier  VARCHAR(32) NOT NULL UNIQUE,
  status             VARCHAR(20) NOT NULL DEFAULT 'active',
  registered_at      TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE TABLE emergency_contacts (
  contact_id           INTEGER GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  user_id              INTEGER NOT NULL REFERENCES users(user_id) ON DELETE CASCADE,
  name                 VARCHAR(100) NOT NULL,
  phone_number         VARCHAR(20)  NOT NULL,
  relationship         VARCHAR(50),
  telegram_identifier  VARCHAR(50),
  priority             SMALLINT NOT NULL DEFAULT 1
);
CREATE TABLE safety_zones (
  zone_id    INTEGER GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  user_id    INTEGER NOT NULL REFERENCES users(user_id) ON DELETE CASCADE,
  zone_name  VARCHAR(80) NOT NULL,
  latitude   NUMERIC(9,6) NOT NULL,
  longitude  NUMERIC(9,6) NOT NULL,
  radius     INTEGER NOT NULL CHECK (radius > 0),
  zone_type  VARCHAR(20) NOT NULL CHECK (zone_type IN ('safe','monitored')),
  status     VARCHAR(20) NOT NULL DEFAULT 'active'
);
CREATE TABLE location_records (
  location_id  BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  device_id    INTEGER NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
  latitude     NUMERIC(9,6) NOT NULL,
  longitude    NUMERIC(9,6) NOT NULL,
  accuracy     NUMERIC(6,1),
  recorded_at  TIMESTAMPTZ NOT NULL,
  source_uid   VARCHAR(40) UNIQUE          -- device record id, prevents duplicates on re-upload
);
CREATE TABLE emergency_events (
  event_id          BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  user_id           INTEGER NOT NULL REFERENCES users(user_id) ON DELETE CASCADE,
  device_id         INTEGER NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
  trigger_type      VARCHAR(20) NOT NULL CHECK (trigger_type IN ('sos','shout','movement')),
  latitude          NUMERIC(9,6),
  longitude         NUMERIC(9,6),
  location_context  VARCHAR(255),
  event_status      VARCHAR(20) NOT NULL CHECK (event_status IN ('pending','cancelled','confirmed')),
  triggered_at      TIMESTAMPTZ NOT NULL,
  cancelled_at      TIMESTAMPTZ,
  source_uid        VARCHAR(40) UNIQUE
);
CREATE TABLE geofence_events (
  geofence_event_id  BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  zone_id            INTEGER NOT NULL REFERENCES safety_zones(zone_id) ON DELETE CASCADE,
  device_id          INTEGER NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
  event_type         VARCHAR(10) NOT NULL CHECK (event_type IN ('entry','exit')),
  latitude           NUMERIC(9,6) NOT NULL,
  longitude          NUMERIC(9,6) NOT NULL,
  detected_at        TIMESTAMPTZ NOT NULL
);
CREATE TABLE notifications (
  notification_id    BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  event_id           BIGINT  NOT NULL REFERENCES emergency_events(event_id) ON DELETE CASCADE,
  contact_id         INTEGER NOT NULL REFERENCES emergency_contacts(contact_id) ON DELETE CASCADE,
  notification_type  VARCHAR(10) NOT NULL CHECK (notification_type IN ('sms','telegram')),
  delivery_status    VARCHAR(20) NOT NULL CHECK (delivery_status IN ('queued','sent','delivered','failed')),
  sent_at            TIMESTAMPTZ,
  source_uid         VARCHAR(40) UNIQUE
);
CREATE TABLE device_status (
  status_id       BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  device_id       INTEGER NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
  battery_level   SMALLINT CHECK (battery_level BETWEEN 0 AND 100),
  gps_status      VARCHAR(20),
  network_status  VARCHAR(20),
  espnow_status   VARCHAR(20),
  recorded_at     TIMESTAMPTZ NOT NULL
);
```

- Add indexes on every foreign key and on `(device_id, recorded_at DESC)` in `location_records` and `device_status`.
- The value `delivered` exists in the CHECK list for completeness, but this app never writes it (rule 4).
- Write the schema as a migration file in the repo.

## 5. Device upload API (must match the existing firmware exactly)

The secondary unit's firmware already uploads JSON in the format below. Build the endpoint to accept it unchanged.

### Endpoint

`POST /api/device/ingest`, Content-Type `application/json`.

**Request body:**

```json
{
  "key": "<device key>",
  "device": {
    "tag": "SSD-70E4", "name": "Smart Safety Device", "fw": "1.0.0", "t": 1792800000,
    "bandLinked": true, "bandState": "IDLE", "bandBattery": 82,
    "gsm": "REGISTERED", "csq": 18, "operator": "MTN NG",
    "loc": "GPS", "fresh": true, "lat": 7.377500, "lon": 3.947000, "acc": 12,
    "alert": false, "trigger": "NONE"
  },
  "events": [ { "seq": 41, "uid": "SSD-70E4-41", "t": 1792800000, "up": 523411, "type": "DANGER_CONFIRMED",
                "src": "BUTTON", "band": 7, "lat": 7.377500, "lon": 3.947000, "acc": 12, "loc": "GPS",
                "fresh": true, "rssi": -61, "csq": 18, "bat": 82, "smsOk": 0, "smsTotal": 0,
                "ref": 0, "delay": -1, "note": "button" } ],
  "track":  [ { "seq": 300, "uid": "SSD-70E4-T300", "t": 1792800000, "lat": 7.377500, "lon": 3.947000,
                "acc": 12, "loc": "GPS", "spd": 0.0, "sats": 9 } ]
}
```

The coordinates above only document the field format. Never seed the database or the UI with them.

**Field meanings:**

- `t`: UTC epoch seconds. `0` means the device clock was not set.
- `lat` / `lon`: `null` when the device has no position.
- `loc`:
  - `"GPS"`: GPS fix.
  - `"CELL"`: approximate cell-tower estimate from the A9, not GPS.
  - `"NONE"`: no position.
- `fresh`: `true` means a current fix; `false` means the last known position.
- `bandBattery` and `bat`: `null` when not measured.
- `src`: `BUTTON`, `VOICE_VIBRATION`, `BOTH` or `NONE`.
- `ref`: the `seq` of the event this one refers to.
- `note` on SMS events: like `"alert ...7012"` or `"alert ...7012 CMS ERROR 500"`. The firmware shows only the last 4 digits of the number.
- `delay`: seconds since the danger event, or `-1`.

### Response

The firmware reads it, so follow it exactly:

- Always reply with HTTP 200 and JSON.
- Success: `{"ok":true}`.
- Failure: `{"ok":false,"error":"<short reason>"}`, for example `"unknown device"` or `"bad key"`.
- The firmware retries a failed batch, so the whole request must be idempotent (`source_uid` UNIQUE, `ON CONFLICT DO NOTHING`).
- Process the payload in one transaction and reply within 10 seconds.

### Device authentication

- `device.tag` identifies a registered secondary unit (`devices.device_identifier`).
- The key is the first 40 hex characters of `HMAC-SHA256(DEVICE_KEY_SECRET, device_identifier)`.
- The server recomputes and compares the key in constant time. Nothing extra is stored.
- The owner can view the key in the app on the device page.

### Mapping the upload to the tables

| Device data | Stored as |
|---|---|
| `track` item with `loc = "GPS"` and `t > 0` | `location_records`: `accuracy = acc`, `recorded_at = t`, `source_uid = uid`; then run geofence evaluation (section 8) |
| `track` item with `loc = "CELL"` | Not stored in `location_records`, and never used for geofencing. It is approximate. |
| `events` type `DANGER_CONFIRMED` | `emergency_events`: `event_status = 'confirmed'`; `trigger_type`: `BUTTON` -> `sos`, `VOICE_VIBRATION` -> `shout`, `BOTH` -> `sos`; `triggered_at = t`, or the server receive time when `t = 0` (then say "time set on receipt" in the context); position from the event (null if `loc = "NONE"`); `source_uid = uid`. Then compute `location_context` (section 7) and send Telegram alerts (section 10). |
| `events` type `ALERT_CANCELLED` | Find the event with `source_uid = tag + "-" + ref`. Set `event_status = 'cancelled'` and `cancelled_at = t`. If Telegram alerts were sent for it, send each Telegram contact: "The earlier SOS alert from <user name> was marked as a false alarm by the owner." |
| `events` type `VIBRATION_DETECTED` | `emergency_events` with `trigger_type = 'movement'`, `event_status = 'pending'`, `location_context = 'Movement logged, not escalated'`. |
| `events` type `SMS_SENT` or `SMS_FAILED` whose note starts with `alert` | `notifications`: `notification_type = 'sms'`, `delivery_status = 'sent'` or `'failed'`, `sent_at = t`, `source_uid = uid`. Event: the one whose `source_uid = tag + "-" + ref`. Contact: the user's contact whose phone number ends with the 4 digits in the note. If no single contact matches, do not create the row; show "SMS to ...7012: sent (contact not in app)" on the event detail, computed from the device data at read time. |
| `events` types `LOCATION_UPDATE_SMS` and SMS notes for `cancel notice` or `test` | Not stored as notifications. |
| `device` object (every upload) | Two `device_status` rows, `recorded_at = device.t` or receive time. Secondary unit: `battery_level = NULL` (not measured), `gps_status` = `fix` / `last known` / `approximate` / `no fix` from `loc` and `fresh`, `network_status` = `gsm` value plus ` csq <n>`, `espnow_status` = `linked` / `not linked` from `bandLinked`. Wearable: `battery_level = bandBattery` (NULL if null), `espnow_status` same as above, others NULL. |
| All other event types | Ignored, but acknowledged with `{"ok":true}`. This includes `ALERT_RECEIVED`, `DANGER_ENDED`, `ALERT_ACKNOWLEDGED`, `VOICE_DETECTED`, `BUTTON_PRESSED`, `GPS_FIX`, `GSM_*`, `WIFI_*` and `SYSTEM_START`. |

### Device config endpoint (future firmware)

Also add `GET /api/device/config?tag=<tag>&key=<key>`.

- It returns the user's top 3 contacts by priority, as `{"ok":true,"contacts":["+234...","+234...",""]}`.
- The current firmware does not call it yet. It is for a later firmware update.

## 6. App API (JSON over HTTPS, cookie auth, all scoped to the signed-in user)

**Auth:**
- `POST /api/auth/register` with full_name, email, phone_number, password (min 8 characters).
- `POST /api/auth/login` with email or phone, and password.
- `POST /api/auth/logout`.
- `GET /api/me`.
- `PATCH /api/me`.
- `POST /api/me/password`.

**Data:**
- Devices: `GET /api/devices`, `POST /api/devices`, `PATCH /api/devices/:id`, `DELETE /api/devices/:id`. Registering a secondary unit by its tag also creates its paired wearable record with identifier `<tag>-W`.
- `GET /api/devices/:id/key`, owner only.
- `GET /api/contacts`, `POST /api/contacts`, `PATCH /api/contacts/:id`, `DELETE /api/contacts/:id`.
- `POST /api/contacts/reorder`.
- `GET /api/zones`, `POST /api/zones`, `PATCH /api/zones/:id`, `DELETE /api/zones/:id`.
- `GET /api/location/current`: latest GPS location record, its age, and the latest event position if newer.
- `GET /api/location/history?from=&to=`.
- `GET /api/events?type=&status=&page=`, `GET /api/events/:id`. The detail includes notifications and a timeline.
- `GET /api/geofence-events`.
- `GET /api/status`: latest `device_status` per device, plus the time of the last upload.
- `GET /api/facilities?lat=&lon=`.
- `GET /api/updates?since=<iso>`: new events, geofence events and status since a time, for polling.

**Request handling:**
- Validate every input on the server.
- Phone numbers must be E.164, for example `+2348031234567`; numbers starting with 0 are normalised to +234.
- Rate-limit login and register to 10 per 15 minutes per IP.

## 7. Rule-based location context (FR15)

Run these fixed rules on the server when a `DANGER_CONFIRMED` event is stored. Join their results into `location_context` (max 255 characters), in this order:

1. **Position quality.**
   - `loc = "NONE"`: "No position available".
   - `loc = "CELL"`: "Approximate position (cell tower)".
   - `fresh = false`: "Last known GPS position, not current".
   - Otherwise: "GPS position, accuracy <acc> m".
2. **Zones.**
   - Inside an active safe zone: "Inside safe zone: <name>".
   - Inside an active monitored zone: "Inside monitored zone: <name>".
   - Inside no active zone: "Outside all safety zones".
   - Skip this rule for CELL or NONE positions.
3. **Recent exit.** A geofence exit from a safe zone within the 30 minutes before the event: "Left <name> <n> min before the alert".
4. **Facilities.**
   - Nearest hospital and nearest police station with straight-line distance: "Nearest police: <name> (1.2 km); nearest hospital: <name> (0.8 km)".
   - If none is found within 5 km, say so.

Show the same context on the event detail screen. No other inference is allowed.

## 8. Geofencing (FR13, FR14)

- A zone is a circle: centre, radius in metres, type `safe` or `monitored`, status `active` or `inactive`.
- **Inside test:** `SafetyZone.contains(lat, lon)` uses the haversine distance.
- For each new GPS location record, compare it with the previous GPS record of the same device, for every active zone of the user.
  - An **exit** is recorded when the previous record was inside and the new one is outside by more than its accuracy.
  - An **entry** is the reverse: outside before, inside by more than the accuracy.
  - This prevents flapping from GPS noise.
- Store each crossing in `geofence_events`. That row is the record of the in-app notification; no `notifications` row is created for it.
- The user sees geofence events in the app:
  - a banner on the dashboard;
  - a list on the Map screen;
  - a browser notification through the Notifications API, only while the app is open and only if the user allowed it.
- Do not claim background push notifications.

## 9. Nearby emergency facilities (FR16)

- The server-side provider queries hospitals and police stations within 5 km of a position.
  - If `GOOGLE_MAPS_SERVER_KEY` is set, use Google Places API (New) Nearby Search on the server.
  - Otherwise, use the OpenStreetMap Overpass API (`amenity=hospital`, `amenity=police`).
- Cache results for 24 hours on a grid of about 500 m.
- Return the name, the type, the coordinates, the straight-line distance and the data source.
- **Display:**
  - Show the source attribution ("Data: Google" or "© OpenStreetMap contributors").
  - Label distances as "straight-line".
  - Never invent a facility, a phone number or an address. Show only what the provider returned.
  - Tapping a facility opens directions in the phone's maps app: `https://www.google.com/maps/dir/?api=1&destination=<lat>,<lon>`.

## 10. Telegram notifications (FR11)

**Linking a contact:**
- In a contact's form, "Link Telegram" shows a link `https://t.me/<TELEGRAM_BOT_USERNAME>?start=<one-time code>` that the contact opens.
- A webhook at `POST /api/telegram/webhook` receives `/start <code>` and stores that chat id in `telegram_identifier`.
- Verify Telegram's secret-token header on the webhook.
- Also allow manual entry of a numeric chat id.

**Alert message**, sent to each linked contact when a `DANGER_CONFIRMED` event is stored. Use a 5-second timeout per message:

```
SOS: <user full name>. Emergency alert from their safety device (<panic button | shout + vibration>) at <9:41 PM, 24 Oct>.
<GPS position, accuracy 12 m | Approximate position (cell tower) | Last known position, recorded 14 min ago | No position available>
Map: https://maps.google.com/?q=<lat>,<lon>        (omit when no position)
<location_context>
Emergency services have not been contacted by this system.
```

- Record each attempt in `notifications` as `'sent'` when the Bot API returns ok, or `'failed'` with the error shown in the event detail.

## 11. Screens (mobile-first; FR19 and the report's wireframes)

**Navigation:**
- A bottom bar on every main screen with five items: **Home, Map, Contacts, History, Settings**.
- It becomes a left sidebar at 1024 px and wider.
- No horizontal scrolling at 360 px width.

**Screens:**

1. **Sign in / Register.**
   - Sign-in: email or phone, and password.
   - Register: full name, email, phone, password and confirm password.
   - Field-level errors in plain words.
2. **Home (dashboard).**
   - A greeting.
   - A safety status card with three states: "All clear", "Alert in progress" (red) and "No recent data from your device".
   - The active alert banner at the top when an event in the last 2 hours is confirmed and not cancelled. It shows the trigger, the time, the SMS and Telegram outcomes, and the line "Emergency services have not been contacted by this system."
   - Wearable and secondary unit status: linked or not, last upload time, wearable battery if reported.
   - A location preview map with time and source.
   - Zone status: inside or outside each active zone.
   - The nearest hospital and police station.
   - A shortcut to contacts.
   - The last 5 events.
   - No SOS button.
3. **Map.**
   - Latest GPS position with an accuracy circle, plus time and source.
   - Active zones drawn as circles: safe zones in green, monitored zones in amber.
   - Toggles for location history (last 24 h) and facilities.
   - The zone list, showing for each zone whether the user is inside or outside.
   - The latest geofence event.
   - "Add zone": tap the map to place the centre, then set name, radius (50 to 5,000 m slider), type and active status.
4. **Contacts.**
   - A list in priority order with drag to reorder.
   - Add/edit form: name, phone, relationship, Telegram link status.
   - Info text: "SMS works without mobile data. Telegram needs internet on both sides."
   - A notice: "SMS alerts are sent by your secondary unit to the numbers saved on the unit. Keep the first three contacts here the same as on the unit until automatic sync is added."
5. **History.**
   - A filterable list by type (SOS, Shout, Movement, Geofence) and by status.
   - Event detail:
     - a timeline (triggered, SMS outcomes, Telegram outcomes, cancelled);
     - a map pin at the event position;
     - the location context;
     - every notification with channel, contact and outcome, worded as in rule 4.
6. **Nearby facilities.** Reached from Home and Map. A list and a map of hospitals and police stations with straight-line distance, source attribution and a "Directions" button.
7. **Device status.** Reached from Home and Settings.
   - Per unit: GPS status, network status with signal (csq), ESP-NOW link, battery ("Not measured" for the secondary unit) and last upload time.
   - Device registration, by entering the tag shown on the secondary unit's LCD (format `SSD-XXXX`).
   - View of the device key with a copy button.
   - Setup instructions: "On the secondary unit's hotspot app, set Cloud URL to <server URL>/api/device/ingest and Cloud key to this key."
8. **Settings.** Profile edit, password change, notification permission, sign out, and an "About" section. The About text says:
   - the system complements, and does not replace, emergency services;
   - location data is visible only to you.

**Live updates:**
- Poll `/api/updates` every 10 s while the app is visible, and every 60 s when hidden.
- Show "Last updated 9:41 PM" on Home.

## 12. Visual design

- **Colours:**
  - Navy `#0F172A` for text and headers.
  - Blue `#2563EB` for primary actions.
  - Cyan `#06B6D4` for accents.
  - Slate `#64748B` for secondary text.
  - Background `#F8FAFC`, cards white.
  - Green `#16A34A` for safe states.
  - Amber `#D97706` for warnings.
  - Red `#DC2626` only for SOS alerts and failures.
- **Fonts:** Plus Jakarta Sans for headings, Inter for body text.
- **Touch and contrast:**
  - Touch targets at least 44 px.
  - WCAG AA contrast.
  - Every status shown with a word and an icon, never colour alone.
- **Feedback:**
  - Every save shows a confirmation toast.
  - Empty states explain the next step, for example "No location received yet. Register your secondary unit in Device status."
- **PWA:**
  - App name "Smart Safety", short name "Safety", theme colour `#0F172A`.
  - Generate 192, 512 and maskable icons with a simple shield-and-pin mark.

## 13. Testing aids

- Add `scripts/send-test-payload.mjs`. It posts a sample upload to `/api/device/ingest` for a device the developer registers with the tag `SSD-TEST`.
- The UI labels that device "Test device" with a TEST badge everywhere its data appears.
- Never create test data automatically, and never show test data on a real device's screens.
- Add server unit tests for:
  - `contains()`, and geofence entry/exit with accuracy;
  - the trigger mapping in section 5;
  - idempotent re-upload of the same payload;
  - the rule that SMS and Telegram are never stored as `delivered`.

## 14. Build order

Build in this order, and tell me when each step runs:

1. Schema and migration.
2. Auth.
3. Device registration and the ingest endpoint, with tests.
4. Contacts and zones.
5. Geofencing and location context.
6. Facilities.
7. Telegram.
8. Screens.
9. PWA manifest and service worker.
10. Test script.

At the end, list every environment variable I must set and the exact URL to enter in the device.

## 15. Acceptance checklist

- [ ] No API key, token or secret appears in the built client bundle (search the bundle for `AIza`, `bot`, `postgres://`).
- [ ] With no device data, every screen shows an honest empty state and no coordinates.
- [ ] Re-sending the same upload creates no duplicate rows.
- [ ] A CELL position never appears as GPS and never triggers a geofence event.
- [ ] SMS and Telegram outcomes show only "sent" or "failed".
- [ ] Every alert view and message includes "Emergency services have not been contacted by this system."
- [ ] A user cannot read another user's data by changing an id in the URL or API call.
- [ ] The app installs from Chrome on Android and Safari on iOS, opens offline with the last data and a clear offline banner, and works at 360 px width.
