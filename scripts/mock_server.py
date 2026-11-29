import math
import time
import paho.mqtt.client as mqtt
import messages_pb2 as pb

BROKER_HOST = "127.0.0.1"
BROKER_PORT = 3333

try:
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="mock_referee_server")
except AttributeError:
    client = mqtt.Client(client_id="mock_referee_server")


def on_connect(cli, userdata, flags, reason_code, properties=None):
    print(f"[Mock] 已连接到 MQTT Broker {BROKER_HOST}:{BROKER_PORT} (rc={reason_code})")
    for topic in [
        "MapClickCmd",
        "CommonCommand",
        "RobotPerformanceSelectionCommand",
        "HeroDeployModeEventCommand",
        "RuneActivateCommand",
        "DartCommand",
        "SentryCtrlCommand",
        "AirSupportCommand",
    ]:
        cli.subscribe(topic)


def on_message(cli, userdata, msg):
    print(f"[收到客户端上行指令] topic={msg.topic}, bytes={len(msg.payload)}")


client.on_connect = on_connect
client.on_message = on_message
client.connect(BROKER_HOST, BROKER_PORT, keepalive=30)
client.loop_start()

print("[Mock] 开始推送模拟裁判系统数据，按 Ctrl+C 停止...")

tick = 0
try:
    while True:
        t = tick * 0.1

        hp = 120 + int(60 * (0.5 + 0.5 * math.sin(t * 0.8)))
        heat = 80.0 + 70.0 * (0.5 + 0.5 * math.sin(t * 1.5))
        dyn = pb.RobotDynamicStatus(
            current_health=hp,
            current_heat=heat,
            last_projectile_fire_rate=24.5,
            current_chassis_energy=160,
            current_buffer_energy=55,
            current_experience=120,
            experience_for_upgrade=80,
            total_projectiles_fired=tick // 2,
            remaining_ammo=max(0, 300 - tick // 5),
            is_out_of_combat=False,
            out_of_combat_countdown=0,
            can_remote_heal=True,
            can_remote_ammo=True,
        )
        client.publish("RobotDynamicStatus", dyn.SerializeToString(), qos=0)

        if tick % 10 == 0:
            sec = tick // 10
            countdown = max(0, 420 - sec)

            game = pb.GameStatus(
                current_round=1,
                total_rounds=3,
                red_score=1,
                blue_score=0,
                current_stage=4,
                stage_countdown_sec=countdown,
                stage_elapsed_sec=sec,
                is_paused=False,
                game_result=255,
                end_reason=255,
            )
            client.publish("GameStatus", game.SerializeToString(), qos=0)

            unit = pb.GlobalUnitStatus(
                base_health=5000,
                base_status=1,
                base_shield=100,
                outpost_health=1500,
                outpost_status=1,
                enemy_base_health=4800,
                enemy_base_status=1,
                enemy_base_shield=50,
                enemy_outpost_health=1200,
                enemy_outpost_status=1,
                robot_health=[200, 250, hp, 150, 600, 200, 250, 150, 150, 600],
                robot_bullets=[50, 0, 200, 200, 400],
                total_damage_ally=320 + sec * 5,
                total_damage_enemy=180 + sec * 3,
            )
            client.publish("GlobalUnitStatus", unit.SerializeToString(), qos=0)

            logistics = pb.GlobalLogisticsStatus(
                remaining_economy=450 + sec * 2,
                total_economy_obtained=800 + sec * 2,
                tech_level=2,
                encryption_level=1,
            )
            client.publish("GlobalLogisticsStatus", logistics.SerializeToString(), qos=0)

            static_status = pb.RobotStaticStatus(
                connection_state=1,
                field_state=0,
                alive_state=1,
                robot_id=3,
                robot_type=3,
                performance_system_shooter=1,
                performance_system_chassis=2,
                level=2,
                max_health=200,
                max_heat=240,
                heat_cooldown_rate=25.0,
                max_power=80,
                max_buffer_energy=60,
                max_chassis_energy=200,
            )
            client.publish("RobotStaticStatus", static_status.SerializeToString(), qos=0)

            modules = pb.RobotModuleStatus(
                power_manager=1,
                rfid=1,
                light_strip=1,
                small_shooter=1,
                big_shooter=1,
                uwb=1,
                armor=1,
                video_transmission=1,
                capacitor=1,
                main_controller=1,
                laser_detection_module=1,
            )
            client.publish("RobotModuleStatus", modules.SerializeToString(), qos=0)

            pos = pb.RobotPosition(
                x=14.0 + 4.0 * math.cos(t * 0.2),
                y=7.5 + 3.0 * math.sin(t * 0.2),
                z=0.0,
                yaw=(sec * 15) % 360,
                robot_id=3,
            )
            client.publish("RobotPosition", pos.SerializeToString(), qos=0)

        tick += 1
        time.sleep(0.1)

except KeyboardInterrupt:
    print("\n[Mock] 已停止")
finally:
    client.loop_stop()
    client.disconnect()
