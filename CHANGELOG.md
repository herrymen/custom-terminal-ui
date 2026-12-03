# RoboMaster 2027 自定义终端演进记录 (`rm27-client`)

基于上游 `ACE-Algorithm/ACE_RM26_CustomClient`（基线 `8625389`）面向 **RMUC 2027 比赛规则手册 V1.0.0** 与 **通信协议 V1.0.0** 持续演进。

---

## `v0.5-rulebook-compliance` — RMUC 2027 规则手册四大硬伤与合规修复
- **黄牌合规全屏黑屏 & 红牌罚下横幅（规则 7.1.2）**：收到 `PenaltyInfo` 黄牌 (`1`) / 双方黄牌 (`2`) 时叠加延长黑屏遮挡倒计时并强制退出标点模式，遮挡期完全跳过图传视频、小地图与全部 UI 渲染；红牌 (`3`) 显示醒目顶部罚下横幅；到期、换局或断连自动清除。
- **远程回血精确金币公式 & 远程/本地兑换严格校验（规则 5.3.1 / 5.4.1 / 5.4.2）**：修复远程回血漏括号算错金币 Bug，改用无浮点误差整数公式 `50 + ((420 - t) + 2) / 3`；远程回血/买弹严格校验脱战与 `can_remote_*` 标志；远程买弹解绑输入框固定 `150` 金币；本地兑换拦截 `ammo <= 0`。
- **重装面板修正（规则 5.5.2 / 5.4.3）**：移除重装 (`1/101`) 的性能体系选择项（仅步兵适用）；补全科技核心装配三按钮 `开始装配(0) / 确认装配(1) / 取消装配(2)` 及 `basic_state` / 难度上限 / 四级互锁校验。
- **Mock 对齐 RM27 步兵属性表与黄牌联调**：`mock_server_rm27.py` 对齐表 5-17 / 5-18（Lv1~10 血量/功率优先、冷却/爆发优先，默认 Lv3 爆发 `Q0=190, 9/s` + 功率 `200HP, 70W`），实时响应并同步 `RobotPerformanceSelectionSync`，加入 6 秒脱战计时与 **`G` 键触发 5s 黄牌**测试。

## `v0.4-stage1-protocol-bugs` — 阶段一协议对齐与实战 Bug 清零
- **键鼠长按修复**：`keyboard_mouse_state_manager.cpp` 全部 16 个按键（`W/S/A/D/Shift/Ctrl/Q/E/R/F/G/Z/X/C/V/B`）统一改为 `ImGui::IsKeyDown`，消除 75Hz 上行长按抽搐。
- **小地图左下角原点（Y 向上）& 三套单位修正 & 队友标点绘制**：统一抽取 `FieldToScreen` / `ScreenToFieldMeters`，严格区分 `Radar (cm 2800×1500)`、`PathPlan (dm 280×150)`、`MapClick (m 28×15)` 并越界贴边；修正 `MapClickCmd` 10 倍缩放 Bug；渲染 `MapClickInfo`（点位攻/防/警/ASCII 与敌方标定双圈，`10s` 过期）并支持 `mock_server_rm27.py` 回环验证。
- **顶栏与事件协议补齐**：顶栏接入 `outpost_R/B_status` 四档阵地控制态与 `GameStatus.end_reason` 结算原因；修复 `Event 1` 击杀主宾语颠倒、翻译 `Event 5~8` 控制状态中文、修正 `GetRobotName` 基地编号 `10/110`。

## `v0.3-click-heat-overheat` — 真实左键热量、去假动画与 RM27 5.1.3 过热机制
- **去除假动画与无数据留空**：未接入裁判系统时保留 UI 面板骨架，数值显示 `--`、进度条置空，不画默认 60J 弧线或假告警；Mock 取消血量/经济/雷达等三角函数假动画。
- **左键实时开火热量**：`mock_server_rm27.py` 订阅 75Hz `KeyboardMouseControl`，支持单点与长按 10 发/s 真实加 17mm 热量、扣弹与按速率冷却。
- **RM27 5.1.3 Q0 断图传与 Q2 永久锁枪**：`Q1 > Q0` 锁枪并写 `/tmp/robogo_video_cutoff` 暂停 UDP 3334 图传推流直到 `Q1 == 0`（恢复时 IDR 对齐防花屏）；`Q1 >= Q2` 当局永久锁枪（客户端准星与状态栏持续告警，换局/退登复位）；提供 **`B` 键**（+110 热量测 Q2）与 **`V` 键**（换局复位）。

## `v0.2-rm27-protocol` — 全量 RM2026 → RM2027 V1.0.0 通信协议迁移
- 替换 `proto/messages.proto` 为完整 RM2027 V1.0.0（9 上行 + 23 下行），以 `protoc 35.0` 重新生成 C++ `protobuf-lite` (`gen/messages.pb.{h,cc}`) 与 Python (`messages_pb2.py`)。
- 移除 `DeployModeStatusSync` 与 `AirSupportStatusSync`（25 → 23 订阅）；阵容更新为 `重装(1/101) / 3号步兵(3/103) / 4号步兵(4/104) / 指挥手(6/106)`；重装承接装配与 `42mm` 权限显示；顶栏适配前哨 1000 / 基地 10000 / 累计控制度 CP / 4 地面作战槽位；`run_dev.sh` 切换至 `mock_server_rm27.py`。

## `v0.1-nvenc-streamer` — 硬件 NVENC 推流与初始 HUD 基线
- 升级 `mock_video_streamer.py`：自动探测 V4L2 USB 摄像头最高 MJPEG 分辨率（`1920×1080@30fps`），优先调用 RTX `hevc_nvenc` 低延迟编码（自动回退 `libx265`），含 2MB UDP 发送缓冲与关键帧保护；配套 `run_dev.sh` 一键启动脚本。
- 接入初始 RM27 步兵准星双弧 HUD 与机器人状态栏改造。

---

## 本地编译与联调

```bash
# 编译 Release
cmake --build build/release

# 启动开发联调（自动拉起 mosquitto + mock_server_rm27.py + mock_video_streamer.py + RoboGo）
./run_dev.sh /dev/video2
```
