#include "mini_map.h"
#include "keyboard_mouse_state_manager.h"

namespace {

using namespace RoboGo::minimap;

constexpr ImU32 kTeamRedColor = IM_COL32(250, 63, 64, 255);
constexpr ImU32 kTeamBlueColor = IM_COL32(3, 187, 245, 255);
constexpr ImU32 kTeamRedFillColor = IM_COL32(250, 63, 64, 72);
constexpr ImU32 kTeamBlueFillColor = IM_COL32(3, 187, 245, 72);

constexpr ImU32 kMapBackgroundColor = IM_COL32(24, 24, 28, 235);
constexpr ImU32 kMapOverlayColor = IM_COL32(12, 22, 30, 72);
constexpr ImU32 kMapInnerBorderRedColor = IM_COL32(250, 63, 64, 52);
constexpr ImU32 kMapInnerBorderBlueColor = IM_COL32(92, 175, 236, 52);
constexpr ImU32 kMapInnerBorderUnknownColor = IM_COL32(170, 178, 190, 52);
constexpr ImU32 kMapOuterBorderRedColor = IM_COL32(250, 63, 64, 220);
constexpr ImU32 kMapOuterBorderBlueColor = IM_COL32(64, 170, 245, 220);
constexpr ImU32 kMapOuterBorderUnknownColor = IM_COL32(170, 178, 190, 220);
constexpr ImU32 kMapMarkerBorderColor = IM_COL32(255, 176, 64, 235);

constexpr ImU32 kUnitCoreColor = IM_COL32(26, 28, 34, 255);
constexpr ImU32 kUnitTextColor = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kHighlightColor = IM_COL32(255, 215, 0, 255);
constexpr ImU32 kOfflineHighlightColor = IM_COL32(255, 140, 40, 235);
constexpr ImU32 kPathColor = IM_COL32(255, 153, 51, 220);

ImU32 GetPathIntentionColor(uint32_t intention) {
    switch (intention) {
        case 1: return IM_COL32(255, 90, 70, 225);  // 攻击
        case 2: return IM_COL32(70, 200, 255, 225); // 防守
        default: return kPathColor;                 // 移动 / 默认
    }
}

ImU32 GetMapClickStyle(uint32_t mode, uint32_t ascii, char (&tag_buf)[8]) {
    switch (mode) {
        case 1:
            std::snprintf(tag_buf, sizeof(tag_buf), "攻");
            return IM_COL32(255, 72, 72, 245);
        case 2:
            std::snprintf(tag_buf, sizeof(tag_buf), "防");
            return IM_COL32(72, 188, 255, 245);
        case 3:
            std::snprintf(tag_buf, sizeof(tag_buf), "警");
            return IM_COL32(255, 210, 50, 245);
        case 4:
            if (ascii >= 33 && ascii <= 126) {
                tag_buf[0] = static_cast<char>(ascii);
                tag_buf[1] = '\0';
            } else {
                std::snprintf(tag_buf, sizeof(tag_buf), "标");
            }
            return IM_COL32(255, 165, 40, 245);
        default:
            std::snprintf(tag_buf, sizeof(tag_buf), "标");
            return IM_COL32(255, 165, 40, 245);
    }
}

ImU32 GetMapInnerBorderColor(bool team_known, bool is_red_team) {
    if (!team_known) {
        return kMapInnerBorderUnknownColor;
    }
    return is_red_team ? kMapInnerBorderRedColor : kMapInnerBorderBlueColor;
}

ImU32 GetMapOuterBorderColor(bool team_known, bool is_red_team) {
    if (!team_known) {
        return kMapOuterBorderUnknownColor;
    }
    return is_red_team ? kMapOuterBorderRedColor : kMapOuterBorderBlueColor;
}

std::pair<ImVec2, ImVec2> GetMiniMapUvRect(const ImVec2 &texture_size) {
    constexpr float kMiniMapTextureLeft = 45.0f;
    constexpr float kMiniMapTextureTop = 31.0f;
    constexpr float kMiniMapTextureRight = 1226.0f;
    constexpr float kMiniMapTextureBottom = 683.0f;

    const float width = std::max(texture_size.x, 1.0f);
    const float height = std::max(texture_size.y, 1.0f);
    const ImVec2 uv_min(std::clamp(kMiniMapTextureLeft / width, 0.0f, 1.0f),
                        std::clamp(kMiniMapTextureTop / height, 0.0f, 1.0f));
    const ImVec2 uv_max(std::clamp(kMiniMapTextureRight / width, 0.0f, 1.0f),
                        std::clamp(kMiniMapTextureBottom / height, 0.0f, 1.0f));
    return {uv_min, uv_max};
}

}// namespace

void ShowMiniMap(const State &state,
                 RoboGo::io::MqttClient &mqtt_client,
                 const ImTextureRef mini_map_texture_ref,
                 const ImVec2 &mini_map_texture_size) {
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

    if (!ImGui::Begin("MiniMap", nullptr, window_flags)) {
        ImGui::PopStyleVar();
        ImGui::End();
        return;
    }

    ImDrawList *draw_list = ImGui::GetWindowDrawList();
    ImDrawList *foreground_draw_list = ImGui::GetForegroundDrawList();
    ImVec2 window_pos = ImGui::GetWindowPos();
    ImVec2 window_size = ImGui::GetWindowSize();
    ImVec2 map_min = window_pos;
    ImVec2 map_max(window_pos.x + window_size.x, window_pos.y + window_size.y);
    const float scale = ImGui::GetScale();
    const bool marker_mode_active = is_marker_mode();
    // 判断己方阵营：通过 robot_static_status 的 robot_id 判断（1-99 为红方，100+ 为蓝方）
    bool is_red_team = false;
    bool team_known = false;

    if (state.robot_static_status.has_value() && state.robot_static_status->has_robot_id()) {
        is_red_team = state.robot_static_status->robot_id() < 100;
        team_known = true;
    }

    // 添加不可见按钮使小地图可交互
    ImGui::PushID("MiniMapInteractive");
    ImGui::InvisibleButton("minimap_area", window_size);
    ImGui::PopID();

    // 绘制地图背景
    float outer_border_gap = 3.0f * scale;
    float outer_border_thickness = 3.0f * scale;
    ImVec2 outer_border_min(map_min.x - outer_border_gap - outer_border_thickness * 0.5f,
                            map_min.y - outer_border_gap - outer_border_thickness * 0.5f);
    ImVec2 outer_border_max(map_max.x + outer_border_gap + outer_border_thickness * 0.5f,
                            map_max.y + outer_border_gap + outer_border_thickness * 0.5f);

    draw_list->AddRectFilled(map_min, map_max, kMapBackgroundColor);
    if (mini_map_texture_ref.GetTexID() != ImTextureID_Invalid && mini_map_texture_size.x > 0.0f && mini_map_texture_size.y > 0.0f) {
        const auto [uv_min, uv_max] = GetMiniMapUvRect(mini_map_texture_size);
        draw_list->AddImage(mini_map_texture_ref, map_min, map_max, uv_min, uv_max);
        draw_list->AddRectFilled(map_min, map_max, kMapOverlayColor);
    }
    draw_list->AddRect(map_min, map_max, GetMapInnerBorderColor(team_known, is_red_team));
    // 外边框绘制在地图内容区域之外，避免改变地图坐标映射和点击标记范围。
    foreground_draw_list->AddRect(outer_border_min,
                                  outer_border_max,
                                  marker_mode_active ? kMapMarkerBorderColor : GetMapOuterBorderColor(team_known, is_red_team),
                                  0.0f,
                                  outer_border_thickness,
                                  0);

    // 绘制单位位置
    const char *text_begin, *text_end;
    std::optional<ImVec2> marked_enemy_pos;
    const uint32_t marked_enemy_id = (state.map_click_info.has_value() && state.map_click_info->type() == 2)
                                             ? state.map_click_info->enemy_id()
                                             : 0;

    // 只有确定己方阵营后才显示机器人位置
    if (team_known && state.radar_info_to_client.has_value()) {
        const auto &radar_info = *state.radar_info_to_client;

        // RM27 robots_info 顺序（8 台）：对方 1,3,4,7 号 (索引 0-3)，己方 1,3,4,7 号 (索引 4-7)
        const std::array<uint32_t, 8> robot_ids = is_red_team
            ? std::array<uint32_t, 8>{101, 103, 104, 107, 1, 3, 4, 7}  // 红方视角：对方蓝方在前，己方红方在后
            : std::array<uint32_t, 8>{1, 3, 4, 7, 101, 103, 104, 107}; // 蓝方视角：对方红方在前，己方蓝方在后

        const int robot_count = std::min<int>(radar_info.robots_info_size(), static_cast<int>(robot_ids.size()));
        for (int i = 0; i < robot_count; ++i) {
            const auto &robot_info = radar_info.robots_info(i);
            uint32_t robot_id = robot_ids[i];

            // 跳过未定位的机器人
            if (robot_info.target_pos_x() == 0 && robot_info.target_pos_y() == 0) {
                continue;
            }

            ImVec2 unit_center = FieldToScreen(static_cast<float>(robot_info.target_pos_x()),
                                               static_cast<float>(robot_info.target_pos_y()),
                                               kFieldWidthCm,
                                               kFieldHeightCm,
                                               map_min,
                                               window_size);
            if (marked_enemy_id != 0 && robot_id == marked_enemy_id) {
                marked_enemy_pos = unit_center;
            }

            ImU32 unit_color = robot_id < 100 ? kTeamRedColor : kTeamBlueColor;
            ImU32 unit_fill_color = robot_id < 100 ? kTeamRedFillColor : kTeamBlueFillColor;
            float unit_radius = 10.0f * scale;

            // 绘制单位图标
            draw_list->AddCircleFilled(unit_center, unit_radius, unit_fill_color);
            draw_list->AddCircleFilled(unit_center, unit_radius - 2.0f * scale, kUnitCoreColor);

            // 特殊标识（高亮）显示：1=正常标定，2=定位模块离线但被标定
            if (robot_info.is_high_light() == 1) {
                draw_list->AddCircle(unit_center, unit_radius + 3.0f * scale, kHighlightColor, 0, 2.0f * scale);
            } else if (robot_info.is_high_light() >= 2) {
                draw_list->AddCircle(unit_center, unit_radius + 3.0f * scale, kOfflineHighlightColor, 0, 1.6f * scale);
                draw_list->AddCircle(unit_center, unit_radius + 6.0f * scale, kOfflineHighlightColor, 0, 1.4f * scale);
            }
            draw_list->AddCircle(unit_center, unit_radius, unit_color, 0, 2.0f * scale);

            // 绘制编号
            ImFormatStringToTempBuffer(&text_begin, &text_end, "%d", robot_id < 100 ? robot_id : robot_id - 100);
            ImGui::PushFont(ImGui::GetFont(), 12);
            ImVec2 text_size = ImGui::CalcTextSize(text_begin, text_end);
            draw_list->AddText(ImVec2(unit_center.x - text_size.x / 2, unit_center.y - text_size.y / 2), kUnitTextColor, text_begin, text_end);
            ImGui::PopFont();
        }
    }

    // 绘制哨兵路径（0x0307 单位：dm，左下角原点 Y 向上）
    if (state.robot_path_plan_info.has_value()) {
        const auto &path_info = *state.robot_path_plan_info;
        const ImU32 path_color = GetPathIntentionColor(path_info.intention());
        auto current_x = static_cast<float>(path_info.start_pos_x());
        auto current_y = static_cast<float>(path_info.start_pos_y());
        const int point_count = std::min(path_info.offset_x_size(), path_info.offset_y_size());
        if (point_count > 0) {
            ImVec2 prev_screen = FieldToScreen(current_x, current_y, kFieldWidthDm, kFieldHeightDm, map_min, window_size);
            draw_list->AddCircleFilled(prev_screen, 3.0f * scale, path_color);
            for (int i = 0; i < point_count; i++) {
                current_x += static_cast<float>(path_info.offset_x(i));
                current_y += static_cast<float>(path_info.offset_y(i));
                ImVec2 next_screen = FieldToScreen(current_x, current_y, kFieldWidthDm, kFieldHeightDm, map_min, window_size);
                draw_list->AddLine(prev_screen, next_screen, path_color, 2.0f * scale);
                prev_screen = next_screen;
            }
            draw_list->AddCircleFilled(prev_screen, 4.0f * scale, path_color);
        }
    }

    // 绘制队友/指挥手地图标点（0x0303 MapClickInfo 单位：m，左下角原点 Y 向上）
    if (state.map_click_info.has_value()) {
        const auto &click_info = *state.map_click_info;
        char tag_buf[8] = {};
        const ImU32 marker_col = GetMapClickStyle(click_info.mode(), click_info.ascii(), tag_buf);

        if (click_info.type() == 2 && click_info.enemy_id() > 0) {
            if (marked_enemy_pos.has_value()) {
                draw_list->AddCircle(*marked_enemy_pos, 15.0f * scale, marker_col, 0, 2.0f * scale);
                draw_list->AddCircle(*marked_enemy_pos, 19.0f * scale, marker_col, 0, 1.5f * scale);
            }
            const uint32_t display_id = click_info.enemy_id() < 100 ? click_info.enemy_id() : click_info.enemy_id() - 100;
            ImFormatStringToTempBuffer(&text_begin, &text_end, "[%s] 标定敌方 %u号", tag_buf, display_id);
            ImGui::PushFont(ImGui::GetFont(), 12);
            ImVec2 text_size = ImGui::CalcTextSize(text_begin, text_end);
            const float pad_x = 6.0f * scale;
            const float pad_y = 3.0f * scale;
            ImVec2 pill_min(map_min.x + (window_size.x - text_size.x) * 0.5f - pad_x, map_min.y + 4.0f * scale);
            ImVec2 pill_max(pill_min.x + text_size.x + pad_x * 2.0f, pill_min.y + text_size.y + pad_y * 2.0f);
            draw_list->AddRectFilled(pill_min, pill_max, IM_COL32(16, 18, 24, 210), 4.0f * scale);
            draw_list->AddRect(pill_min, pill_max, marker_col, 4.0f * scale, 1.5f * scale);
            draw_list->AddText(ImVec2(pill_min.x + pad_x, pill_min.y + pad_y), marker_col, text_begin, text_end);
            ImGui::PopFont();
        } else if (click_info.map_x() > 0.0f || click_info.map_y() > 0.0f) {
            const ImVec2 marker_pos = FieldToScreen(click_info.map_x(),
                                                    click_info.map_y(),
                                                    kFieldWidthMeters,
                                                    kFieldHeightMeters,
                                                    map_min,
                                                    window_size);
            const float r_core = 8.0f * scale;
            const float r_outer = 13.0f * scale;
            const float tick_in = 9.5f * scale;
            const float tick_out = 15.0f * scale;
            draw_list->AddCircleFilled(marker_pos, r_core, IM_COL32(18, 20, 26, 225));
            draw_list->AddCircle(marker_pos, r_core, marker_col, 0, 2.0f * scale);
            draw_list->AddCircle(marker_pos, r_outer, (marker_col & 0x00FFFFFFu) | 0x96000000u, 0, 1.5f * scale);
            draw_list->AddLine(ImVec2(marker_pos.x - tick_out, marker_pos.y), ImVec2(marker_pos.x - tick_in, marker_pos.y), marker_col, 1.6f * scale);
            draw_list->AddLine(ImVec2(marker_pos.x + tick_in, marker_pos.y), ImVec2(marker_pos.x + tick_out, marker_pos.y), marker_col, 1.6f * scale);
            draw_list->AddLine(ImVec2(marker_pos.x, marker_pos.y - tick_out), ImVec2(marker_pos.x, marker_pos.y - tick_in), marker_col, 1.6f * scale);
            draw_list->AddLine(ImVec2(marker_pos.x, marker_pos.y + tick_in), ImVec2(marker_pos.x, marker_pos.y + tick_out), marker_col, 1.6f * scale);

            ImGui::PushFont(ImGui::GetFont(), 11);
            ImVec2 tag_size = ImGui::CalcTextSize(tag_buf);
            draw_list->AddText(ImVec2(marker_pos.x - tag_size.x * 0.5f, marker_pos.y - tag_size.y * 0.5f), marker_col, tag_buf);
            ImGui::PopFont();
        }
    }

    // 处理标记模式下的点击事件（按 0x0303 协议以米为单位发送，左下角原点 Y 向上）
    if (is_marker_mode() && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        ImGuiIO &io = ImGui::GetIO();
        const ImVec2 field_m = ScreenToFieldMeters(io.MousePos, map_min, window_size);
        send_map_marker(mqtt_client, field_m.x, field_m.y);
    }

    ImGui::End();
    ImGui::PopStyleVar();
}
