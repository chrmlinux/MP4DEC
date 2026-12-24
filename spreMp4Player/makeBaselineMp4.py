#!/usr/bin/env python3

import json
import os
import re
import shutil
import subprocess
import sys

def probe(path):
    r = subprocess.run(
        ["ffprobe", "-v", "quiet", "-print_format", "json",
         "-show_streams", path],
        capture_output=True, text=True)
    if r.returncode != 0:
        return []
    try:
        return json.loads(r.stdout).get("streams", [])
    except json.JSONDecodeError:
        return []

def inferWidth(dst):
    name = os.path.basename(dst).lower()
    m = re.search(r"(?:^|[._-])(160|240|320|640|1280)(?:\.?mp4$|[._-])", name)
    return int(m.group(1)) if m else None

def displaySize(video):
    w = int(video.get("width") or 0)
    h = int(video.get("height") or 0)
    sar = video.get("sample_aspect_ratio") or "1:1"
    try:
        a, b = (int(x) for x in sar.split(":"))
        if a > 0 and b > 0:
            w = round(w * a / b)
    except (ValueError, ZeroDivisionError):
        pass
    rotation = 0
    for side in video.get("side_data_list") or []:
        if "rotation" in side:
            rotation = int(side["rotation"])
    if not rotation:
        try:
            rotation = int((video.get("tags") or {}).get("rotate") or 0)
        except ValueError:
            rotation = 0
    if abs(rotation) % 180 == 90:
        w, h = h, w
    return w, h

def frameBrightness(src, atSec):

    r = subprocess.run(
        ["ffmpeg", "-v", "error", "-ss", f"{atSec:.3f}", "-i", src,
         "-frames:v", "1", "-vf", "scale=64:-2,format=gray",
         "-f", "rawvideo", "-"],
        capture_output=True)
    data = r.stdout
    if r.returncode != 0 or not data:
        return None
    mean = sum(data) / len(data)
    white = sum(1 for v in data if v > 200) / len(data)
    return mean, white

def probeDuration(src):
    r = subprocess.run(
        ["ffprobe", "-v", "quiet", "-show_entries", "format=duration",
         "-of", "csv=p=0", src],
        capture_output=True, text=True)
    try:
        return float(r.stdout.strip())
    except (ValueError, AttributeError):
        return 0.0

def main(argv):
    cyd = False
    args = []
    for a in argv[1:]:
        if a in ("cyd", "pcm8k"):
            cyd = True
        else:
            args.append(a)
    if len(args) < 2 or len(args) > 3:
        print("使い方: py makeBaselineMp4.py in.mp4 sample.mp4 [幅] [cyd]")
        print("例:     py makeBaselineMp4.py in.mp4 sample.mp4")
        print("例:     py makeBaselineMp4.py in.mp4 sample.mp4 1280")
        print("例:     py makeBaselineMp4.py in.mp4 sample.mp4 320 cyd")
        print("cyd: 音声をPCM 8kHz monoにする (CYD版用、既定はMP3 32kHz mono)")
        return 2
    src, dst = args[0], args[1]
    if os.path.abspath(src) == os.path.abspath(dst):
        print("入力と出力が同じです。別の名前を指定してください")
        return 2
    width = None
    height = None
    if len(args) == 3:
        m = re.fullmatch(r"(\d+)(?:x(\d+))?", args[2].lower())
        if not m:
            print("幅は 160 / 240 / 320 / 640 / 1280 か 320x180 の形で指定してください")
            return 2
        width = int(m.group(1))
        height = int(m.group(2)) if m.group(2) else None
    if width is None:
        width = inferWidth(dst) or 320
    if width <= 0 or width % 2 or (height is not None and (height <= 0 or height % 2)):
        print("幅・高さは正の偶数で指定してください")
        return 2
    for tool in ("ffmpeg", "ffprobe"):
        if not shutil.which(tool):
            print(f"{tool} が見つかりません。PATHへ入れてください")
            return 1

    streams = probe(src)
    videoIn = next((s for s in streams
                    if s.get("codec_type") == "video"
                    and not (s.get("disposition") or {}).get("attached_pic")), None)
    if videoIn is None:
        print("映像が見つかりません")
        return 1
    inW, inH = displaySize(videoIn)
    if inW <= 0 or inH <= 0:
        print("入力の画面の大きさが分かりません")
        return 1
    if height is None:
        height = max(2, round(width * inH / inW / 2) * 2)
    print(f"変換: {inW}x{inH} -> {width}x{height}")
    audio = next((s for s in streams if s.get("codec_type") == "audio"), None)

    if audio is None:
        audioArgs = ["-an"]
    elif cyd:
        audioArgs = ["-c:a", "pcm_s16le", "-ac", "1", "-ar", "8000"]
    else:
        audioArgs = ["-c:a", "libmp3lame", "-b:a", "64k", "-ac", "1", "-ar", "32000"]

    level = "3.1" if width <= 640 else "4.0"

    dur = probeDuration(src)
    first = frameBrightness(src, 0.0)
    last = frameBrightness(src, max(0.0, dur - 0.2)) if dur > 0.4 else None
    if first:
        print(f"最初のフレーム: 平均輝度={first[0]:.0f} 白={first[1]*100:.0f}%")
    if last:
        print(f"最後のフレーム: 平均輝度={last[0]:.0f} 白={last[1]*100:.0f}%")

    def tone(b):
        if b is None:
            return None
        mean, white = b
        if white >= 0.30 or mean >= 160:
            return "bright"
        if mean < 80:
            return "dark"
        return "middle"
    fades = []
    firstTone = tone(first)
    if firstTone == "dark":
        fades.append("fade=t=in:st=0:d=0.5:c=white")
        print("FI: 最初が暗め -> 白から黒へ入る (白->黒->動画)")
    elif firstTone == "bright":
        fades.append("fade=t=in:st=0:d=0.5:c=black")
        print("FI: 最初が明るい/白が多い -> 黒から入る (黒->白->動画)")
    else:
        print("FI: 最初は中間 -> 焼き込まない")
    lastTone = tone(last)
    if dur > 1.0 and lastTone == "bright":
        fades.append(f"fade=t=out:st={dur-0.5:.3f}:d=0.5:c=white")
        print("FO: 最後が白が多い -> 真っ白で出る")
    elif dur > 1.0 and lastTone == "dark":
        fades.append(f"fade=t=out:st={dur-0.5:.3f}:d=0.5:c=black")
        print("FO: 最後が暗め -> 真っ黒で出る")
    else:
        print("FO: 最後は中間 -> 焼き込まない")
    vf = f"scale={width}:{height}:flags=lanczos,setsar=1,fps=15"
    if fades:
        vf += "," + ",".join(fades)
    cmd = [
        "ffmpeg", "-y", "-i", src,
        "-map", "0:v:0", "-map", "0:a?",
        "-vf", vf,
        "-c:v", "libx264",
        "-profile:v", "baseline",
        "-level", level,
        "-x264-params", "cabac=0:bframes=0:ref=1:no-deblock=1",
        "-bf", "0",
        "-g", "15", "-keyint_min", "15", "-sc_threshold", "0",
        "-pix_fmt", "yuv420p",
        "-crf", "23", "-preset", "medium",
        *audioArgs,
        "-metadata:s:v:0", "rotate=0",
        "-movflags", "+faststart",
        "-f", "mov" if cyd and audio is not None else "mp4", dst,
    ]
    print(" ".join(cmd))
    r = subprocess.run(cmd)
    if r.returncode != 0:
        print("変換に失敗しました")
        return r.returncode

    out = probe(dst)
    video = next((s for s in out if s.get("codec_type") == "video"), {})
    audioOut = next((s for s in out if s.get("codec_type") == "audio"), None)
    print(f"出来上がり: {dst}")
    print(f"  video {video.get('width')}x{video.get('height')} "
          f"profile={video.get('profile')} codec={video.get('codec_name')}")
    if audioOut:
        print(f"  audio codec={audioOut.get('codec_name')} "
              f"rate={audioOut.get('sample_rate')} ch={audioOut.get('channels')}")
    else:
        print("  audio なし")
    if video.get("profile") != "Constrained Baseline":
        print("警告: Baselineになっていません")
        return 1
    if video.get("width") != width or video.get("height") != height:
        print(f"警告: 大きさが {width}x{height} になっていません")
        return 1
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv))
