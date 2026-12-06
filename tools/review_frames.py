"""Build consecutive-frame review sheets from a real recording and an authored reference."""
import argparse
import hashlib
import json
import math
import statistics
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageOps


def digest(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def frame_times(clip):
    output = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_frames",
        "-show_entries", "frame=best_effort_timestamp_time", "-of", "json", str(clip),
    ])
    return [float(frame["best_effort_timestamp_time"]) for frame in json.loads(output)["frames"]]


def capture_cadence(times):
    """Locate capture gaps in presentation order so reviewers can revisit the exact cut."""
    if len(times) < 2:
        return None
    gaps = [(end - start) * 1000 for start, end in zip(times, times[1:])]
    if any(gap < 0 or not math.isfinite(gap) for gap in gaps):
        raise ValueError("Frame timestamps must be finite and nondecreasing")
    longest = max(range(len(gaps)), key=gaps.__getitem__)
    ordered = sorted(gaps)
    return {
        "median_ms": round(statistics.median(gaps), 3),
        "p95_ms": round(ordered[math.ceil(len(ordered) * .95) - 1], 3),
        "longest_ms": round(gaps[longest], 3),
        "longest_between_frames": [longest, longest + 1],
    }


def paste_frame(page, frame, x, y, size):
    image = ImageOps.contain(frame.convert("RGB"), size)
    page.paste(image, (x + (size[0] - image.width) // 2, y))


def build(clip, reference, output, pin):
    times = frame_times(clip)
    if not times:
        raise ValueError("The recording contains no frames")
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError("Use an empty output directory so reviews cannot mix captures")
    with Image.open(reference) as original:
        ref = original.convert("RGB")
    width, height = 420, 280
    per_page = 8
    pages = []
    identical_runs = []
    previous = None
    run_start = 0
    # Decode in presentation order with no FPS resampling. Read one thumbnail at a time.
    cmd = ["ffmpeg", "-v", "error", "-threads", "1", "-i", str(clip), "-map", "0:v:0",
           "-vf", f"scale={width}:{height}:force_original_aspect_ratio=decrease,pad={width}:{height}:(ow-iw)/2:(oh-ih)/2",
           "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "-threads", "1", "pipe:1"]
    with tempfile.TemporaryDirectory(dir=output) as tmp, subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        staging = Path(tmp)
        try:
            for i, timestamp in enumerate(times):
                slot = i % per_page
                if slot == 0:
                    page = Image.new("RGB", (width*3, (height+28)*4), "#161616")
                    draw = ImageDraw.Draw(page)
                    paste_frame(page, ref, 0, 24, (width,height))
                    draw.text((8,4), "AUTHORED REFERENCE", fill="white")
                pixels = proc.stdout.read(width*height*3)
                if len(pixels) != width*height*3:
                    raise ValueError(f"Missing decoded frame {i}")
                if pixels != previous:
                    if i - run_start > 1:
                        identical_runs.append([run_start, i - 1])
                    run_start = i
                previous = pixels
                frame = Image.frombytes("RGB", (width,height), pixels)
                x, y = width*(1+slot%2), (height+28)*(slot//2)
                page.paste(frame, (x,y+24))
                draw.text((x+8,y+4), f"frame {i}    {timestamp:.4f} s", fill="white")
                if slot == per_page-1 or i == len(times)-1:
                    name = f"frames-{i-slot:05d}-{i:05d}.jpg"
                    page.save(staging/name, quality=90)
                    pages.append(name)
            if proc.stdout.read(1) or proc.wait() != 0:
                raise ValueError("Decoded video did not match the frame index")
        finally:
            if proc.poll() is None:
                proc.kill()
        if len(times) - run_start > 1:
            identical_runs.append([run_start, len(times) - 1])
        result = dict(capture_cadence=capture_cadence(times), identical_thumbnail_runs=identical_runs,
                      revision=pin, clip=clip.name, reference=reference.name, video_sha256=digest(clip),
                      reference_sha256=digest(reference), frames=len(times), timestamps=times, sheets=pages)
        for p in staging.iterdir():
            p.replace(output/p.name)
        (output/"frames.json").write_text(json.dumps(result, indent=2)+"\n")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ["clip","reference","output"]:
        parser.add_argument(key, type=Path)
    parser.add_argument("--revision", required=True, help="Exact build or source identity of the recording")
    args = parser.parse_args()
    print(build(args.clip, args.reference, args.output, args.revision)["frames"], "frames indexed")
