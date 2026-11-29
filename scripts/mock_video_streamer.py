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
START_CODE_RE = re.compile(b"\x00\x00\x00?\x01")
# H.265 Access Unit Delimiter：附加在帧尾，强制 RoboGo 的 av_parser_parse2 立即吐出当前帧解码
HEVC_AUD_TRAILER = b"\x00\x00\x00\x01\x46\x01\x50"


def probe_v4l2_mjpeg(dev_path):
    res = subprocess.run(
        ["ffmpeg", "-hide_banner", "-f", "v4l2", "-list_formats", "all", "-i", dev_path],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
    )
    return "mjpeg" in res.stdout.lower()


def is_camera_source(source):
    return source == "cam" or (source is not None and source.startswith("/dev/video"))


def build_ffmpeg_cmd(source=None):
    if is_camera_source(source):
        dev = "/dev/video0" if source == "cam" else source
        fmt_args = ["-input_format", "mjpeg"] if probe_v4l2_mjpeg(dev) else []
        input_args = [
            "-analyzeduration", "100000",
            "-fflags", "nobuffer+discardcorrupt", "-flags", "low_delay",
            "-avioflags", "direct",
            "-thread_queue_size", "1",
            "-f", "v4l2", *fmt_args,
            "-framerate", "30", "-video_size", "640x480", "-i", dev,
            "-vf", "select='not(mod(n,2))',scale=480:360:flags=bicubic",
            "-vsync", "0",
        ]
        x265_params = (
            "keyint=1:min-keyint=1:repeat-headers=1:bframes=0:slices=1:"
            "frame-threads=1:pools=2:rc-lookahead=0:scenecut=0:sao=0:crf=25:log-level=error"
        )
    elif source:
        input_args = ["-re", "-stream_loop", "-1", "-i", source, "-vf", "fps=25,scale=960:540"]
        x265_params = "keyint=25:min-keyint=25:repeat-headers=1:bframes=0:slices=1:frame-threads=1:crf=28:log-level=error"
    else:
        input_args = ["-re", "-f", "lavfi", "-i", "testsrc2=size=960x540:rate=25"]
        x265_params = "keyint=25:min-keyint=25:repeat-headers=1:bframes=0:slices=1:frame-threads=1:log-level=error"

    return [
        "ffmpeg",
        "-loglevel", "error",
        *input_args,
        "-c:v", "libx265",
        "-preset", "ultrafast",
        "-tune", "zerolatency",
        "-pix_fmt", "yuv420p",
        "-x265-params", x265_params,
        "-flush_packets", "1",
        "-f", "hevc",
        "pipe:1",
    ]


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
    cmd = build_ffmpeg_cmd(source)
    print(f"[VideoMock] 极速推流 -> {TARGET_HOST}:{TARGET_PORT} (源: {source or '内置测试画面'})", flush=True)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, bufsize=0)
    fd = proc.stdout.fileno()

    buf = bytearray()
    current_frame = bytearray()
    completed_frames = []
    frame_id = 0
    has_vcl = False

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
        nonlocal frame_id
        if not completed_frames:
            return
        frames_to_send = [completed_frames[-1]] if live_cam else completed_frames
        for f in frames_to_send:
            frame_id = (frame_id + 1) & 0xFFFF
            send_frame(sock, frame_id, f)
        completed_frames.clear()

    try:
        while True:
            ready, _, _ = select.select([fd], [], [], 0.002)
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
