import math
import time
import paho.mqtt.client as mqtt
import messages_rm27_pb2 as pb

BROKER_HOST = "127.0.0.1"
BROKER_PORT = 3333

try:
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="mock_rm27_server")
except AttributeError:
    client = mqtt.Client(client_id="mock_rm27_server")


def on_connect(cli, userdata, flags, reason_code, properties=None):
    print(f"[RM27 Mock] 已连接 {BROKER_HOST}:{BROKER_PORT} (rc={reason_code})")
    for t in ["MapClickCmd", "CommonCommand", "RobotPerformanceSelectionCommand",
              "AssemblyCommand", "RuneActivateCommand", "DartCommand", "SentryCtrlCommand"]:
        cli.subscribe(t)


def on_message(cli, userdata, msg):
    print(f"[RM27 上行指令] topic={msg.topic}, bytes={len(msg.payload)}")


client.on_connect = on_connect
client.on_message = on_message
client.connect(BROKER_HOST, BROKER_PORT, keepalive=30)
client.loop_start()

tick = 0
try:
    while True:
        t = tick * 0.1

        hp = 140 + int(60 * (0.5 + 0.5 * math.sin(t * 0.8)))
        heat = 110.0 + 90.0 * (0.5 + 0.5 * math.sin(t * 1.2))
        buf_e = 15 + int(45 * (0.5 + 0.5 * math.cos(t * 0.9)))
        dyn = pb.RobotDynamicStatus(
            current_health=hp,
            current_heat=heat,
            last_projectile_fire_rate=24.2,
            current_buffer_energy=buf_e,
            current_experience=320,
            experience_for_upgrade=230,
            total_projectiles_fired=tick // 2,
            remaining_ammo=max(0, 300 - tick // 5),
            is_out_of_combat=False,
            out_of_combat_countdown=0,
            can_remote_heal=True,
            can_remote_ammo=True,
        )
        client.publish("RobotDynamicStatus", dyn.SerializeToString(), qos=0)

        if tick % 2 == 0:
            sec = tick // 10
            game = pb.GameStatus(
                current_round=1, total_rounds=3,
                red_score=1, blue_score=0,
                current_stage=4,
                stage_countdown_sec=max(0, 420 - sec),
                stage_elapsed_sec=sec,
                is_paused=False, game_result=255, end_reason=255,
            )
            client.publish("GameStatus", game.SerializeToString(), qos=0)

        if tick % 10 == 0:
            sec = tick // 10
            unit = pb.GlobalUnitStatus(
                base_health=10000, base_status=0, base_shield=1,
                outpost_R_health=1000, outpost_R_status=1,
                enemy_base_health=9200, enemy_base_status=1, enemy_base_shield=1,
                outpost_B_health=800, outpost_B_status=4,
                robot_health=[450, hp, 200, 400, 450, 200, 200, 400],
                robot_bullets=[20, 200, 200, 400],
                total_damage_ally=520 + sec * 5,
                total_damage_enemy=280 + sec * 3,
                total_CP_ally=sec * 2,
                total_CP_enemy=sec,
            )
            client.publish("GlobalUnitStatus", unit.SerializeToString(), qos=0)

            client.publish("GlobalLogisticsStatus", pb.GlobalLogisticsStatus(
                remaining_economy=800 + sec * 4, total_economy_obtained=1000 + sec * 4,
                tech_level=2, encryption_level=1,
            ).SerializeToString(), qos=0)

            client.publish("RobotStaticStatus", pb.RobotStaticStatus(
                connection_state=1, field_state=0, alive_state=1,
                robot_id=3, robot_type=3,
                performance_system_shooter=2, performance_system_chassis=2,
                level=3, max_health=200, max_heat=190, heat_cooldown_rate=9.0,
                max_power=70, max_buffer_energy=60, max_chassis_energy=200,
            ).SerializeToString(), qos=0)

            client.publish("RobotModuleStatus", pb.RobotModuleStatus(
                power_manager=1, rfid=1, light_strip=1, small_shooter=1,
                big_shooter=0, uwb=1, armor=1, video_transmission=1,
                capacitor=1, main_controller=1, modular_42mm=1,
            ).SerializeToString(), qos=0)

            client.publish("RobotPosition", pb.RobotPosition(
                x=14.0 + 4.0 * math.cos(t * 0.2),
                y=7.5 + 3.0 * math.sin(t * 0.2),
                z=0.0, yaw=(sec * 15) % 360, robot_id=3,
            ).SerializeToString(), qos=0)

            radar = pb.RadarInfoToClient(robots_info=[
                pb.RadarSingleRobotInfo(target_pos_x=2200, target_pos_y=750, is_high_light=1),
                pb.RadarSingleRobotInfo(target_pos_x=1800, target_pos_y=500, is_high_light=1),
                pb.RadarSingleRobotInfo(target_pos_x=1900, target_pos_y=1000, is_high_light=0),
                pb.RadarSingleRobotInfo(target_pos_x=2100, target_pos_y=800, is_high_light=0),
                pb.RadarSingleRobotInfo(target_pos_x=600, target_pos_y=750, is_high_light=1),
                pb.RadarSingleRobotInfo(target_pos_x=1400, target_pos_y=750, is_high_light=1),
                pb.RadarSingleRobotInfo(target_pos_x=900, target_pos_y=400, is_high_light=1),
                pb.RadarSingleRobotInfo(target_pos_x=800, target_pos_y=1100, is_high_light=1),
            ])
            client.publish("RadarInfoToClient", radar.SerializeToString(), qos=0)

        tick += 1
        time.sleep(0.1)
except KeyboardInterrupt:
    print("\n[RM27 Mock] 已停止")
finally:
    client.loop_stop()
    client.disconnect()
