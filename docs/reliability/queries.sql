-- SafeDose 72-hour reliability run: the five queries behind docs/reliability/README.md.
--
-- Run them from the repository root while the stack is up:
--   docker compose -f server/docker-compose.yml exec -T postgres psql -U safedose -d safedose < docs/reliability/queries.sql
--
-- Every query is limited to the test firmware (firmware = '0.2.0-72h') and the test box (device_id = 'sd01').
-- The run window is the first to the last heartbeat from that firmware. The events table has no firmware
-- column, so events are limited to box timestamps between the first boot of the test firmware and the last
-- heartbeat. That boot time is the first heartbeat's receive time minus its uptime_s, less one second because
-- the box sends whole seconds.
-- All times are UTC. Pacific time during the run is UTC-8.


-- 1. Uptime: first and last heartbeat, expected vs received.
--    Expected = one heartbeat every 60 s (HEARTBEAT_S) across the window, counting both ends.
SELECT min(received_at)                                                          AS t0,
       max(received_at)                                                          AS t1,
       round((extract(epoch FROM max(received_at) - min(received_at)) / 3600)::numeric, 1) AS hours,
       floor(extract(epoch FROM max(received_at) - min(received_at)) / 60)::int + 1 AS expected,
       count(*)                                                                  AS received,
       round(100.0 * count(*) /
             (floor(extract(epoch FROM max(received_at) - min(received_at)) / 60) + 1), 2) AS pct
FROM telemetry
WHERE firmware = '0.2.0-72h' AND device_id = 'sd01';


-- 2. Gaps: any interval between heartbeats over 3 minutes, plus any skipped heartbeat number.
--    hb_seq restarts at 1 after a reboot, so a reset to 1 is not reported as a skip (query 3 covers reboots).
WITH hb AS (
  SELECT received_at, hb_seq,
         lag(received_at) OVER (ORDER BY received_at) AS prev_at,
         lag(hb_seq)      OVER (ORDER BY received_at) AS prev_seq
  FROM telemetry
  WHERE firmware = '0.2.0-72h' AND device_id = 'sd01'
)
SELECT prev_at                AS gap_start,
       received_at            AS gap_end,
       received_at - prev_at  AS gap_length,
       prev_seq,
       hb_seq,
       CASE WHEN received_at - prev_at > interval '3 minutes' THEN 'gap over 3 min'
            ELSE 'skipped hb_seq' END AS why
FROM hb
WHERE prev_at IS NOT NULL
  AND (received_at - prev_at > interval '3 minutes' OR (hb_seq <> prev_seq + 1 AND hb_seq <> 1))
ORDER BY gap_start;


-- 3. Reboots: the uptime counter went backwards.
WITH hb AS (
  SELECT received_at, uptime_s,
         lag(uptime_s) OVER (ORDER BY received_at) AS prev_uptime
  FROM telemetry
  WHERE firmware = '0.2.0-72h' AND device_id = 'sd01'
)
SELECT received_at, prev_uptime, uptime_s
FROM hb
WHERE uptime_s < prev_uptime
ORDER BY received_at;


-- 4. Missing sequence numbers, and events delivered more than a minute late.
WITH run AS (
  SELECT min(received_at) AS t0, max(received_at) AS t1
  FROM telemetry
  WHERE firmware = '0.2.0-72h' AND device_id = 'sd01'
),
first_boot AS (
  SELECT received_at - make_interval(secs => uptime_s) - interval '1 second' AS at
  FROM telemetry
  WHERE firmware = '0.2.0-72h' AND device_id = 'sd01'
  ORDER BY received_at
  LIMIT 1
),
ev AS (
  SELECT e.*
  FROM events e, run, first_boot
  WHERE e.device_id = 'sd01' AND e.device_ts >= first_boot.at AND e.device_ts <= run.t1
),
missing AS (
  SELECT s AS seq
  FROM generate_series((SELECT min(seq) FROM ev), (SELECT max(seq) FROM ev)) AS s
  WHERE s NOT IN (SELECT seq FROM ev)
)
SELECT 'missing seq' AS "check", seq AS from_seq, seq AS to_seq, NULL::interval AS delay FROM missing
UNION ALL
SELECT 'late delivery', seq, seq, received_at - device_ts
FROM ev
WHERE received_at - device_ts > interval '1 minute'
ORDER BY from_seq;


-- 5. Event totals by type, with the first and last sequence number of each.
WITH run AS (
  SELECT max(received_at) AS t1
  FROM telemetry
  WHERE firmware = '0.2.0-72h' AND device_id = 'sd01'
),
first_boot AS (
  SELECT received_at - make_interval(secs => uptime_s) - interval '1 second' AS at
  FROM telemetry
  WHERE firmware = '0.2.0-72h' AND device_id = 'sd01'
  ORDER BY received_at
  LIMIT 1
)
SELECT event_type, count(*), min(seq), max(seq)
FROM events e, run, first_boot
WHERE e.device_id = 'sd01' AND e.device_ts >= first_boot.at AND e.device_ts <= run.t1
GROUP BY event_type
ORDER BY event_type;
