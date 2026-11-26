#!/usr/bin/env python3
"""Record a 60fps 720p gameplay showcase MP4, inline GIF preview, and screenshots."""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Segment:
    slug: str
    level: int
    start_step: int
    frames: int
    title_mode: bool = False
    preview_highlight: bool = False
    preview_offset_s: float = 0.0
    preview_duration_s: float = 0.0


SEGMENTS = (
    Segment("01_title", 1, 0, 120, title_mode=True,
            preview_highlight=True, preview_offset_s=0.0, preview_duration_s=1.0),
    Segment("02_practice", 1, 220, 210),
    Segment("03_beginner", 2, 1950, 270,
            preview_highlight=True, preview_offset_s=0.5, preview_duration_s=2.2),
    Segment("04_intermediate", 3, 2800, 300,
            preview_highlight=True, preview_offset_s=0.5, preview_duration_s=2.6),
    Segment("05_aerial", 4, 2300, 240),
    Segment("06_silly", 5, 4150, 270),
    Segment("07_ultimate", 6, 6180, 360,
            preview_highlight=True, preview_offset_s=1.6, preview_duration_s=2.4),
)


def run(cmd: list[str], env: dict[str, str] | None = None) -> None:
    subprocess.run(cmd, env=env, check=True)


def capture_segment(
    binary: Path,
    seg: Segment,
    work_dir: Path,
    width: int,
    height: int,
    preset: str,
) -> Path:
    rgba_path = work_dir / f"{seg.slug}.rgba"
    wav_path = work_dir / f"{seg.slug}.wav"
    mp4_path = work_dir / f"{seg.slug}.mp4"

    env = dict(os.environ)
    env["SDL_VIDEODRIVER"] = "offscreen"

    cmd = [
        str(binary),
        "--level", str(seg.level),
        "--width", str(width),
        "--height", str(height),
        "--preset", preset,
        "--record-frames", str(seg.frames),
        "--record-rgba", str(rgba_path),
        "--record-wav", str(wav_path),
    ]
    if seg.title_mode:
        cmd.append("--record-title")
    else:
        cmd.extend(["--autoplay", "--record-start-step", str(seg.start_step)])
    run(cmd, env=env)

    # Smooth 0.15s audio edge fades prevent hard waveform clicks between cuts.
    fade_out_start = max(0.0, seg.frames / 60.0 - 0.15)
    run([
        "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
        "-f", "rawvideo", "-pix_fmt", "rgba",
        "-s", f"{width}x{height}", "-r", "60",
        "-i", str(rgba_path),
        "-i", str(wav_path),
        "-vf", "format=yuv420p",
        "-af", f"afade=t=in:st=0:d=0.10,afade=t=out:st={fade_out_start:.3f}:d=0.15",
        "-c:v", "libx264", "-preset", "medium", "-crf", "16",
        "-c:a", "pcm_s16le",
        str(mp4_path),
    ])
    rgba_path.unlink(missing_ok=True)
    wav_path.unlink(missing_ok=True)
    return mp4_path


def extract_png(mp4_path: Path, timestamp_s: float, out_png: Path) -> None:
    out_png.parent.mkdir(parents=True, exist_ok=True)
    run([
        "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
        "-ss", f"{timestamp_s:.3f}",
        "-i", str(mp4_path),
        "-frames:v", "1",
        str(out_png),
    ])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", default="build/marble-hd")
    parser.add_argument("--out-dir", default="docs/media")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--preset", default="default", choices=("low", "default", "high"))
    args = parser.parse_args()

    binary = Path(args.binary).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="marble-showcase-") as tmp:
        work_dir = Path(tmp)
        clips: dict[str, Path] = {}
        for seg in SEGMENTS:
            print(f"[capture] {seg.slug} (level={seg.level}, start={seg.start_step}, frames={seg.frames})")
            clips[seg.slug] = capture_segment(
                binary, seg, work_dir, args.width, args.height, args.preset
            )

        concat_file = work_dir / "concat.txt"
        concat_file.write_text(
            "".join(f"file '{clips[seg.slug]}'\n" for seg in SEGMENTS),
            encoding="utf-8",
        )
        gameplay_mp4 = out_dir / "gameplay.mp4"
        run([
            "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
            "-f", "concat", "-safe", "0", "-i", str(concat_file),
            "-c:v", "libx264", "-preset", "slow", "-crf", "22",
            "-pix_fmt", "yuv420p", "-movflags", "+faststart",
            "-c:a", "aac", "-b:a", "160k", "-ac", "2", "-ar", "48000",
            str(gameplay_mp4),
        ])

        # Build concise animated GIF preview for inline README rendering on GitHub.
        gif_concat = work_dir / "gif_concat.txt"
        gif_lines: list[str] = []
        for idx, seg in enumerate(SEGMENTS):
            if not seg.preview_highlight:
                continue
            trim_mp4 = work_dir / f"gif_{idx}_{seg.slug}.mp4"
            run([
                "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
                "-ss", f"{seg.preview_offset_s:.3f}",
                "-t", f"{seg.preview_duration_s:.3f}",
                "-i", str(clips[seg.slug]),
                "-an", "-vf", "fps=12,scale=512:288:flags=lanczos",
                "-c:v", "libx264", "-preset", "fast", "-crf", "16",
                str(trim_mp4),
            ])
            gif_lines.append(f"file '{trim_mp4}'\n")
        gif_concat.write_text("".join(gif_lines), encoding="utf-8")

        gif_raw = work_dir / "gif_raw.mp4"
        run([
            "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
            "-f", "concat", "-safe", "0", "-i", str(gif_concat),
            "-c", "copy", str(gif_raw),
        ])
        palette = work_dir / "palette.png"
        run([
            "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
            "-i", str(gif_raw),
            "-vf", "palettegen=max_colors=128:stats_mode=diff",
            str(palette),
        ])
        preview_gif = out_dir / "gameplay-preview.gif"
        run([
            "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
            "-i", str(gif_raw), "-i", str(palette),
            "-lavfi", "paletteuse=dither=none",
            str(preview_gif),
        ])

        extract_png(clips["01_title"], 0.60, out_dir / "shot_title.png")
        extract_png(clips["04_intermediate"], 1.50, out_dir / "shot_intermediate.png")
        extract_png(clips["06_silly"], 1.20, out_dir / "shot_silly.png")
        extract_png(clips["07_ultimate"], 5.30, out_dir / "shot_ultimate.png")

    for p in (
        out_dir / "gameplay.mp4",
        out_dir / "gameplay-preview.gif",
        out_dir / "shot_title.png",
        out_dir / "shot_intermediate.png",
        out_dir / "shot_silly.png",
        out_dir / "shot_ultimate.png",
    ):
        print(f"wrote {p.relative_to(Path.cwd()) if p.is_relative_to(Path.cwd()) else p} ({p.stat().st_size / 1024:.1f} KiB)")
    return 0


if __name__ == "__main__":
    if shutil.which("ffmpeg") is None:
        raise SystemExit("ffmpeg not found on PATH")
    raise SystemExit(main())
