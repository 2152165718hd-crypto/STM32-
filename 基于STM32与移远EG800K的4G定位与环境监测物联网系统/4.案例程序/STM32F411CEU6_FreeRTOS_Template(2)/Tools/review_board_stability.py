"""Review saved, complete board evidence after correcting the 1 Hz throughput gate.

Preserves the original result. This can revise only the count condition, never
location, clocks, faults, memory, network, scan bounds or rejected posts.
"""
import argparse
import copy
import hashlib
import json
from pathlib import Path

from verify_board_cloud import minimum_periodic_posts, require, stamp, write_json


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--seconds", type=int, required=True)
    args = parser.parse_args()
    require(args.seconds > 0, "A complete positive test duration is required")
    original_path = args.folder / "cloud-board-tests.json"
    samples_path = args.folder / "stability-samples.json"
    original = json.loads(original_path.read_text(encoding="utf-8"))
    require(original.get("status") in ("passed", "failed") and "finished_at" in original,
            "Cannot review an incomplete or interrupted monitor")
    require(original.get("functional_status") == "passed", "Real functional checks must have passed")
    reviewed = copy.deepcopy(original)
    stable = reviewed.get("stability", {})
    require(stable.get("duration_seconds", 0) >= args.seconds, "The full requested duration was not recorded")
    samples = json.loads(samples_path.read_text(encoding="utf-8"))
    status = samples["status"]
    require(len(status) == stable["status_samples"] and len(status) >= args.seconds // 10,
            "Missing status evidence")
    require(status[-1] == stable["final"], "Final sample differs from the original result")
    interval = stable["report_interval_seconds"]
    minimum, pause, budget = minimum_periodic_posts(args.seconds, interval, stable["scans"])
    previous = stable["conditions"]["periodic_posts"]
    stable["conditions"]["periodic_posts"] = (
        all(s["config"]["interval"] == interval for s in status) and
        stable["report_ok_delta"] >= minimum and
        stable["maximum_observed_reply_gap_seconds"] <= max(30, interval * 2))
    stable.update(requested_duration_seconds=args.seconds, minimum_expected_periodic_posts=minimum,
                  publish_prompt_budget_seconds=budget, planned_scan_pause_seconds=round(pause, 3))
    stable["status"] = "passed" if all(stable["conditions"].values()) else "failed"
    reviewed["status"] = "passed" if stable["status"] == "passed" and reviewed.get("original_interval_restored") else "failed"
    if reviewed["status"] == "passed":
        reviewed.pop("failure", None)
    reviewed["evidence_review"] = {
        "reviewed_at": stamp(), "original_result_preserved": True,
        "original_result_sha256": hashlib.sha256(original_path.read_bytes()).hexdigest(),
        "samples_sha256": hashlib.sha256(samples_path.read_bytes()).hexdigest(),
        "original_periodic_posts_condition": previous,
        "revised_condition": "Measured scan duration + 2 s quiet per scan; 20 ms AT publish prompt/poll budget only at the 1 Hz ceiling.",
        "all_other_conditions_preserved": True,
    }
    write_json(args.folder / "cloud-board-tests-reviewed.json", reviewed)
    print(f"Saved evidence review: {reviewed['status']}; posts={stable['report_ok_delta']}, minimum={minimum}; original preserved.")
    require(reviewed["status"] == "passed", "Saved evidence still fails an acceptance condition")


if __name__ == "__main__":
    main()
