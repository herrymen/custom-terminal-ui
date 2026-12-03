#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

MOCK_ONLY=false
VIDEO_FILE=""
for arg in "$@"; do
    if [[ "$arg" == "--mock-only" ]]; then
        MOCK_ONLY=true
    else
        VIDEO_FILE="$arg"
    fi
done

echo "[1/4] 准备网络与清理残留进程..."
sudo -v
sudo ip addr add 192.168.12.1/32 dev lo 2>/dev/null || true
sudo systemctl stop mosquitto 2>/dev/null || true
sudo pkill -9 mosquitto 2>/dev/null || true
pkill -f mock_video_streamer.py 2>/dev/null || true
pkill -f mock_server.py 2>/dev/null || true
pkill -f mock_server_rm27.py 2>/dev/null || true
rm -f /tmp/robogo_video_cutoff

if [[ "$MOCK_ONLY" == false ]]; then
    echo "[2/4] 增量编译 RoboGo..."
    cmake --build --preset release
fi

MOSQ_CONF="/tmp/robogo_mosquitto_$$.conf"
cat > "$MOSQ_CONF" << 'CONF'
listener 3333 0.0.0.0
allow_anonymous true
CONF

cleanup() {
    echo ""
    echo "[清理] 正在关闭所有后台模拟服务..."
    [[ -n "${MOCK_PID:-}" ]] && kill "$MOCK_PID" 2>/dev/null || true
    [[ -n "${VIDEO_PID:-}" ]] && pkill -P "$VIDEO_PID" 2>/dev/null || true
    [[ -n "${VIDEO_PID:-}" ]] && kill "$VIDEO_PID" 2>/dev/null || true
    [[ -n "${MOSQ_PID:-}" ]] && kill "$MOSQ_PID" 2>/dev/null || true
    rm -f "$MOSQ_CONF" /tmp/robogo_video_cutoff
    echo "[清理] 已全部退出。"
}
trap cleanup EXIT INT TERM

echo "[3/4] 启动 MQTT (3333) + 图传推流 (3334) + 模拟裁判系统..."
mosquitto -c "$MOSQ_CONF" >/tmp/robogo_mosquitto.log 2>&1 &
MOSQ_PID=$!
sleep 0.3

sed -i 's/192\.168\.12\.1/127.0.0.1/g' mock_server_rm27.py
if [[ -n "$VIDEO_FILE" ]]; then
    python3 mock_video_streamer.py "$VIDEO_FILE" >/tmp/robogo_video.log 2>&1 &
else
    python3 mock_video_streamer.py >/tmp/robogo_video.log 2>&1 &
fi
VIDEO_PID=$!

python3 mock_server_rm27.py &
MOCK_PID=$!
sleep 0.3

if [[ "$MOCK_ONLY" == true ]]; then
    echo "[就绪] 后台三大模拟服务已启动（按 Ctrl+C 全部停止）"
    wait
else
    echo "[4/4] 启动 RoboGo（关闭窗口或按 Ctrl+C 将自动清理所有后台服务）..."
    ./build/release/RoboGo
fi
