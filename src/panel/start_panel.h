#pragma once

#include "main_window.h"
#include "io/mqtt_client.h"

namespace RoboGo::rules {

inline constexpr uint32_t kRemoteAmmoGoldCost = 150;

// RMUC 2027 表 5-7: 远程兑换血量金币 = 50 + ROUNDUP((420 - 比赛剩余时长) / 60 * 20)
// 精确整数等价式：((420 - t) * 20 / 60) == (420 - t) / 3，向上取整为 ((420 - t) + 2) / 3，无浮点误差。
inline uint32_t CalcRemoteHealGoldCost(int32_t stage_countdown_sec) {
    const int32_t clamped_sec = std::clamp(stage_countdown_sec, 0, 420);
    const uint32_t elapsed_sec = static_cast<uint32_t>(420 - clamped_sec);
    return 50u + (elapsed_sec + 2u) / 3u;
}

}// namespace RoboGo::rules

void StartPanel(const State &state, RoboGo::io::MqttClient &mqtt_client);
