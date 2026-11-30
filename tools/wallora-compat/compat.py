#!/usr/bin/env python3
"""Compatibility check: render every Workshop wallpaper once and sort out what is broken.

Each wallpaper is rendered in a window and screenshotted. The result is checked for crashes,
black, empty or noise pictures, renderer errors in the log (grouped by kind) and how far the picture is
from the wallpaper's own preview image. The report lists how many wallpapers each kind of error
affects, so the most common problems can be fixed first.

The report stays local: the screenshots show other people's artwork, never publish them.

Usage:
    compat.py --renderer /opt/wallora-renderer            # every subscribed wallpaper
    compat.py --renderer ./build/output 3104057965 ...    # selected ones
    compat.py --renderer linux-wallpaperengine            # a command on PATH works too

Needs Pillow.
"""
import argparse, concurrent.futures, html, json, os, re, shutil, signal, subprocess, sys, time
from pathlib import Path

from PIL import Image, ImageChops, ImageOps, ImageStat

STEAM_ROOTS = (Path.home() / ".local/share/Steam", Path.home() / ".steam/steam",
               Path.home() / ".var/app/com.valvesoftware.Steam/.local/share/Steam")
APP_ID = "431960"

# (kind, pattern in the renderer log); a wallpaper can show several kinds
LOG_KINDS = (
    ("shader", re.compile(r"GLSL .*(parsing|linking) Failed|error C\d{4}|compilation errors")),
    ("object setup", re.compile(r"Failed to setup object")),
    ("puppet", re.compile(r"Unsupported puppet|usable mesh block|Could not load puppet|Invalid puppet")),
    # not reported: "Unknown object type" (empty group objects), unset user textures, include placement notes
    ("web (CEF)", re.compile(r"close symbol missing|Check failed")),
    ("missing file", re.compile(r"(?<!user texture )(?<!resolve user texture )[Cc]annot find file(?!.*\[)|No such file|[Ff]ailed to (open|load) ")),
    ("script", re.compile(r"[Ss]cript\w* (error|exception)|SyntaxError|ReferenceError|TypeError:")),
)


def steam_workshop_dir():
    for root in STEAM_ROOTS:
        candidate = root / "steamapps/workshop/content" / APP_ID
        if candidate.is_dir():
            return candidate
    return None


def assets_dir(workshop):
    candidate = workshop.parents[2] / "common/wallpaper_engine/assets"
    return candidate if candidate.is_dir() else None


def renderer_command(renderer):
    """(argv prefix, working dir, env) for a renderer build folder or a command on PATH."""
    path = Path(renderer).resolve()   # absolute: the renderer runs inside its own folder
    if path.is_dir():
        # the build folder itself first: its libcef.so sits next to Chromium's data files
        env = dict(os.environ, LD_LIBRARY_PATH=f"{path}:{path / 'lib'}:{os.environ.get('LD_LIBRARY_PATH', '')}")
        return [str(path / "linux-wallpaperengine")], str(path), env
    found = shutil.which(renderer)
    if not found:
        sys.exit(f"renderer not found: {renderer}")
    return [found], None, dict(os.environ)


def render(command, workshop, assets, item, out, delay, timeout=45):
    """Screenshot of one wallpaper; returns (png path or None, log text, crashed)."""
    argv, cwd, env = command
    png, log = out / "shots" / f"{item}.png", out / "logs" / f"{item}.log"
    png.unlink(missing_ok=True)
    # --option=value: Chromium's helper processes of web wallpapers get space separated values scrambled
    args = [*argv, "--silent", "--window=0x0x1280x720", f"--screenshot={png}", f"--screenshot-delay={delay}"]
    if assets:
        args.append(f"--assets-dir={assets}")
    with open(log, "w") as log_file:
        process = subprocess.Popen([*args, str(workshop / item)], cwd=cwd, env=env, stdout=log_file,
                                   stderr=subprocess.STDOUT, start_new_session=True)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and process.poll() is None:
            if png.exists() and png.stat().st_size > 0:
                time.sleep(1)   # let the file be written completely
                break
            time.sleep(0.3)
        crashed = process.poll() is not None and process.returncode not in (0, -signal.SIGTERM)
        if process.poll() is None:
            os.killpg(process.pid, signal.SIGTERM)
            try:
                process.wait(3)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
    text = log.read_text(errors="replace")
    return (png if png.exists() and png.stat().st_size > 0 else None), text, crashed


def picture_checks(png):
    """'black', 'blank', 'noise' or None for a screenshot."""
    grey = Image.open(png).convert("L")
    stat = ImageStat.Stat(grey)
    mean, spread = stat.mean[0], stat.stddev[0]
    if mean < 4 and spread < 4:
        return "black"
    if spread < 2:
        return "blank"
    # mean step between neighbouring pixels: wallpapers stay below 10, uninitialised GPU memory is around 55
    if ImageStat.Stat(ImageChops.difference(grey, ImageChops.offset(grey, 1, 0))).mean[0] > 30:
        return "noise"
    return None


def similarity(png, preview):
    """0–100: how similar the screenshot is to the preview (grey levels, both cropped to the same shape)."""
    try:
        reference = Image.open(preview)
        reference.seek(0)
        reference = reference.convert("L")
    except (OSError, ValueError):
        return None
    shot = Image.open(png).convert("L")
    size = (32, 32 * reference.height // max(reference.width, 1) or 1)
    a = list(ImageOps.fit(shot, size).tobytes())   # one byte per pixel in mode "L"
    b = list(ImageOps.fit(reference, size).tobytes())
    mean_a, mean_b = sum(a) / len(a), sum(b) / len(b)
    cov = sum((x - mean_a) * (y - mean_b) for x, y in zip(a, b))
    var = (sum((x - mean_a) ** 2 for x in a) * sum((y - mean_b) ** 2 for y in b)) ** 0.5
    return round(max(0.0, cov / var) * 100) if var else None


def check(command, workshop, assets, item, out, delay):
    folder = workshop / item
    try:
        project = json.loads((folder / "project.json").read_text(encoding="utf-8-sig"))
    except (OSError, ValueError):
        return {"id": item, "title": "", "type": "?", "status": "skipped", "kinds": ["no project.json"]}
    kind = str(project.get("type", "")).lower()
    content = kind
    if "dependency" in project and kind in ("", "preset"):   # settings for another wallpaper, which it runs
        kind = "preset"
        try:
            host = json.loads((workshop / str(project["dependency"]) / "project.json").read_text(encoding="utf-8-sig"))
            content = str(host.get("type", "")).lower()
        except (OSError, ValueError):
            content = ""   # the renderer reports the missing host
    result = {"id": item, "title": str(project.get("title", "")), "type": kind, "kinds": [], "similarity": None}
    if kind not in ("scene", "video", "web", "preset"):
        result.update(status="unsupported", kinds=[f"type {kind or 'unknown'}"])
        return result
    # real time before the screenshot: frames alone pass in a split second, but scenes fade in from black
    # ("camerafade") and web pages need time to load
    command = (command[0], command[1], dict(command[2], WALLORA_SCREENSHOT_SECONDS="12" if content == "web" else "4"))
    png, log, crashed = render(command, workshop, assets, item, out, delay)
    result["kinds"] = [name for name, pattern in LOG_KINDS if pattern.search(log)]
    if crashed:
        result["kinds"].insert(0, "crash")
    if png is None:
        result["status"] = "broken"
        result["kinds"].insert(0, "no picture")
        return result
    result["shot"] = str(png.relative_to(out))
    picture = picture_checks(png)
    preview = folder / str(project.get("preview") or "")
    if preview.is_file() and preview.parent == folder:
        result["similarity"] = similarity(png, preview)
        result["preview"] = str(preview)
    if picture:
        result["kinds"].insert(0, picture)
        result["status"] = "broken"
    elif result["kinds"]:   # similarity is shown, not judged: previews are often cropped, zoomed or branded
        result["status"] = "problems"
    else:
        result["status"] = "ok"
    return result


def write_reports(results, out, renderer):
    order = {"broken": 0, "problems": 1, "unsupported": 2, "skipped": 3, "ok": 4}
    results.sort(key=lambda r: (order[r["status"]], r["similarity"] if r["similarity"] is not None else 101))
    tested = [r for r in results if r["status"] in ("ok", "problems", "broken")]
    counts = {status: sum(r["status"] == status for r in results) for status in order}
    kinds = {}
    for r in results:
        for kind in r["kinds"]:
            kinds.setdefault(kind, []).append(r["id"])
    share = 100 * counts["ok"] / len(tested) if tested else 0

    lines = [f"# Compatibility report", "", f"Renderer: `{renderer}` · {time.strftime('%Y-%m-%d %H:%M')}", "",
             f"**{counts['ok']} of {len(tested)} rendered wallpapers look fine ({share:.0f} %)** · "
             f"{counts['problems']} with problems · {counts['broken']} broken · {counts['unsupported']} unsupported type",
             "", "## Problems by kind", "", "| Kind | Wallpapers |", "|---|---|"]
    for kind, ids in sorted(kinds.items(), key=lambda kv: -len(kv[1])):
        lines.append(f"| {kind} | {len(ids)} |")
    lines += ["", "## Wallpapers", "", "| Status | ID | Type | Similarity | Kinds | Title |", "|---|---|---|---|---|---|"]
    for r in results:
        sim = "" if r["similarity"] is None else f"{r['similarity']} %"
        lines.append(f"| {r['status']} | {r['id']} | {r['type']} | {sim} | {', '.join(r['kinds'])} | {r['title'][:60]} |")
    (out / "report.md").write_text("\n".join(lines) + "\n")
    (out / "results.json").write_text(json.dumps(results, indent=1, ensure_ascii=False))

    cards = []
    for r in results:
        images = "".join(f'<img src="{html.escape(Path(src).as_uri() if src.startswith("/") else src)}" loading="lazy">'
                         for src in (r.get("preview"), r.get("shot")) if src)
        sim = "" if r["similarity"] is None else f" · {r['similarity']} %"
        cards.append(f'<div class="card {r["status"]}"><div class="imgs">{images}</div><b>{html.escape(r["status"])}</b> '
                     f'{html.escape(r["id"])} · {html.escape(r["type"])}{sim}<br>'
                     f'<small>{html.escape(", ".join(r["kinds"]))}</small><br>{html.escape(r["title"][:80])}</div>')
    (out / "report.html").write_text(
        "<!doctype html><meta charset=utf-8><title>Compatibility report</title><style>"
        "body{font:14px sans-serif;background:#16141f;color:#eee;margin:20px}"
        ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(420px,1fr));gap:12px}"
        ".card{background:#221f30;padding:8px;border-radius:8px;border-left:5px solid #4caf50}"
        ".card.problems{border-color:#ffb300}.card.broken{border-color:#e53935}.card.unsupported,.card.skipped{border-color:#777}"
        ".imgs{display:flex;gap:4px}.imgs img{width:50%;aspect-ratio:16/9;object-fit:cover;background:#000}"
        "</style>" + f"<h1>{counts['ok']} of {len(tested)} look fine ({share:.0f} %)</h1>"
        "<p>Left: the wallpaper's own preview · right: the renderer's screenshot</p>"
        f'<div class="grid">{"".join(cards)}</div>')
    return share, counts, kinds


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--renderer", required=True, help="renderer build folder (with linux-wallpaperengine) or command")
    parser.add_argument("--workshop", type=Path, default=None, help="Workshop folder (default: found in Steam)")
    parser.add_argument("--out", type=Path, default=Path("compat-report"))
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--delay", type=int, default=90, help="frames to render before the screenshot")
    parser.add_argument("ids", nargs="*")
    args = parser.parse_args()

    workshop = args.workshop or steam_workshop_dir()
    if not workshop or not workshop.is_dir():
        sys.exit("Workshop folder not found, pass --workshop")
    ids = args.ids or sorted(p.name for p in workshop.iterdir() if p.name.isdigit())
    out = args.out.resolve()
    (out / "shots").mkdir(parents=True, exist_ok=True)
    (out / "logs").mkdir(exist_ok=True)
    command, assets = renderer_command(args.renderer), assets_dir(workshop)

    results = []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        futures = [pool.submit(check, command, workshop, assets, item, out, args.delay) for item in ids]
        for done, future in enumerate(concurrent.futures.as_completed(futures), 1):
            results.append(future.result())
            print(f"\r{done}/{len(ids)}", end="", flush=True)
    print()
    share, counts, kinds = write_reports(results, out, args.renderer)
    print(f"{counts['ok']} fine, {counts['problems']} with problems, {counts['broken']} broken ({share:.0f} % fine)")
    for kind, affected in sorted(kinds.items(), key=lambda kv: -len(kv[1]))[:8]:
        print(f"  {len(affected):3d}  {kind}")
    print(f"report: {out / 'report.html'}")


if __name__ == "__main__":
    main()
