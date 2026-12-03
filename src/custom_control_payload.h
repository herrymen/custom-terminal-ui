#pragma once

#include <pch.h>

// RM27: 敌方地面作战单位为 4 台 (1号重装, 3号步兵, 4号步兵, 7号哨兵)
inline constexpr size_t kCustomControlRobotCount = 4;
inline constexpr size_t kCustomControlHealthDataSize = kCustomControlRobotCount * sizeof(uint16_t);
inline constexpr size_t kCustomControlDebugCounterOffset = kCustomControlHealthDataSize;
inline constexpr size_t kCustomControlPayloadSize = kCustomControlDebugCounterOffset + 1;
inline constexpr auto kCustomControlPublishInterval = std::chrono::milliseconds(100);

std::array<uint8_t, kCustomControlPayloadSize> BuildCustomControlPayload(
    std::span<const uint16_t, kCustomControlRobotCount> enemy_health,
    uint8_t debug_counter);

bool IsCustomControlPublishDue(std::optional<std::chrono::steady_clock::time_point> last_publish_time,
                               std::chrono::steady_clock::time_point now);
