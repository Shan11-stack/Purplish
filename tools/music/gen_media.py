#!/usr/bin/env python3
"""Generate test albums (tone .m4a/.mp3 + embedded cover) for the iOS Music / Cover Flow test.
usage: gen_media.py <outdir> [albums=40]
Writes <outdir>/NNN-<case>.{m4a,mp3} and covers/NNN.<ext>; manifest.tsv lists tags + cover case."""
import os, subprocess, sys, colorsys

out = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 40
os.makedirs(out + "/covers", exist_ok=True)
# (case, w, h, ffmpeg pix_fmt, ext)  -- no PIL here: covers come from ffmpeg lavfi
CASES = [("sq600", 600, 600, "yuvj420p", "jpg"), ("big1500", 1500, 1500, "yuvj420p", "jpg"),
         ("huge3000", 3000, 3000, "yuvj420p", "jpg"), ("tiny64", 64, 64, "yuvj420p", "jpg"),
         ("wide", 900, 500, "yuvj420p", "jpg"), ("tall", 500, 900, "yuvj420p", "jpg"),
         ("yuv444", 800, 800, "yuvj444p", "jpg"), ("gray", 600, 600, "gray", "jpg"),
         ("png", 700, 700, "rgb24", "png"), ("pngalpha", 700, 700, "rgba", "png"),
         ("odd", 601, 599, "yuvj420p", "jpg"), ("none", 0, 0, "", "")]
rows = []
for i in range(n):
    case, w, h, pf, cx = CASES[i % len(CASES)]
    tag = f"{i:03d}"
    cover = None
    if w:
        col = "0x%06x" % int.from_bytes(bytes(int(c * 255) for c in colorsys.hsv_to_rgb((i * 0.137) % 1, .7, .9)), "big")
        cover = f"{out}/covers/{tag}.{cx}"
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "lavfi", "-i", f"color=c={col}:s={w}x{h},drawbox=x=iw/8:y=ih/8:w=iw*3/4:h=ih*3/4:color=white:t=iw/40",
                        "-frames:v", "1", "-pix_fmt", pf, cover], check=True)
    ext = "m4a" if i % 3 else "mp3"
    f = f"{out}/{tag}-{case}.{ext}"
    cmd = ["ffmpeg", "-y", "-v", "error", "-f", "lavfi", "-i", f"sine=frequency={220 + i * 11}:duration=3"]
    if cover: cmd += ["-i", cover, "-map", "0:a", "-map", "1:v", "-disposition:v", "attached_pic"]
    cmd += ["-c:a", "aac" if ext == "m4a" else "libmp3lame", "-b:a", "96k"]
    if cover: cmd += ["-c:v", "copy"]
    if ext == "mp3": cmd += ["-id3v2_version", "3"]
    cmd += ["-metadata", f"title=Track {tag}", "-metadata", f"album=Album {tag} {case}",
            "-metadata", f"artist=Artist {i % 7}", "-metadata", "track=1", "-metadata", "genre=Test", f]
    subprocess.run(cmd, check=True)
    rows.append((tag, case, f"Album {tag} {case}", f"Artist {i % 7}", os.path.basename(f), os.path.basename(cover or "")))
open(out + "/manifest.tsv", "w").write("\n".join("\t".join(r) for r in rows) + "\n")
print(len(rows), "files in", out)
