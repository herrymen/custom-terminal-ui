# RoboMaster 2027 自定义终端开发与调试归档

本仓库完整归档了基于 **[ACE-Algorithm/ACE_RM26_CustomClient](https://github.com/ACE-Algorithm/ACE_RM26_CustomClient)**（C++ / GLFW / Vulkan / ImGui）进行编译排障、本地全链路无硬件调试（MQTT 裁判系统模拟 + USB 摄像头低延迟 HEVC 图传模拟）、**RoboMaster 2027 规则与通信协议 V1.0.0 迁移**，以及 **步兵 P0 战斗 HUD 改造** 的全过程技术对话与产出源码。

---

## 目录结构

```text
├── docs/
│   └── conversation.md              # 完整技术问答全记录（编译踩坑、UI选型对比表、RM27规则解读、调试全流程）
├── proto/
│   └── messages_rm27.proto          # RoboMaster 2027 自定义终端通信协议 V1.0.0 完整定义
├── scripts/
│   ├── run_dev.sh                   # 一键增量编译 + 启动 MQTT(3333) + 图传推流(3334) + 模拟裁判数据 + 客户端
│   ├── mock_video_streamer.py       # 零积压低延迟 H.265 图传推流器（支持 USB 摄像头 cam / 本地视频 / 内置测试源）
│   ├── mock_server.py               # RM26 协议本地模拟裁判系统脚本
│   └── mock_server_rm27.py          # RM27 新协议本地模拟裁判系统脚本（含控制度、8台机器人、重装42mm权限）
└── src_patches/
    ├── infantry_custom_telemetry.h  # 0x0310 (CustomByteBlock) 车载电控/视觉 <-> 自定义终端 32字节通信结构体
    ├── crosshair.cpp                # RM27 步兵 P0 中央战斗准星层（Q0/Q2双红线热量弧 + 60J缓冲能量弧 + 断图传倒计时）
    └── robot_status_panel.cpp       # RM27 步兵 P0 状态面板（25m/s射速防锁枪预警 + 模块离线分级告警）
```

---

## 核心踩坑与经验速查

1. **CMake 版本甜点**：
   - Ubuntu 22.04 默认 `CMake 3.22` 缺少 `DOWNLOAD_EXTRACT_TIMESTAMP`（需 `>= 3.24`）；
   - 最新 `CMake 4.x` 对 `source_group(TREE ...)` 做严格目录前缀校验，会导致旧版 `Boost.Locale` 报错；
   - **最佳方案**：`pip install "cmake<4"`（使用 `CMake 3.31.x`）并执行 `hash -r` 刷新 bash 路径缓存。
2. **图传硬解与软解回退**：
   - 虚拟机无直通 NVIDIA 显卡时提示 `Cannot load libnvcuvid.so.1` 属正常现象，`VideoDecoder` 会自动回退到 CPU `hevc` 软解；赛场使用 Linux + NVIDIA 独显物理机安装官方驱动后自动启用 `hevc_cuvid` 硬解。
3. **本地一键联调（Linux / Ubuntu）**：
   - 将 `scripts/` 下的脚本放到 `ACE_RM26_CustomClient` 根目录后：
     ```bash
     chmod +x run_dev.sh
     ./run_dev.sh          # 内置彩色动态测试源
     ./run_dev.sh cam      # 使用 /dev/video0 USB 摄像头实时模拟图传
     ./run_dev.sh demo.mp4 # 使用本地视频循环推流
     ```
   - 进入界面后按 `I` 切换 `UDP反转` 恢复色彩，按 `Esc` 释放 FPS 鼠标锁定并呼出设置面板。

详细排查思路、UI 框架横向对比表与 RM2027 协议迁移逐字段对照请查阅 **[docs/conversation.md](docs/conversation.md)**。
