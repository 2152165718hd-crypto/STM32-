"""Temporarily test another real board reporting period, then restore its saved value."""
import argparse
from pathlib import Path

from verify_board_cloud import Board, Cloud, monitor, require, stamp, write_json


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--interval", type=int, required=True)
    parser.add_argument("--seconds", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    require(1 <= args.interval <= 3600 and 0 < args.seconds <= 86400, "Invalid interval or duration")
    args.output.mkdir(parents=True, exist_ok=True)
    result = {"started_at": stamp(), "method": "real USB board + EG800K MQTT + OneNET HTTPS temporary-period test",
              "checks": [], "status": "running", "original_interval_restored": False}

    def save():
        write_json(args.output / "cloud-board-tests.json", result)

    board = None
    original = None
    cloud = Cloud(args.output)
    try:
        board = Board(args.output)
        initial = board.ready()
        original = initial["config"]["interval"]
        result["original_interval"] = original
        response = cloud.set_interval(args.interval)
        require(response.get("code") == 0 and response.get("data", {}).get("code") == 200,
                "Cloud period change was not accepted by the board")
        require(board.ready(args.interval)["config"]["saved"] == 1, "Temporary period was not saved")
        board.report()
        result["initial_cloud_values"] = cloud.properties(args.interval)
        result["checks"].append("temporary period accepted through cloud, saved on board and reflected by a real successful post")
        result["functional_status"] = "passed"
        save()
        monitor(board, cloud, result, args.seconds, args.output, save)
        result["status"] = "passed"
    except Exception as exc:
        result["status"] = "failed"
        result["failure"] = str(exc) if isinstance(exc, RuntimeError) else type(exc).__name__
    finally:
        if board and original is not None:
            try:
                response = cloud.set_interval(original)
                if response.get("code") != 0 or response.get("data", {}).get("code") != 200:
                    board.command("period " + str(original), 3)
                    result["restoration_method"] = "USB fallback"
                restored = board.ready(original)
                require(restored["config"]["saved"] == 1, "Original period was not saved")
                board.report()
                result["final_board_status"] = board.status()
                result["final_cloud_values"] = cloud.properties(original)
                result["original_interval_restored"] = True
            except Exception as exc:
                result["status"] = "failed"
                result["restoration_failure"] = str(exc) if isinstance(exc, RuntimeError) else type(exc).__name__
        if board:
            board.close()
        result["finished_at"] = stamp()
        save()
    print(f"Temporary {args.interval}s stability: {result['status']}; original period {original}s restored={result['original_interval_restored']}.")
    require(result["status"] == "passed", "Temporary-period stability failed; evidence and restoration result saved")


if __name__ == "__main__":
    main()
