import math
import os
import threading
import time
import paho.mqtt.client as mqtt
import messages_pb2 as pb

BROKER_HOST = "127.0.0.1"
BROKER_PORT = 3333
VIDEO_CUTOFF_FLAG = "/tmp/robogo_video_cutoff"
KEY_G_MASK = 1 << 10  # G 键：调试触发 5 秒黄牌（连按叠加黑屏时长）
KEY_V_MASK = 1 << 14  # V 键：调试一键复位（新开一局，清除热量与锁定）
KEY_B_MASK = 1 << 15  # B 键：调试瞬间注入 +110 热量（用于触发 Q2 永久锁定）

# RMUC 2027 表 5-17 步兵机器人底盘属性: level(1..10) -> (max_health, max_power)
INFANTRY_CHASSIS_TABLE = {
    1: {  # 1 = 血量优先
        1: (200, 45), 2: (225, 50), 3: (250, 55), 4: (275, 60), 5: (300, 65),
        6: (325, 70), 7: (350, 75), 8: (375, 80), 9: (400, 90), 10: (400, 100),
    },
    2: {  # 2 = 功率优先
        1: (150, 60), 2: (175, 65), 3: (200, 70), 4: (225, 75), 5: (250, 80),
        6: (275, 85), 7: (300, 90), 8: (325, 95), 9: (350, 100), 10: (400, 100),
    },
}

# RMUC 2027 表 5-18 步兵机器人 17mm 发射机构属性: level(1..10) -> (max_heat, cool_rate)
INFANTRY_SHOOTER_TABLE = {
    1: {  # 1 = 冷却优先
        1: (40, 12.0), 2: (48, 14.0), 3: (56, 16.0), 4: (64, 18.0), 5: (72, 20.0),
        6: (80, 22.0), 7: (88, 24.0), 8: (96, 26.0), 9: (104, 28.0), 10: (120, 30.0),
    },
    2: {  # 2 = 爆发优先
        1: (170, 5.0), 2: (180, 7.0), 3: (190, 9.0), 4: (200, 11.0), 5: (210, 12.0),
        6: (220, 13.0), 7: (230, 14.0), 8: (240, 16.0), 9: (250, 18.0), 10: (260, 20.0),
    },
}


def calc_remote_heal_gold_cost(stage_countdown_sec: int) -> int:
    clamped = max(0, min(420, int(stage_countdown_sec)))
    return 50 + ((420 - clamped) + 2) // 3


def set_video_cutoff_flag(enabled: bool, flag_path: str = VIDEO_CUTOFF_FLAG):
    if enabled:
        if not os.path.exists(flag_path):
            with open(flag_path, "w", encoding="utf-8") as f:
                f.write("overheat\n")
    else:
        try:
            os.remove(flag_path)
        except FileNotFoundError:
            pass


def build_map_click_info_from_cmd(cmd: pb.MapClickCmd) -> pb.MapClickInfo:
    return pb.MapClickInfo(
        is_send_all=cmd.is_send_all,
        robot_id=cmd.robot_id,
        mode=cmd.mode,
        enemy_id=cmd.enemy_id,
        ascii=cmd.ascii,
        type=cmd.type,
        map_x=cmd.map_x,
        map_y=cmd.map_y,
    )


class MockRefereeState:
    def __init__(self, flag_path: str | None = VIDEO_CUTOFF_FLAG, level: int = 3):
        self.lock = threading.Lock()
        self.flag_path = flag_path
        self.robot_id = 3
        self.level = max(1, min(10, level))
        self.buf_e = 60
        self.max_buffer_energy = 60
        # 默认 Lv3 爆发优先 (Q0=190, 9/s) + 功率优先 (200HP, 70W)，便于手感调试
        self.shooter_mode = 2          # 1=冷却优先, 2=爆发优先
        self.chassis_mode = 2          # 1=血量优先, 2=功率优先
        self.max_health, self.max_power = INFANTRY_CHASSIS_TABLE[self.chassis_mode][self.level]
        self.max_heat, self.cool_rate = INFANTRY_SHOOTER_TABLE[self.shooter_mode][self.level]
        self.hp = self.max_health
        self.heat = 0.0
        self.remaining_ammo = 300
        self.total_fired = 0
        self.last_fire_rate = 0.0
        self.economy = 800
        self.current_round = 1
        self.stage_countdown_sec = 420
        self.ooc_timer = 0.0           # 0 表示脱战，射击后置为 6.0s 倒计时

        # RM2027 5.1.3 严格锁存状态
        self.overheat_cutoff = False   # Q1 > Q0 触发：锁枪 + 断开图传，直到 Q1 == 0 才解除
        self.perm_locked = False       # Q1 >= Q2 触发：当局发射机构永久锁定
        self.penalty_count = 0
        self.pending_penalties = []    # 待发 PenaltyInfo: [(penalty_type, effect_sec, total_num), ...]

        self.left_down = False
        self.prev_g_down = False
        self.prev_b_down = False
        self.prev_v_down = False
        self.pending_clicks = 0
        self.pending_yellow_cards = 0  # G 键触发 5s 黄牌次数
        self.pending_heat_bursts = 0   # B 键触发次数
        self.pending_reset = False     # V 键复位标志
        self.fire_accum = 0.0
        self.fire_interval = 0.1       # 10 发/s
        self.heat_per_shot = 10.0      # 17mm 每发 +10 热量
        self.last_kbm_time = 0.0

    def _sync_cutoff_flag(self):
        if self.flag_path:
            set_video_cutoff_flag(self.overheat_cutoff, self.flag_path)

    def _apply_performance_table(self):
        old_max_hp = self.max_health
        self.max_health, self.max_power = INFANTRY_CHASSIS_TABLE[self.chassis_mode][self.level]
        self.max_heat, self.cool_rate = INFANTRY_SHOOTER_TABLE[self.shooter_mode][self.level]
        if self.max_health > old_max_hp:
            self.hp = min(self.max_health, self.hp + (self.max_health - old_max_hp))
        else:
            self.hp = min(self.hp, self.max_health)

    def on_kbm(self, left_button_down: bool, keyboard_value: int = 0, now: float | None = None):
        ts = time.monotonic() if now is None else now
        g_down = bool(keyboard_value & KEY_G_MASK)
        b_down = bool(keyboard_value & KEY_B_MASK)
        v_down = bool(keyboard_value & KEY_V_MASK)
        with self.lock:
            self.last_kbm_time = ts
            if left_button_down and not self.left_down:
                self.pending_clicks += 1
                self.fire_accum = 0.0
            self.left_down = left_button_down

            if g_down and not self.prev_g_down:
                self.pending_yellow_cards += 1
            self.prev_g_down = g_down

            if b_down and not self.prev_b_down:
                self.pending_heat_bursts += 1
            self.prev_b_down = b_down

            if v_down and not self.prev_v_down:
                self.pending_reset = True
            self.prev_v_down = v_down

    def on_common_command(self, cmd_type: int, param: int):
        with self.lock:
            if cmd_type == 1 and param > 0 and param % 10 == 0:
                if self.economy >= param:
                    self.economy -= param
                    self.remaining_ammo += param
            elif cmd_type == 5:
                if self.ooc_timer <= 0.0 and self.economy >= 150:
                    self.economy -= 150
                    self.remaining_ammo += 100
            elif cmd_type == 6:
                cost = calc_remote_heal_gold_cost(self.stage_countdown_sec)
                if self.ooc_timer <= 0.0 and self.economy >= cost:
                    self.economy -= cost
                    self.hp = min(self.max_health, self.hp + round(self.max_health * 0.6))

    def on_performance_selection(self, shooter: int, chassis: int):
        with self.lock:
            if shooter in INFANTRY_SHOOTER_TABLE:
                self.shooter_mode = shooter
            if chassis in INFANTRY_CHASSIS_TABLE:
                self.chassis_mode = chassis
            self._apply_performance_table()
            print(
                f"[RM27 Mock] 切换性能体系 shooter={self.shooter_mode}(Q0={self.max_heat}, 冷{self.cool_rate}/s) "
                f"chassis={self.chassis_mode}(HP={self.max_health}, {self.max_power}W)",
                flush=True,
            )

    def step(self, dt: float, now: float | None = None):
        ts = time.monotonic() if now is None else now
        with self.lock:
            # 超过 250ms 未收到 75Hz 键鼠包（如按 Esc 退出比赛模式）则自动松开按键防卡键
            if self.last_kbm_time > 0.0 and (ts - self.last_kbm_time) > 0.25:
                self.left_down = False
                self.prev_g_down = False
                self.prev_b_down = False
                self.prev_v_down = False
                self.fire_accum = 0.0

            # V 键一键复位（模拟新开一局，客户端随之自动清除锁存与判罚）
            if self.pending_reset:
                self.pending_reset = False
                self.pending_clicks = 0
                self.pending_yellow_cards = 0
                self.pending_heat_bursts = 0
                self.fire_accum = 0.0
                self.heat = 0.0
                self.hp = self.max_health
                self.ooc_timer = 0.0
                self.remaining_ammo = 300
                self.total_fired = 0
                self.last_fire_rate = 0.0
                self.overheat_cutoff = False
                self.perm_locked = False
                self.current_round += 1
                self._sync_cutoff_flag()
                print(f"[RM27 Mock] V 键触发复位 -> 第 {self.current_round} 局（热量/锁定/判罚/图传已恢复）", flush=True)

            # 脱战 6 秒倒计时
            self.ooc_timer = max(0.0, self.ooc_timer - dt)

            # 1. 按冷却速率降温
            self.heat = max(0.0, self.heat - self.cool_rate * dt)

            # 2. 若热量归零，解除 Q0 断图传/临时锁枪（Q2 永久锁枪不解除）
            if self.overheat_cutoff and self.heat <= 0.0:
                self.overheat_cutoff = False
                self._sync_cutoff_flag()
                print("[RM27 Mock] 热量归零 -> 恢复图传推流", flush=True)

            # 3. 处理左键开火（严格遵循 RM27 5.1.3：处于 Q0 锁枪断图传或 Q2 永久锁枪期间禁止开火）
            shots = 0
            if self.overheat_cutoff or self.perm_locked:
                self.pending_clicks = 0
                self.fire_accum = 0.0
            elif self.pending_clicks > 0:
                shots += self.pending_clicks
                self.pending_clicks = 0
                self.fire_accum = 0.0
            elif self.left_down:
                self.fire_accum += dt
                while self.fire_accum >= self.fire_interval - 1e-9:
                    self.fire_accum -= self.fire_interval
                    shots += 1
            else:
                self.fire_accum = 0.0

            q0_heat = float(self.max_heat)
            q2_heat = q0_heat + 100.0
            for _ in range(shots):
                if self.remaining_ammo <= 0:
                    break
                self.remaining_ammo -= 1
                self.total_fired += 1
                self.heat += self.heat_per_shot
                self.last_fire_rate = 24.2
                self.ooc_timer = 6.0
                # 单 tick 内一旦越过 Q0 立刻停止本 tick 后续发弹
                if self.heat > q0_heat:
                    break

            # 4. G 键测试：每次发送 5 秒黄牌警告（验证全屏合规黑屏与叠加时长）
            if self.pending_yellow_cards > 0:
                yc_cnt = self.pending_yellow_cards
                self.pending_yellow_cards = 0
                for _ in range(yc_cnt):
                    self.penalty_count += 1
                    self.pending_penalties.append((1, 5, self.penalty_count))
                print(f"[RM27 Mock] G 键触发黄牌 x{yc_cnt}（每次 5s 黑屏遮挡）", flush=True)

            # 5. B 键测试：每次瞬间注入 +110 热量（用于测 Q2 永久锁定）
            if self.pending_heat_bursts > 0:
                burst_cnt = self.pending_heat_bursts
                self.pending_heat_bursts = 0
                self.heat = min(q2_heat + 10.0, self.heat + 110.0 * burst_cnt)
                print(f"[RM27 Mock] B 键注入 +{110 * burst_cnt} 热量 -> current_heat={self.heat:.1f}", flush=True)

            # 6. 检查 Q0 / Q2 双红线锁存
            if self.heat > q0_heat and not self.overheat_cutoff:
                self.overheat_cutoff = True
                self.penalty_count += 1
                effect_sec = int(math.ceil(self.heat / max(self.cool_rate, 0.1)))
                self.pending_penalties.append((5, effect_sec, self.penalty_count))
                self._sync_cutoff_flag()
                print(f"[RM27 Mock] 超热量 Q1({self.heat:.1f}) > Q0({q0_heat:.0f}) -> 锁枪 + 断开图传 (~{effect_sec}s)", flush=True)

            if self.heat >= q2_heat and not self.perm_locked:
                self.perm_locked = True
                self.overheat_cutoff = True
                self.penalty_count += 1
                self.pending_penalties.append((5, 0, self.penalty_count))
                self._sync_cutoff_flag()
                print(f"[RM27 Mock] 严重超热量 Q1({self.heat:.1f}) >= Q2({q2_heat:.0f}) -> 发射机构当局永久锁定!", flush=True)

            penalties = self.pending_penalties
            self.pending_penalties = []

            return {
                "hp": self.hp,
                "max_health": self.max_health,
                "max_power": self.max_power,
                "heat": self.heat,
                "max_heat": self.max_heat,
                "cool_rate": self.cool_rate,
                "buf_e": self.buf_e,
                "max_buffer_energy": self.max_buffer_energy,
                "remaining_ammo": self.remaining_ammo,
                "total_fired": self.total_fired,
                "last_fire_rate": self.last_fire_rate,
                "economy": self.economy,
                "shooter_mode": self.shooter_mode,
                "chassis_mode": self.chassis_mode,
                "level": self.level,
                "is_out_of_combat": self.ooc_timer <= 0.0,
                "out_of_combat_countdown": int(math.ceil(self.ooc_timer)),
                "current_round": self.current_round,
                "overheat_cutoff": self.overheat_cutoff,
                "perm_locked": self.perm_locked,
                "penalties": penalties,
            }


def main():
    set_video_cutoff_flag(False)
    sim = MockRefereeState(flag_path=VIDEO_CUTOFF_FLAG)

    try:
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="mock_rm27_server")
    except AttributeError:
        client = mqtt.Client(client_id="mock_rm27_server")

    def on_connect(cli, userdata, flags, reason_code, properties=None):
        print(f"[RM27 Mock] 已连接 {BROKER_HOST}:{BROKER_PORT} (rc={reason_code}) | 左键开火 | G:5s黄牌 | B:+110热量测Q2 | V:复位", flush=True)
        for t in [
            "KeyboardMouseControl",
            "MapClickCmd",
            "CommonCommand",
            "RobotPerformanceSelectionCommand",
            "AssemblyCommand",
            "RuneActivateCommand",
            "DartCommand",
            "SentryCtrlCommand",
        ]:
            cli.subscribe(t)

    def on_message(cli, userdata, msg):
        if msg.topic == "KeyboardMouseControl":
            kbm = pb.KeyboardMouseControl()
            kbm.ParseFromString(msg.payload)
            sim.on_kbm(kbm.left_button_down, kbm.keyboard_value)
            return

        if msg.topic == "CommonCommand":
            cmd = pb.CommonCommand()
            cmd.ParseFromString(msg.payload)
            sim.on_common_command(cmd.cmd_type, cmd.param)
        elif msg.topic == "RobotPerformanceSelectionCommand":
            cmd = pb.RobotPerformanceSelectionCommand()
            cmd.ParseFromString(msg.payload)
            sim.on_performance_selection(cmd.shooter, cmd.chassis)
        elif msg.topic == "MapClickCmd":
            cmd = pb.MapClickCmd()
            cmd.ParseFromString(msg.payload)
            info = build_map_click_info_from_cmd(cmd)
            cli.publish("MapClickInfo", info.SerializeToString(), qos=0)
            print(
                f"[RM27 地图标点] type={cmd.type} mode={cmd.mode} "
                f"pos=({cmd.map_x:.2f}m, {cmd.map_y:.2f}m) enemy={cmd.enemy_id} -> 已回环 MapClickInfo",
                flush=True,
            )
            return
        print(f"[RM27 上行指令] topic={msg.topic}, bytes={len(msg.payload)}", flush=True)

    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(BROKER_HOST, BROKER_PORT, keepalive=30)
    client.loop_start()

    tick = 0
    dt = 0.1
    try:
        while True:
            snap = sim.step(dt)

            dyn = pb.RobotDynamicStatus(
                current_health=snap["hp"],
                current_heat=snap["heat"],
                last_projectile_fire_rate=snap["last_fire_rate"],
                current_buffer_energy=snap["buf_e"],
                current_experience=320,
                experience_for_upgrade=230,
                total_projectiles_fired=snap["total_fired"],
                remaining_ammo=snap["remaining_ammo"],
                is_out_of_combat=snap["is_out_of_combat"],
                out_of_combat_countdown=snap["out_of_combat_countdown"],
                can_remote_heal=snap["is_out_of_combat"],
                can_remote_ammo=snap["is_out_of_combat"],
            )
            client.publish("RobotDynamicStatus", dyn.SerializeToString(), qos=0)

            for ptype, effect_sec, total_num in snap["penalties"]:
                pen = pb.PenaltyInfo(
                    penalty_type=ptype,
                    penalty_effect_sec=effect_sec,
                    total_penalty_num=total_num,
                )
                client.publish("PenaltyInfo", pen.SerializeToString(), qos=0)

            if tick % 2 == 0:
                sec = tick // 10
                countdown_sec = max(0, 420 - sec)
                sim.stage_countdown_sec = countdown_sec
                game = pb.GameStatus(
                    current_round=snap["current_round"], total_rounds=3,
                    red_score=0, blue_score=0,
                    current_stage=4,
                    stage_countdown_sec=countdown_sec,
                    stage_elapsed_sec=sec,
                    is_paused=False, game_result=255, end_reason=255,
                )
                client.publish("GameStatus", game.SerializeToString(), qos=0)

            if tick % 10 == 0:
                unit = pb.GlobalUnitStatus(
                    base_health=10000, base_status=0, base_shield=1,
                    outpost_R_health=1000, outpost_R_status=1,
                    enemy_base_health=10000, enemy_base_status=0, enemy_base_shield=1,
                    outpost_B_health=1000, outpost_B_status=4,
                    robot_health=[450, snap["hp"], 200, 400, 450, 200, 200, 400],
                    robot_bullets=[20, snap["remaining_ammo"], 200, 400],
                    total_damage_ally=0,
                    total_damage_enemy=0,
                    total_CP_ally=0,
                    total_CP_enemy=0,
                )
                client.publish("GlobalUnitStatus", unit.SerializeToString(), qos=0)

                client.publish("GlobalLogisticsStatus", pb.GlobalLogisticsStatus(
                    remaining_economy=snap["economy"],
                    total_economy_obtained=snap["economy"],
                    tech_level=1, encryption_level=1,
                ).SerializeToString(), qos=0)

                client.publish("RobotStaticStatus", pb.RobotStaticStatus(
                    connection_state=1, field_state=0, alive_state=1,
                    robot_id=3, robot_type=3,
                    performance_system_shooter=snap["shooter_mode"],
                    performance_system_chassis=snap["chassis_mode"],
                    level=snap["level"], max_health=snap["max_health"],
                    max_heat=snap["max_heat"], heat_cooldown_rate=snap["cool_rate"],
                    max_power=snap["max_power"], max_buffer_energy=snap["max_buffer_energy"],
                    max_chassis_energy=200,
                ).SerializeToString(), qos=0)

                client.publish("RobotPerformanceSelectionSync", pb.RobotPerformanceSelectionSync(
                    shooter=snap["shooter_mode"],
                    chassis=snap["chassis_mode"],
                    sentry_control=0,
                ).SerializeToString(), qos=0)

                client.publish("RobotModuleStatus", pb.RobotModuleStatus(
                    power_manager=1, rfid=1, light_strip=1, small_shooter=1,
                    big_shooter=0, uwb=1, armor=1, video_transmission=1,
                    capacitor=1, main_controller=1, modular_42mm=1,
                ).SerializeToString(), qos=0)

                client.publish("RobotPosition", pb.RobotPosition(
                    x=14.0, y=7.5, z=0.0, yaw=0.0, robot_id=3,
                ).SerializeToString(), qos=0)

                radar = pb.RadarInfoToClient(robots_info=[
                    pb.RadarSingleRobotInfo(target_pos_x=2200, target_pos_y=750, is_high_light=0),
                    pb.RadarSingleRobotInfo(target_pos_x=1800, target_pos_y=500, is_high_light=0),
                    pb.RadarSingleRobotInfo(target_pos_x=1900, target_pos_y=1000, is_high_light=0),
                    pb.RadarSingleRobotInfo(target_pos_x=2100, target_pos_y=800, is_high_light=0),
                    pb.RadarSingleRobotInfo(target_pos_x=600, target_pos_y=750, is_high_light=0),
                    pb.RadarSingleRobotInfo(target_pos_x=1400, target_pos_y=750, is_high_light=0),
                    pb.RadarSingleRobotInfo(target_pos_x=900, target_pos_y=400, is_high_light=0),
                    pb.RadarSingleRobotInfo(target_pos_x=800, target_pos_y=1100, is_high_light=0),
                ])
                client.publish("RadarInfoToClient", radar.SerializeToString(), qos=0)

            tick += 1
            time.sleep(dt)
    except KeyboardInterrupt:
        print("\n[RM27 Mock] 已停止")
    finally:
        set_video_cutoff_flag(False)
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
