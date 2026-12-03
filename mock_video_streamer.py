import os
import re
import select
import socket
import struct
import subprocess
import sys

TARGET_HOST = "127.0.0.1"
TARGET_PORT = 3334
MAX_PAYLOAD = 1392
VIDEO_CUTOFF_FLAG = "/tmp/robogo_video_cutoff"
START_CODE_RE = re.compile(b"\x00\x00\x00?\x01")
# H.265 Access Unit Delimiter：附加在帧尾，强制 RoboGo 的 av_parser_parse2 立即吐出当前帧解码
HEVC_AUD_TRAILER = b"\x00\x00\x00\x01\x46\x01\x50"


def probe_v4l2_caps(dev_path):
    res = subprocess.run(
        ["ffmpeg", "-hide_banner", "-f", "v4l2", "-list_formats", "all", "-i", dev_path],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
    )
    mjpeg_lines = [line for line in res.stdout.splitlines() if "mjpeg" in line.lower()]
    if mjpeg_lines:
        joined = " ".join(mjpeg_lines)
        if "1920x1080" in joined:
            return True, "1920x1080"
        if "1280x720" in joined:
            return True, "1280x720"
        return True, "640x480"
    return False, "640x480"


def probe_hevc_nvenc(enc_args):
    cmd = [
        "ffmpeg", "-hide_banner", "-loglevel", "error",
        "-f", "lavfi", "-i", "color=black:s=256x256:r=30",
        "-frames:v", "1", *enc_args, "-f", "hevc", "-"
    ]
    res = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    if res.returncode != 0 and res.stderr:
        print(f"[VideoMock] hevc_nvenc 不可用，自动回退 libx265: {res.stderr.strip()}", flush=True)
    return res.returncode == 0


def is_camera_source(source):
    return source == "cam" or (source is not None and source.startswith("/dev/video"))


def is_keyframe(frame_bytes):
    for m in START_CODE_RE.finditer(frame_bytes):
        idx = m.end()
        if idx < len(frame_bytes):
            nal_type = (frame_bytes[idx] >> 1) & 0x3F
            if nal_type in (19, 20, 21):  # IDR_W_RADL / IDR_N_LP / CRA_NUT
                return True
    return False


def build_ffmpeg_cmd(source=None):
    default_bitrate = "8M"
    default_bufsize = "1500k"
    res_label = "1280x720"

    if is_camera_source(source):
        dev = "/dev/video0" if source == "cam" else source
        use_mjpeg, auto_res = probe_v4l2_caps(dev)
        res = os.environ.get("CAM_RES", auto_res)
        fps = os.environ.get("CAM_FPS", "30")
        res_label = f"{res} @ {fps}fps"
        if res == "1280x720":
            default_bitrate, default_bufsize = "5M", "1000k"
        elif res == "640x480":
            default_bitrate, default_bufsize = "3M", "600k"

        fmt_args = ["-input_format", "mjpeg"] if use_mjpeg else []
        input_args = [
            "-analyzeduration", "100000",
            "-fflags", "nobuffer+discardcorrupt", "-flags", "low_delay",
            "-avioflags", "direct",
            "-thread_queue_size", "4",
            "-f", "v4l2", *fmt_args,
            "-framerate", fps, "-video_size", res, "-i", dev,
            "-vsync", "0",
        ]
    elif source:
        res_label = "1280x720 @ 30fps"
        default_bitrate, default_bufsize = "6M", "1200k"
        input_args = ["-re", "-stream_loop", "-1", "-i", source, "-vf", "fps=30,scale=1280:720"]
    else:
        res_label = "1280x720 @ 30fps"
        default_bitrate, default_bufsize = "6M", "1200k"
        input_args = ["-re", "-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=30"]

    bitrate = os.environ.get("CAM_BITRATE", default_bitrate)
    nvenc_args = [
        "-c:v", "hevc_nvenc",
        "-preset", "p2",
        "-tune", "ull",
        "-zerolatency", "1",
        "-rc", "cbr",
        "-b:v", bitrate,
        "-maxrate", bitrate,
        "-bufsize", default_bufsize,
        "-g", "15",
        "-bf", "0",
        "-rc-lookahead", "0",
        "-pix_fmt", "yuv420p",
    ]

    if os.environ.get("FORCE_CPU") != "1" and probe_hevc_nvenc(nvenc_args):
        enc_args = nvenc_args
        enc_name = f"hevc_nvenc ({bitrate})"
    else:
        x265_params = (
            "keyint=15:min-keyint=15:repeat-headers=1:bframes=0:slices=1:"
            "frame-threads=1:rc-lookahead=0:scenecut=0:sao=0:crf=21:log-level=error"
        )
        enc_args = [
            "-c:v", "libx265",
            "-preset", "ultrafast",
            "-tune", "zerolatency",
            "-pix_fmt", "yuv420p",
            "-x265-params", x265_params,
        ]
        enc_name = "libx265 (CPU)"

    cmd = [
        "ffmpeg",
        "-loglevel", "error",
        *input_args,
        *enc_args,
        "-flush_packets", "1",
        "-f", "hevc",
        "pipe:1",
    ]
    return cmd, f"{res_label}, 编码器: {enc_name}"


def send_frame(sock, frame_id, frame_bytes):
    payload_with_aud = frame_bytes + HEVC_AUD_TRAILER
    total_bytes = len(payload_with_aud)
    shard_id = 0
    for offset in range(0, total_bytes, MAX_PAYLOAD):
        payload = payload_with_aud[offset:offset + MAX_PAYLOAD]
        header = struct.pack("!HHI", frame_id & 0xFFFF, shard_id & 0xFFFF, total_bytes)
        sock.sendto(header + payload, (TARGET_HOST, TARGET_PORT))
        shard_id += 1


def main():
    source = sys.argv[1] if len(sys.argv) > 1 else None
    live_cam = is_camera_source(source)
    cmd, info = build_ffmpeg_cmd(source)
    print(f"[VideoMock] 极速推流 -> {TARGET_HOST}:{TARGET_PORT} (源: {source or '内置测试画面'}, {info})", flush=True)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 2 * 1024 * 1024)
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, bufsize=0)
    fd = proc.stdout.fileno()

    buf = bytearray()
    current_frame = bytearray()
    completed_frames = []
    frame_id = 0
    has_vcl = False
    wait_for_keyframe = False

    def process_nal(nal_with_sc, sc_len):
        nonlocal has_vcl
        if len(nal_with_sc) <= sc_len:
            return
        nal_header = nal_with_sc[sc_len]
        nal_type = (nal_header >> 1) & 0x3F
        is_vcl = nal_type < 32
        is_first_slice = is_vcl and len(nal_with_sc) >= sc_len + 3 and ((nal_with_sc[sc_len + 2] & 0x80) != 0)
        is_au_boundary = nal_type in (32, 33, 34, 35, 39)

        if has_vcl and (is_au_boundary or is_first_slice):
            completed_frames.append(bytes(current_frame))
            current_frame.clear()
            has_vcl = False

        current_frame.extend(nal_with_sc)
        if is_vcl:
            has_vcl = True

    def flush_completed():
        nonlocal frame_id, wait_for_keyframe
        if not completed_frames:
            return
        # RM27 5.1.3 超热量断图传：暂停发送 UDP 3334，继续排空管道，恢复时对齐最新 IDR 关键帧防花屏
        if os.path.exists(VIDEO_CUTOFF_FLAG):
            completed_frames.clear()
            wait_for_keyframe = True
            return
        if live_cam and len(completed_frames) > 2:
            kf_idx = None
            for i in range(len(completed_frames) - 1, -1, -1):
                if is_keyframe(completed_frames[i]):
                    kf_idx = i
                    break
            frames_to_send = completed_frames[kf_idx:] if kf_idx is not None else completed_frames
        else:
            frames_to_send = completed_frames
        for f in frames_to_send:
            if wait_for_keyframe:
                if not is_keyframe(f):
                    continue
                wait_for_keyframe = False
            frame_id = (frame_id + 1) & 0xFFFF
            send_frame(sock, frame_id, f)
        completed_frames.clear()

    try:
        while True:
            ready, _, _ = select.select([fd], [], [], 0.005)
            if ready:
                for _ in range(16):
                    chunk = os.read(fd, 65536)
                    if not chunk:
                        return
                    buf.extend(chunk)
                    r2, _, _ = select.select([fd], [], [], 0)
                    if not r2:
                        break

                matches = list(START_CODE_RE.finditer(buf))
                if len(matches) >= 2:
                    for i in range(len(matches) - 1):
                        s, e = matches[i].start(), matches[i + 1].start()
                        sc_len = matches[i].end() - s
                        process_nal(bytes(buf[s:e]), sc_len)
                    del buf[:matches[-1].start()]
                flush_completed()
            else:
                m = START_CODE_RE.search(buf)
                if m and len(buf) > m.end():
                    process_nal(bytes(buf[m.start():]), m.end() - m.start())
                    buf.clear()
                if has_vcl and current_frame:
                    completed_frames.append(bytes(current_frame))
                    current_frame.clear()
                    has_vcl = False
                flush_completed()
    except KeyboardInterrupt:
        print("\n[VideoMock] 已停止推流", flush=True)
    finally:
        proc.terminate()
        sock.close()


if __name__ == "__main__":
    main()
