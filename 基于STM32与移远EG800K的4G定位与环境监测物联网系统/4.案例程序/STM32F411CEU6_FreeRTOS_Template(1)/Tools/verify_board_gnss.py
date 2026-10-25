"""Verify live GNSS fixes, motion properties and freshness through USB and OneNET."""
import argparse
from datetime import datetime
import json
from pathlib import Path
import time

from verify_board_cloud import Board, Cloud, minimum_periodic_posts, require, stamp, write_json


def verify_fix(sample, host_clock_offset):
    g, loc = sample["gnss"], sample["location"]
    require(g["valid"] == 1 and g["age_ms"] <= 5000, "No fresh GNSS fix on the real board")
    require(loc["valid"] == 1 and loc["source"] in (1, 4) and loc["age_seconds"] <= 5,
            "GNSS has not taken over the selected location")
    require(-90 <= g["latitude"] <= 90 and -180 <= g["longitude"] <= 180,
            "GNSS coordinates are outside the valid range")
    require(-1000 <= g["altitude_m"] <= 20000 and 0 <= g["speed_mps"] <= 1000,
            "GNSS altitude or speed is outside the physical range")
    require(abs(sample["epoch"] + host_clock_offset - datetime.fromisoformat(g["utc"]).timestamp()) <= 6,
            "GNSS UTC is stale or in the future")
    require(sample["sensor"]["valid"] == 1 and sample["sensor"]["age_ms"] <= 3000,
            "Sensor acquisition stopped")
    require(sample["modem"]["registered"] == 1 and sample["modem"]["mqtt_connected"] == 1,
            "LTE/MQTT disconnected during GNSS validation")


def verify_cloud(cloud, interval):
    props = cloud.properties(interval)
    require(props["gnss_valid"]["value"] == "true", "Cloud GNSS validity is false")
    location = json.loads(props["location"]["value"])
    require(location["valid"] is True and location["source"] in (1, 4), "Cloud location is not GNSS")
    require(location["coordinate_system"] == "WGS84", "Cloud coordinate system changed")
    require(-5 <= cloud.now() - datetime.fromisoformat(location["sampled_at"]).timestamp() <= 6,
            "Cloud GNSS location is stale")
    require(location["age_s"] <= 5 and location["max_age_s"] == 5, "GNSS validity window changed")
    for key, low, high in (("altitude", -1000, 20000), ("speed", 0, 1000)):
        require(key in props and low <= float(props[key]["value"]) <= high, "Cloud motion property missing: " + key)
        require(abs(int(props[key]["time"]) - int(props["gnss_valid"]["time"])) <= 5000,
                "Cloud motion timestamp fails the Android validity rule: " + key)
    return props


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=int, default=600)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    require(30 <= args.seconds <= 86400, "seconds must be 30..86400")
    args.output.mkdir(parents=True, exist_ok=True)
    result = {"started_at": stamp(), "method": "actual STM32 USB + EG800K GNSS/MQTT + OneNET properties",
              "status": "running", "requested_seconds": args.seconds}
    samples, resources, cloud_samples = [], [], []
    board = None

    def save():
        write_json(args.output / "gnss-board-tests.json", result)
        write_json(args.output / "gnss-samples.json", {"status": samples, "resources": resources, "cloud": cloud_samples})

    try:
        board, cloud = Board(args.output), Cloud(args.output)
        initial = board.ready()
        interval = initial["config"]["interval"]
        deadline = time.monotonic() + 90
        while initial["gnss"]["valid"] != 1 or initial["location"]["source"] not in (1, 4):
            require(time.monotonic() < deadline, "GNSS did not acquire a fix within the warm-up period")
            board.read(1)
            initial = board.status()
        cloud.properties(interval)
        verify_fix(initial, cloud.host_clock_offset)
        result["baseline"] = initial
        result["report_interval_seconds"] = interval
        for command in ("at AT+QGPSLOC=2", 'at AT+QGPSGNMEA="GGA"'):
            response = board.command(command, 4)
            require("[AT] result=2" in response, "Raw GNSS diagnostic did not complete")
            result.setdefault("raw_gnss_queries", []).append({"command": command, "response": response})
        board.report()
        start = time.monotonic()
        next_status = next_cloud = start
        reply_start = len(board.replies)
        while time.monotonic() - start < args.seconds:
            now = time.monotonic()
            if now >= next_status:
                sample = board.status()
                samples.append(sample)
                verify_fix(sample, cloud.host_clock_offset)
                next_status = now + 2
            if now >= next_cloud:
                resources.append(board.resources())
                cloud_samples.append({"time": stamp(), "values": verify_cloud(cloud, interval)})
                result["elapsed_seconds"] = round(time.monotonic() - start, 2)
                result["latest"] = samples[-1]
                save()
                print(f"GNSS {result['elapsed_seconds']:.0f}/{args.seconds}s: source={sample['location']['source']} "
                      f"used={sample['gnss_diag']['used']} HDOP={sample['gnss_diag']['hdop_centi']/100:.2f} "
                      f"altitude={sample['gnss']['altitude_m']}m speed={sample['gnss']['speed_mps']}m/s "
                      f"posts={sample['config']['reports_ok']} fail={sample['config']['reports_failed']}", flush=True)
                next_cloud = now + 30
            board.read(0.2)
        final = board.status()
        samples.append(final)
        verify_fix(final, cloud.host_clock_offset)
        resources.append(board.resources())
        cloud_samples.append({"time": stamp(), "values": verify_cloud(cloud, interval)})
        replies = board.replies[reply_start:]
        minimum, _, _ = minimum_periodic_posts(args.seconds, interval, [])
        conditions = {
            "no_new_faults": all(final["errors"][k] == initial["errors"][k] for k in initial["errors"]),
            "no_failed_posts": final["config"]["reports_failed"] == initial["config"]["reports_failed"] and all(r["code"] == 200 for r in replies),
            "periodic_posts": final["config"]["reports_ok"] - samples[0]["config"]["reports_ok"] >= minimum,
            "utc_advances": all(b["gnss"]["utc"] > a["gnss"]["utc"] for a, b in zip(samples, samples[1:]) if b["epoch"] - a["epoch"] > 1),
            "gnss_continuous": len(samples) >= args.seconds // 3,
            "configuration_retained": all(s["config"]["interval"] == interval and s["config"]["sequence"] == initial["config"]["sequence"] for s in samples),
            "memory_margin": all(r["heap"]["minimum"] >= 16384 and min(r["stack_unused_words"].values()) >= 64 for r in resources),
            "no_usb_faults": all(resources[-1]["usb_tx"][k] == resources[0]["usb_tx"][k] for k in ("dropped", "timeout", "cancelled", "io_errors", "isr_drops")),
        }
        result.update(duration_seconds=round(time.monotonic()-start, 2), final=final, samples=len(samples),
                      host_clock_offset_seconds=cloud.host_clock_offset,
                      cloud_samples=len(cloud_samples), conditions=conditions,
                      successful_posts=final["config"]["reports_ok"]-samples[0]["config"]["reports_ok"])
        require(all(conditions.values()), "GNSS stability conditions failed")
        result["status"] = "passed"
    except Exception as exc:
        result["status"] = "failed"
        result["failure"] = str(exc) if isinstance(exc, RuntimeError) else type(exc).__name__
    finally:
        if board:
            board.close()
        result["finished_at"] = stamp()
        save()
    print("Real-board GNSS verification: " + result["status"], flush=True)
    require(result["status"] == "passed", "GNSS verification failed; inspect saved evidence")


if __name__ == "__main__":
    main()
