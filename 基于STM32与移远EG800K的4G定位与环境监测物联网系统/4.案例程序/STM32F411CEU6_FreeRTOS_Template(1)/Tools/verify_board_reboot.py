"""Exercise repeated MCU resets while the EG800K remains independently powered."""
import argparse
from pathlib import Path
import time

from verify_board_cloud import Board, require, stamp, write_json


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cycles", type=int, default=6)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    require(1 <= args.cycles <= 100, "cycles must be 1..100")
    args.output.mkdir(parents=True, exist_ok=True)
    result = {"started_at": stamp(), "method": "real STM32 USB reboot + EG800K MQTT recovery",
              "status": "running", "requested_cycles": args.cycles, "cycles": []}
    board = None
    try:
        board = Board(args.output)
        initial = board.ready()
        result["initial"] = initial
        interval, sequence = initial["config"]["interval"], initial["config"]["sequence"]
        delays = (0.03, 0.23, 0.63, 0.91, 0.41, 0.13)
        for index in range(args.cycles):
            board.read(delays[index % len(delays)])
            start = time.monotonic()
            sample = board.reboot(interval, sequence)
            require(sample["firmware_version"] == initial["firmware_version"], "Firmware version changed")
            result["cycles"].append({"cycle": index + 1, "seconds": round(time.monotonic() - start, 3),
                                     "status": sample})
            write_json(args.output / "reboot-board-tests.json", result)
            print(f"Reboot {index + 1}/{args.cycles}: recovered in {result['cycles'][-1]['seconds']}s; "
                  f"faults={sample['errors']}; period={interval}s sequence={sequence}", flush=True)
        result["status"] = "passed"
    except Exception as exc:
        result["status"] = "failed"
        result["failure"] = str(exc) if isinstance(exc, RuntimeError) else type(exc).__name__
    finally:
        if board:
            board.close()
        result["finished_at"] = stamp()
        write_json(args.output / "reboot-board-tests.json", result)
    require(result["status"] == "passed", "Repeated reboot verification failed; inspect saved evidence")


if __name__ == "__main__":
    main()
