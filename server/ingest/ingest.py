"""SafeDose ingest service.

Subscribes to every box's MQTT topics, checks each message's HMAC-SHA256 signature, and stores
verified data in PostgreSQL. Messages that fail the check go to the `rejected` table instead.
Verified events are acknowledged on safedose/<device>/ack so the box can clear them from its EEPROM.

Message format (same as the firmware): the JSON body with ,"sig":"<64 hex>" inserted before the
closing brace. The signature covers the body without that field.
"""
import hashlib
import hmac
import json
import logging
import os
import time
from datetime import datetime

import paho.mqtt.client as mqtt
import psycopg

SIGNATURE_MARK = ',"sig":"'
SUBSCRIPTIONS = [("safedose/+/event", 1), ("safedose/+/hb", 0), ("safedose/+/status", 1)]

logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
log = logging.getLogger("ingest")


def load_device_keys(text: str) -> dict[str, bytes]:
    """DEVICE_KEYS="sd01:<64 hex>,sd02:<64 hex>" -> {"sd01": b"...", ...}"""
    keys = {}
    for entry in filter(None, (part.strip() for part in text.split(","))):
        device_id, _, key_hex = entry.partition(":")
        key = bytes.fromhex(key_hex)
        if len(key) != 32:
            raise SystemExit(f"DEVICE_KEYS: the key for {device_id} must be 64 hex characters")
        keys[device_id] = key
    if not keys:
        raise SystemExit("DEVICE_KEYS is empty")
    return keys


def verify(payload: str, key: bytes) -> bool:
    """True if the message's sig field is the HMAC of the rest of the message."""
    cut = payload.rfind(SIGNATURE_MARK)
    if cut < 0:
        return False
    signed_text = payload[:cut] + "}"
    given_signature = payload[cut + len(SIGNATURE_MARK):].rstrip('"} \n')
    expected_signature = hmac.new(key, signed_text.encode(), hashlib.sha256).hexdigest()
    return hmac.compare_digest(given_signature, expected_signature)


def parse_time(value):
    return datetime.fromisoformat(value.replace("Z", "+00:00")) if value else None


class Ingest:
    def __init__(self):
        self.device_keys = load_device_keys(os.environ["DEVICE_KEYS"])
        self.database_url = os.environ["DATABASE_URL"]
        self.db = None
        self.stored = {"event": 0, "hb": 0, "status": 0, "rejected": 0}

        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="safedose-ingest", clean_session=False)
        self.client.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
        self.client.on_connect = self.on_connect
        self.client.on_disconnect = self.on_disconnect
        self.client.on_message = self.on_message
        self.client.reconnect_delay_set(min_delay=1, max_delay=30)

    # ---------------- database ----------------
    def connect_db(self):
        while True:
            try:
                self.db = psycopg.connect(self.database_url, autocommit=True)
                log.info("database connected")
                return
            except psycopg.OperationalError as error:
                log.warning("database not reachable (%s), retrying in 3 s", error)
                time.sleep(3)

    def execute(self, sql: str, params: tuple):
        """Runs one statement, reconnecting once if the database went away."""
        for attempt in (1, 2):
            try:
                with self.db.cursor() as cursor:
                    cursor.execute(sql, params)
                    return cursor.rowcount
            except psycopg.OperationalError:
                if attempt == 2:
                    raise
                log.warning("database connection lost, reconnecting")
                self.connect_db()

    # ---------------- MQTT ----------------
    def on_connect(self, client, userdata, flags, reason_code, properties):
        if reason_code.is_failure:
            log.error("MQTT connect refused: %s (check MQTT_USER / MQTT_INGEST_PASSWORD)", reason_code)
            return
        log.info("MQTT connected, subscribing to safedose/+/{event,hb,status}")
        client.subscribe(SUBSCRIPTIONS)

    def on_disconnect(self, client, userdata, flags, reason_code, properties):
        log.warning("MQTT disconnected (%s), reconnecting", reason_code)

    def on_message(self, client, userdata, message):
        topic = message.topic
        payload = message.payload.decode("utf-8", errors="replace")
        parts = topic.split("/")
        if len(parts) != 3:
            return
        _, device_id, kind = parts
        try:
            if kind == "status":
                self.store_status(device_id, payload)
            else:
                self.store_signed(topic, device_id, kind, payload)
        except Exception:  # keep running whatever one bad message does
            log.exception("could not handle a message on %s", topic)

    # ---------------- handlers ----------------
    def reject(self, topic: str, reason: str, payload: str):
        self.execute("INSERT INTO rejected (topic, reason, payload) VALUES (%s, %s, %s)", (topic, reason, payload[:2000]))
        self.stored["rejected"] += 1
        log.warning("REJECTED %s: %s", topic, reason)

    def store_signed(self, topic: str, device_id: str, kind: str, payload: str):
        key = self.device_keys.get(device_id)
        if key is None:
            return self.reject(topic, "unknown device", payload)
        if not verify(payload, key):
            return self.reject(topic, "bad signature", payload)
        try:
            data = json.loads(payload)
        except json.JSONDecodeError:
            return self.reject(topic, "not JSON", payload)
        if data.get("dev") != device_id:
            return self.reject(topic, "device ID in the message does not match the topic", payload)

        self.execute(
            "INSERT INTO devices (device_id, last_seen) VALUES (%s, now()) "
            "ON CONFLICT (device_id) DO UPDATE SET last_seen = now()",
            (device_id,),
        )
        if kind == "event":
            inserted = self.execute(
                "INSERT INTO events (device_id, seq, event_type, device_ts, lid_deg, temp_c, locked, queued, payload) "
                "VALUES (%s, %s, %s, %s, %s, %s, %s, %s, %s) ON CONFLICT (device_id, seq) DO NOTHING",
                (device_id, data["seq"], data["type"], parse_time(data.get("ts")), data.get("lid_deg"),
                 data.get("temp_c"), data.get("locked"), data.get("queued"), payload),
            )
            self.client.publish(f"safedose/{device_id}/ack", str(data["seq"]), qos=1)
            self.stored["event"] += 1
            log.info("event %s #%s %s%s", device_id, data["seq"], data["type"], "" if inserted else " (duplicate)")
        elif kind == "hb":
            self.execute(
                "INSERT INTO telemetry (device_id, hb_seq, device_ts, state, lid_deg, temp_c, rssi, queued, uptime_s, "
                "firmware, payload) VALUES (%s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s)",
                (device_id, data.get("hb"), parse_time(data.get("ts")), data.get("state"), data.get("lid_deg"),
                 data.get("temp_c"), data.get("rssi"), data.get("queued"), data.get("uptime_s"), data.get("fw"),
                 payload),
            )
            self.stored["hb"] += 1
            if self.stored["hb"] % 30 == 1:
                log.info("heartbeat %s: %s, %s C, lid %s deg (%d heartbeats so far)", device_id, data.get("state"),
                         data.get("temp_c"), data.get("lid_deg"), self.stored["hb"])

    def store_status(self, device_id: str, payload: str):
        # online/offline comes from the broker (the box's last will), so it carries no signature.
        status = payload.strip() if payload.strip() in ("online", "offline") else "unknown"
        self.execute(
            "INSERT INTO devices (device_id, status, status_at) VALUES (%s, %s, now()) "
            "ON CONFLICT (device_id) DO UPDATE SET status = EXCLUDED.status, status_at = now()",
            (device_id, status),
        )
        self.stored["status"] += 1
        log.info("status %s: %s", device_id, status)

    def run(self):
        self.connect_db()
        host, port = os.environ.get("MQTT_HOST", "mosquitto"), int(os.environ.get("MQTT_PORT", "1883"))
        while True:
            try:
                self.client.connect(host, port, keepalive=30)
                break
            except OSError as error:
                log.warning("broker %s:%d not reachable (%s), retrying in 3 s", host, port, error)
                time.sleep(3)
        log.info("ingest running for devices: %s", ", ".join(sorted(self.device_keys)))
        self.client.loop_forever(retry_first_connection=True)


if __name__ == "__main__":
    Ingest().run()
