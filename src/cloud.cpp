#include "cloud.h"

#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_sntp.h>
#include <mbedtls/md.h>
#include <sys/time.h>

#include "config.h"
#include "event_log.h"
#include "secrets.h"
#include "sensors.h"

namespace {
#if MQTT_USE_TLS
WiFiClientSecure net;
#else
WiFiClient net;
#endif
PubSubClient mqtt(net);
Preferences prefs;
cloud::CommandHandler commandHandler = nullptr;

uint8_t hmacKey[32];
char topicEvent[48], topicHeartbeat[48], topicAck[48], topicCmd[48], topicStatus[48];

uint32_t lastMqttAttempt = 0;
uint32_t failedAttempts = 0;
uint32_t lastHeartbeat = 0;
bool heartbeatPending = true;
uint32_t heartbeatSeq = 0;
volatile bool ntpJustSynced = false;

// Waiting for the server to acknowledge an event (MQTT_REQUIRE_ACK)
uint32_t awaitingSeq = 0;
#if MQTT_REQUIRE_ACK
uint32_t awaitingSince = 0;
#endif

void parseKey() {
  const char* hex = DEVICE_HMAC_KEY_HEX;
  for (int i = 0; i < 32; i++) {
    char byteText[3] = {hex[i * 2], hex[i * 2 + 1], 0};
    hmacKey[i] = (uint8_t)strtoul(byteText, nullptr, 16);
  }
}

// HMAC-SHA256 of text, as 64 lowercase hex characters.
void sign(const char* text, size_t len, char out[65]) {
  uint8_t mac[32];
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), hmacKey, sizeof hmacKey, (const uint8_t*)text, len,
                  mac);
  for (int i = 0; i < 32; i++) sprintf(out + i * 2, "%02x", mac[i]);
  out[64] = 0;
}

// Message format: the signed JSON object with ,"sig":"<hex>" inserted before its closing brace.
// To verify: cut from the last ,"sig":" to the end, add "}" back, and HMAC that text.
bool publishSigned(const char* topic, char* body, size_t cap) {
  size_t len = strlen(body);
  char sig[65];
  sign(body, len, sig);
  if (len + 75 >= cap) return false;
  snprintf(body + len - 1, cap - (len - 1), ",\"sig\":\"%s\"}", sig);
  return mqtt.publish(topic, body);
}

void fmtFloat(char* out, size_t cap, int16_t deci) {
  if (deci == INT16_MIN) snprintf(out, cap, "null");
  else snprintf(out, cap, "%.1f", deci / 10.0f);
}

bool sendEvent(const evlog::Record& r) {
  char lid[12], temp[12], ts[24] = "null";
  fmtFloat(lid, sizeof lid, r.lidDeci);
  fmtFloat(temp, sizeof temp, r.tempDeci);
  if (r.ts) {
    time_t t = r.ts;
    struct tm u;
    gmtime_r(&t, &u);
    strftime(ts, sizeof ts, "\"%Y-%m-%dT%H:%M:%SZ\"", &u);
  }
  char body[320];
  snprintf(body, sizeof body,
           "{\"v\":1,\"dev\":\"%s\",\"seq\":%lu,\"ts\":%s,\"type\":\"%s\",\"lid_deg\":%s,\"temp_c\":%s,"
           "\"locked\":%s,\"queued\":%u}",
           DEVICE_ID, (unsigned long)r.seq, ts, evlog::name(r.type), lid, temp, (r.flags & 1) ? "true" : "false",
           evlog::pending());
  return publishSigned(topicEvent, body, sizeof body);
}

void sendHeartbeat(const char* state, float lidDeg, float tempC) {
  char ts[24] = "null", lid[12] = "null", temp[12] = "null";
  time_t now = time(nullptr);
  if (now > 1700000000) {
    struct tm u;
    gmtime_r(&now, &u);
    strftime(ts, sizeof ts, "\"%Y-%m-%dT%H:%M:%SZ\"", &u);
  }
  if (!isnan(lidDeg)) snprintf(lid, sizeof lid, "%.1f", lidDeg);
  if (!isnan(tempC)) snprintf(temp, sizeof temp, "%.1f", tempC);
  char body[320];
  snprintf(body, sizeof body,
           "{\"v\":1,\"dev\":\"%s\",\"hb\":%lu,\"ts\":%s,\"type\":\"hb\",\"state\":\"%s\",\"lid_deg\":%s,"
           "\"temp_c\":%s,\"rssi\":%d,\"queued\":%u,\"uptime_s\":%lu,\"fw\":\"%s\"}",
           DEVICE_ID, (unsigned long)++heartbeatSeq, ts, state, lid, temp, WiFi.RSSI(), evlog::pending(),
           (unsigned long)(millis() / 1000), FIRMWARE_VERSION);
  publishSigned(topicHeartbeat, body, sizeof body);
}

// Verifies a signed command and rejects replays (each nonce must be larger than the last).
void handleCommand(char* text, unsigned int len) {
  char* sigAt = strstr(text, ",\"sig\":\"");
  if (!sigAt) return;
  char* lastSig = sigAt;
  while ((sigAt = strstr(sigAt + 1, ",\"sig\":\"")) != nullptr) lastSig = sigAt;
  char givenSig[65] = {0};
  strncpy(givenSig, lastSig + 8, 64);
  lastSig[0] = '}';
  lastSig[1] = 0;
  char expected[65];
  sign(text, strlen(text), expected);
  if (strncmp(givenSig, expected, 64) != 0) {
    Serial.println(F("[cmd] bad signature, ignored"));
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, text)) return;
  uint32_t nonce = doc["nonce"] | 0;
  uint32_t lastNonce = prefs.getUInt("nonce", 0);
  if (nonce <= lastNonce) {
    Serial.println(F("[cmd] replayed nonce, ignored"));
    return;
  }
  prefs.putUInt("nonce", nonce);
  const char* cmd = doc["cmd"] | "";
  int minutes = doc["min"] | 2;
  if (commandHandler) commandHandler(cmd, minutes);
}

void onMessage(char* topic, byte* payload, unsigned int len) {
  static char text[320];
  if (len >= sizeof text) return;
  memcpy(text, payload, len);
  text[len] = 0;
  if (strcmp(topic, topicAck) == 0) {
    uint32_t acked = strtoul(text, nullptr, 10);
    evlog::Record r;
    while (evlog::oldest(r) && r.seq <= acked) evlog::dropOldest();
    if (awaitingSeq && acked >= awaitingSeq) awaitingSeq = 0;
  } else if (strcmp(topic, topicCmd) == 0) {
    handleCommand(text, len);
  }
}

void onNtpSync(struct timeval*) { ntpJustSynced = true; }

void connectMqtt() {
  if (mqtt.connected() || WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastMqttAttempt < 5000) return;
  lastMqttAttempt = millis();
  char clientId[32];
  snprintf(clientId, sizeof clientId, "safedose-%s", DEVICE_ID);
  // Last will: the server sees "offline" if the box drops off without saying goodbye.
  bool ok = strlen(MQTT_USER) ? mqtt.connect(clientId, MQTT_USER, MQTT_PASSWORD, topicStatus, 1, true, "offline")
                              : mqtt.connect(clientId, nullptr, nullptr, topicStatus, 1, true, "offline");
  if (ok) {
    Serial.println(F("[mqtt] connected"));
    mqtt.publish(topicStatus, "online", true);
    mqtt.subscribe(topicAck);
    mqtt.subscribe(topicCmd);
    heartbeatPending = true;
    failedAttempts = 0;
  } else if (failedAttempts++ % 12 == 0) {  // print about once a minute, not every 5 s
    Serial.printf("[mqtt] can't reach broker at %s:%d (state %d), retrying every 5 s\n", MQTT_HOST, MQTT_PORT, mqtt.state());
  }
}

void flushEvents() {
  evlog::Record r;
  for (int i = 0; i < 5 && mqtt.connected() && evlog::oldest(r); i++) {
#if MQTT_REQUIRE_ACK
    if (awaitingSeq) {
      if (millis() - awaitingSince < ACK_TIMEOUT_S * 1000UL) return;  // still waiting
      awaitingSeq = 0;                                                 // timed out: resend
    }
    if (sendEvent(r)) {
      awaitingSeq = r.seq;
      awaitingSince = millis();
    }
    return;
#else
    if (!sendEvent(r)) return;
    evlog::dropOldest();
#endif
  }
}
}  // namespace

namespace cloud {

void begin(CommandHandler onCommand) {
  commandHandler = onCommand;
  prefs.begin("safedose-net", false);
  parseKey();
  snprintf(topicEvent, sizeof topicEvent, "safedose/%s/event", DEVICE_ID);
  snprintf(topicHeartbeat, sizeof topicHeartbeat, "safedose/%s/hb", DEVICE_ID);
  snprintf(topicAck, sizeof topicAck, "safedose/%s/ack", DEVICE_ID);
  snprintf(topicCmd, sizeof topicCmd, "safedose/%s/cmd", DEVICE_ID);
  snprintf(topicStatus, sizeof topicStatus, "safedose/%s/status", DEVICE_ID);

  // Time: the DS3231 first (works offline), then NTP keeps it honest.
  setenv("TZ", TIMEZONE, 1);
  tzset();
  time_t rtcTime;
  if (sensors::rtcRead(rtcTime)) {
    struct timeval tv = {rtcTime, 0};
    settimeofday(&tv, nullptr);
    Serial.println(F("[time] set from DS3231"));
  }
  sntp_set_time_sync_notification_cb(onNtpSync);
  configTzTime(TIMEZONE, "pool.ntp.org", "time.nist.gov");

#if MQTT_USE_TLS
  net.setCACert(MQTT_CA_CERT);
#endif
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMessage);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(30);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void service(const char* state, float lidDeg, float tempC) {
  if (ntpJustSynced) {
    ntpJustSynced = false;
    if (sensors::rtcWrite(time(nullptr))) Serial.println(F("[time] NTP synced, DS3231 updated"));
    else Serial.println(F("[time] NTP synced"));
  }
  connectMqtt();
  if (!mqtt.connected()) return;
  mqtt.loop();
  flushEvents();
  if (heartbeatPending || millis() - lastHeartbeat > HEARTBEAT_S * 1000UL) {
    heartbeatPending = false;
    lastHeartbeat = millis();
    sendHeartbeat(state, lidDeg, tempC);
  }
}

bool online() { return mqtt.connected(); }
bool timeValid() { return time(nullptr) > 1700000000; }
void heartbeatSoon() { heartbeatPending = true; }

}  // namespace cloud