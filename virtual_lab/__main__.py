"""Command-line entry point: python3 -m virtual_lab."""

from __future__ import annotations

import argparse
import json
import sys

from .core import SIMULATION_CLASS, load_profile
from .scenarios import run_all, run_fault_matrix, run_smoke


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run deterministic XNU-NVG host simulations (never real GPU tests)."
    )
    parser.add_argument(
        "--profile",
        help="Path to a GPU profile JSON file (defaults to the RTX 5050 / GB207 target profile).",
    )
    parser.add_argument(
        "--scenario",
        choices=("smoke", "faults", "all"),
        default="all",
        help="Scenario group to execute (default: all).",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="Print machine-readable JSON.",
    )
    args = parser.parse_args()

    try:
        profile = load_profile(args.profile)
        result = {
            "classification": SIMULATION_CLASS,
            "profile": profile.name,
            "hardware_verified": False,
            "report": (
                run_smoke(profile)
                if args.scenario == "smoke"
                else run_fault_matrix(profile)
                if args.scenario == "faults"
                else run_all(profile)
            ),
        }
    except (ValueError, OSError) as exc:
        print(f"virtual-lab: {exc}", file=sys.stderr)
        return 2

    if args.json:
        print(json.dumps(result, indent=2, sort_keys=True))
    else:
        report = result["report"]
        print("XNU-NVG Virtual Lab — " + SIMULATION_CLASS)
        print("Profile: " + profile.name)
        print("Scenario: " + report["name"])
        print("Result: " + report["result"])
        if "cases" in report:
            for case in report["cases"]:
                print(f"  {case['result']:4} {case['name']}: {case.get('observed_error') or 'expected path'}")
        print("Hardware verified: NO (simulation only)")
    return 0 if result["report"]["result"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
