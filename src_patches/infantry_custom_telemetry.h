#pragma once

#include <cstdint>

// 通过图传链路 0x0310 (921600bps UART -> MQTT CustomByteBlock, <=300B @ 50Hz)
// 车载电控 / 视觉 与 自定义终端 共用的 32 字节遥测结构体
#pragma pack(push, 1)
struct InfantryCustomTelemetry {
    uint8_t  header = 0xA5;       // 帧头校验，固定 0xA5
    uint8_t  version = 1;         // 协议版本号

    // 超级电容（因 RM27 的 RobotDynamicStatus 字段4已改为 reserved）
    uint16_t cap_voltage_mv;      // 超电电压 (mV)，如 23500 = 23.5V
    uint8_t  cap_energy_pct;      // 超电剩余百分比 (0~100)

    // 步兵机构状态位掩码
    // bit0: 小陀螺开关, bit1: 摩擦轮开关, bit2: 弹舱盖开关,
    // bit3: 自瞄使能,   bit4: 自瞄已锁敌, bit5: 能量机关打符模式, bit6: 超电放电中
    uint8_t  status_flags;

    // 视觉自瞄目标框（归一化到 0~10000，对应屏幕 0.0%~100.0%，兼容任意分辨率）
    uint16_t aim_box_cx;          // 目标中心 X (0~10000)
    uint16_t aim_box_cy;          // 目标中心 Y (0~10000)
    uint16_t aim_box_w;           // 目标框宽   (0~10000)
    uint16_t aim_box_h;           // 目标框高   (0~10000)
    uint16_t target_dist_cm;      // 目标距离 (cm)
    uint8_t  target_robot_id;     // 锁定的敌方机器人 ID (0=无)

    // 来自裁判系统串口的实时补充信息（MQTT 里没有的）
    uint8_t  last_hurt_armor_id;  // 0x0206 最近受击装甲板 ID (0~3=前左后右, 255=无)
    uint16_t hurt_seq;            // 0x0206 受击序号（递增表示新受击，用于触发受击红弧闪烁）
    uint16_t fortress_ammo;       // 0x0208 堡垒储备允许发弹量
    uint8_t  rfid_flags;          // 0x0209 关键增益点简码 (bit0=补给, bit1=堡垒, bit2=高地, bit3=隧道, bit4=控制区)

    // 云台/底盘相对角（用于画底盘朝向指示器，单位 0.1 度，-1800~1800）
    int16_t  chassis_rel_yaw_ddeg;
    int16_t  gimbal_pitch_ddeg;   // 枪口 Pitch 角 (0.1 度)

    uint8_t  reserved[5];         // 预留扩展
};
#pragma pack(pop)

static_assert(sizeof(InfantryCustomTelemetry) == 32);
