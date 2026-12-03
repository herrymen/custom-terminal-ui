#pragma once

#include "main_window.h"
#include "io/mqtt_client.h"

namespace RoboGo::minimap {

inline constexpr float kFieldWidthMeters = 28.0f;
inline constexpr float kFieldHeightMeters = 15.0f;
inline constexpr float kFieldWidthDm = 280.0f;
inline constexpr float kFieldHeightDm = 150.0f;
inline constexpr float kFieldWidthCm = 2800.0f;
inline constexpr float kFieldHeightCm = 1500.0f;

// 官方 RM2027 协议坐标约定（p.34-37）：左下角为原点，X 向右，Y 向上；越界贴边显示。
inline ImVec2 FieldToScreen(float field_x,
                            float field_y,
                            float max_field_x,
                            float max_field_y,
                            const ImVec2 &map_min,
                            const ImVec2 &map_size) {
    const float norm_x = std::clamp(field_x / max_field_x, 0.0f, 1.0f);
    const float norm_y = std::clamp(field_y / max_field_y, 0.0f, 1.0f);
    return ImVec2(map_min.x + norm_x * map_size.x,
                  map_min.y + (1.0f - norm_y) * map_size.y);
}

inline ImVec2 ScreenToFieldMeters(const ImVec2 &screen_pos,
                                  const ImVec2 &map_min,
                                  const ImVec2 &map_size) {
    const float norm_x = std::clamp((screen_pos.x - map_min.x) / std::max(map_size.x, 1.0f), 0.0f, 1.0f);
    const float norm_y = std::clamp(1.0f - (screen_pos.y - map_min.y) / std::max(map_size.y, 1.0f), 0.0f, 1.0f);
    return ImVec2(norm_x * kFieldWidthMeters, norm_y * kFieldHeightMeters);
}

}// namespace RoboGo::minimap

void ShowMiniMap(const State &state,
                 RoboGo::io::MqttClient &mqtt_client,
                 ImTextureRef mini_map_texture_ref,
                 const ImVec2 &mini_map_texture_size);
