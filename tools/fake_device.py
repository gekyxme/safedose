#!/usr/bin/env python3
"""Pretend to be a SafeDose box: publishes signed heartbeats and events in the firmware's format.

Use it to check the server without the board, or to show what a forged message looks like.

  pip install paho-mqtt
  python3 tools/fake_device.py --host localhost --password <MQTT_DEVICE_PASSWORD> --key <64 hex>
  ... add --tamper to also send one message with a wrong signature (it should land in "rejected").
"""
import argparse
import hashlib
import hmac
import random
import time
from datetime import datetime, timezone

import paho.mqtt.client as mqtt


def signed(body: str, key: bytes) -> str:
    signature = hmac.new(key, body.encode(), hashlib.sha256).hexdigest()
    return body[:-1] + f',"sig":"{signature}"}}'


def now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="localhost")
    parser.add_argument("--port", type=int, default=1883)
    parser.add_argument("--device", default="sd01")
    parser.add_argument("--password", required=True, help="MQTT_DEVICE_PASSWORD from server/.env")
    parser.add_argument("--key", required=True, help="the device's 64-hex HMAC key")
    parser.add_argument("--every", type=float, default=10, help="seconds between heartbeats")
    parser.add_argument("--count", type=int, default=0, help="stop after this many heartbeats (0 = run forever)")
    parser.add_argument("--tamper", action="store_true", help="also send one message with a bad signature")
    args = parser.parse_args()
    key = bytes.fromhex(args.key)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"safedose-{args.device}-sim")
    client.username_pw_set(args.device, args.password)
    client.will_set(f"safedose/{args.device}/status", "offline", qos=1, retain=True)
    client.connect(args.host, args.port, keepalive=30)
    client.loop_start()
    client.publish(f"safedose/{args.device}/status", "online", qos=1, retain=True)

    event_seq, heartbeat_seq, temperature = int(time.time()) % 100000, 0, 22.5
    events = ["window_open", "lid_open", "lid_close", "dose_taken"]
    try:
        while True:
            heartbeat_seq += 1
            temperature += random.uniform(-0.1, 0.1)
            heartbeat = (f'{{"v":1,"dev":"{args.device}","hb":{heartbeat_seq},"ts":"{now_iso()}","type":"hb",'
                         f'"state":"locked","lid_deg":{random.uniform(0, 0.5):.1f},"temp_c":{temperature:.1f},'
                         f'"rssi":-52,"queued":0,"uptime_s":{heartbeat_seq * int(args.every)},"fw":"sim"}}')
            client.publish(f"safedose/{args.device}/hb", signed(heartbeat, key))
            if heartbeat_seq % 3 == 1:
                event_seq += 1
                event = (f'{{"v":1,"dev":"{args.device}","seq":{event_seq},"ts":"{now_iso()}",'
                         f'"type":"{events[event_seq % len(events)]}","lid_deg":0.2,"temp_c":{temperature:.1f},'
                         f'"locked":true,"queued":1}}')
                client.publish(f"safedose/{args.device}/event", signed(event, key), qos=1)
            if args.tamper and heartbeat_seq == 2:
                forged = signed(heartbeat, key).replace(f'"temp_c":{temperature:.1f}', '"temp_c":99.9')
                client.publish(f"safedose/{args.device}/hb", forged)
                print("sent one tampered heartbeat (temp_c changed to 99.9 after signing)")
            print(f"heartbeat {heartbeat_seq}: {temperature:.1f} C")
            if args.count and heartbeat_seq >= args.count:
                break
            time.sleep(args.every)
    finally:
        client.publish(f"safedose/{args.device}/status", "offline", qos=1, retain=True).wait_for_publish(2)
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    main()
