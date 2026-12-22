#!/usr/bin/env python3
"""Runs house_ai_live for several judge-driven repair rounds."""
import argparse
import json
import os
import shutil
import subprocess
import sys


def load_json(path):
    try:
        with open(path, encoding="utf-8") as stream:
            return json.load(stream)
    except (OSError, ValueError):
        return {}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", default="build/filament/house_ai_live")
    parser.add_argument("--image", required=True)
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--steps", type=int, default=12)
    parser.add_argument("--target-score", type=float, default=70.0)
    parser.add_argument("--outdir", required=True)
    parser.add_argument("--key-file", default="")
    parser.add_argument("--model", default="deepseek-flash")
    parser.add_argument("--goal", default="Reproduce the attached house as closely as possible. Use set_house_declaration with a complete house-decl; match geometry, roof, openings, carport, materials and scene. Return DONE.")
    args = parser.parse_args()

    os.makedirs(args.outdir, exist_ok=True)
    summary = []
    previous_house = None
    previous_render = None
    best_score = None
    best_round = None
    best_house = None
    best_render = None
    goal = args.goal
    for round_number in range(1, args.rounds + 1):
        round_dir = os.path.join(args.outdir, f"round-{round_number}")
        os.makedirs(round_dir, exist_ok=True)
        command = [
            args.binary, "--image", args.image, "--steps", str(args.steps),
            "--outdir", os.path.abspath(round_dir), "--goal", goal,
            "--model", args.model,
        ]
        if args.key_file:
            command += ["--key-file", args.key_file]
        if previous_house:
            command += ["--resume", previous_house]
        if previous_render:
            command += ["--previous-render", previous_render]
        print(f"round {round_number}: {args.model}", flush=True)
        env = dict(os.environ)
        xvfb = shutil.which("xvfb-run")
        if xvfb:
            command = [xvfb, "-a", "-s",
                       "-screen 0 1280x800x24 +extension GLX +render"] + command
            env["LIBGL_ALWAYS_SOFTWARE"] = "1"
        completed = subprocess.run(command, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, text=True,
                                   encoding="utf-8", errors="replace", env=env)
        with open(os.path.join(round_dir, "run.log"), "w", encoding="utf-8") as log:
            log.write(completed.stdout)
            log.write(completed.stderr)
        if completed.returncode not in (0, 1):
            print(completed.stderr[-2000:], file=sys.stderr)
            return completed.returncode
        report = load_json(os.path.join(round_dir, "report.json"))
        judge = load_json(os.path.join(round_dir, "judge.json")).get("parsed", {})
        score = judge.get("score")
        summary.append({
            "round": round_number,
            "score": score,
            "geometry": judge.get("geometry"),
            "materials": judge.get("materials"),
            "ok": report.get("ok"),
            "done": report.get("done"),
            "steps": report.get("steps"),
            "errors": report.get("errors", []),
            "issues": judge.get("issues", []),
            "next_changes": judge.get("next_changes", []),
        })
        house = os.path.join(round_dir, "house.house")
        render = os.path.join(round_dir, "render.png")
        if (score is not None and
                (best_score is None or score > best_score)):
            best_score = score
            best_round = round_number
            if os.path.exists(house):
                best_house = house
            if os.path.exists(render):
                best_render = render
        # Always continue from the best-scoring state; a bad judge pass must
        # not make the next round start from a regression.
        if best_house:
            previous_house = best_house
        elif os.path.exists(house):
            previous_house = house
        if best_render:
            previous_render = best_render
        elif os.path.exists(render):
            previous_render = render
        print(f"  score={score} geometry={judge.get('geometry')} "
              f"materials={judge.get('materials')}", flush=True)
        if score is not None and score >= args.target_score:
            break
        if previous_house is None or previous_render is None:
            break
        issues = judge.get("issues", [])
        next_changes = judge.get("next_changes", [])
        goal = (
            "Continue improving the loaded house; preserve what is correct. "
            "Score/defects from the judge:\n"
            + "\n".join("- " + str(item) for item in issues[:10])
            + "\nRequired changes:\n"
            + "\n".join("- " + str(item) for item in next_changes[:10])
            + "\nUse set_house_declaration only. State unsupported details as assumptions. Return DONE."
        )
    if summary:
        final_round = best_round if best_round is not None else summary[-1]["round"]
        for name in ("house.house", "render.png", "scene.json", "judge.json", "report.json"):
            source = os.path.join(args.outdir, f"round-{final_round}", name)
            if os.path.exists(source):
                shutil.copyfile(source, os.path.join(args.outdir, "final-" + name))
        with open(os.path.join(args.outdir, "summary.json"), "w", encoding="utf-8") as stream:
            json.dump(summary, stream, ensure_ascii=False, indent=2)
        print(f"best round: {final_round} score: {best_score}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
