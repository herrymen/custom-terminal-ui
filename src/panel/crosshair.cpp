#include "crosshair.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
    constexpr float kPi = 3.14159265f;

    void DrawOutlinedLine(ImDrawList *draw_list, const ImVec2 &p1, const ImVec2 &p2, ImU32 color, float thickness) {
        draw_list->AddLine(p1, p2, IM_COL32(0, 0, 0, 180), thickness + 2.0f);
        draw_list->AddLine(p1, p2, color, thickness);
    }

    void DrawCenteredText(ImDrawList *draw_list, const ImVec2 &center, const char *text, ImU32 color) {
        ImVec2 size = ImGui::CalcTextSize(text);
        ImVec2 pos(center.x - size.x * 0.5f, center.y - size.y * 0.5f);
        draw_list->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), IM_COL32(0, 0, 0, 210), text);
        draw_list->AddText(pos, color, text);
    }
}// namespace

void ShowCrosshair(const State &state) {
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration |
                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs;
    if (!ImGui::Begin("CrosshairWindow", nullptr, window_flags)) {
        ImGui::End();
        return;
    }

    ImDrawList *draw_list = ImGui::GetWindowDrawList();
    ImVec2 window_pos = ImGui::GetWindowPos();
    ImVec2 window_size = ImGui::GetWindowSize();
    ImVec2 center(window_pos.x + window_size.x * 0.5f, window_pos.y + window_size.y * 0.5f);
    const float time_sec = static_cast<float>(ImGui::GetTime());
    const bool blink_on = std::fmod(time_sec, 0.4f) < 0.2f;

    // 1. 高对比度十字准星（中心留空 + 中心点，自瞄开启变青绿并显示四角框）
    const float gap = 4.0f;
    const float arm = 12.0f;
    const ImU32 cross_color = state.auto_aim ? IM_COL32(60, 255, 160, 240) : IM_COL32(255, 255, 255, 240);
    DrawOutlinedLine(draw_list, ImVec2(center.x - arm, center.y), ImVec2(center.x - gap, center.y), cross_color, 1.8f);
    DrawOutlinedLine(draw_list, ImVec2(center.x + gap, center.y), ImVec2(center.x + arm, center.y), cross_color, 1.8f);
    DrawOutlinedLine(draw_list, ImVec2(center.x, center.y - arm), ImVec2(center.x, center.y - gap), cross_color, 1.8f);
    DrawOutlinedLine(draw_list, ImVec2(center.x, center.y + gap), ImVec2(center.x, center.y + arm), cross_color, 1.8f);
    draw_list->AddCircleFilled(center, 1.8f, cross_color);

    if (state.auto_aim) {
        const float b = 22.0f;
        const float c = 6.0f;
        const ImU32 aim_col = IM_COL32(60, 255, 160, 210);
        // 四角框
        draw_list->AddLine(ImVec2(center.x - b, center.y - b), ImVec2(center.x - b + c, center.y - b), aim_col, 2.0f);
        draw_list->AddLine(ImVec2(center.x - b, center.y - b), ImVec2(center.x - b, center.y - b + c), aim_col, 2.0f);
        draw_list->AddLine(ImVec2(center.x + b, center.y - b), ImVec2(center.x + b - c, center.y - b), aim_col, 2.0f);
        draw_list->AddLine(ImVec2(center.x + b, center.y - b), ImVec2(center.x + b, center.y - b + c), aim_col, 2.0f);
        draw_list->AddLine(ImVec2(center.x - b, center.y + b), ImVec2(center.x - b + c, center.y + b), aim_col, 2.0f);
        draw_list->AddLine(ImVec2(center.x - b, center.y + b), ImVec2(center.x - b, center.y + b - c), aim_col, 2.0f);
        draw_list->AddLine(ImVec2(center.x + b, center.y + b), ImVec2(center.x + b - c, center.y + b), aim_col, 2.0f);
        draw_list->AddLine(ImVec2(center.x + b, center.y + b), ImVec2(center.x + b, center.y + b - c), aim_col, 2.0f);
    }

    // 读取机器人状态
    const bool has_dyn = state.robot_dynamic_status.has_value();
    const bool has_sta = state.robot_static_status.has_value();
    const bool is_heavy = has_sta && (state.robot_static_status->robot_id() == 1 || state.robot_static_status->robot_id() == 101);

    const float cur_heat = has_dyn ? state.robot_dynamic_status->current_heat() : 0.0f;
    const float max_heat = (has_sta && state.robot_static_status->max_heat() > 0)
                                   ? static_cast<float>(state.robot_static_status->max_heat())
                                   : 100.0f;
    const float cool_rate = (has_sta && state.robot_static_status->heat_cooldown_rate() > 0.1f)
                                    ? state.robot_static_status->heat_cooldown_rate()
                                    : 10.0f;
    // RM2027 5.1.3: 17mm Q2=Q0+100, 42mm Q2=Q0+200
    const float q2_heat = max_heat + (is_heavy ? 200.0f : 100.0f);

    const float cur_buf = has_dyn ? static_cast<float>(state.robot_dynamic_status->current_buffer_energy()) : 0.0f;
    const float max_buf = (has_sta && state.robot_static_status->max_buffer_energy() > 0)
                                  ? static_cast<float>(state.robot_static_status->max_buffer_energy())
                                  : 60.0f;

    const float arc_radius = 62.0f;
    const float arc_thickness = 5.0f;
    const ImU32 bg_arc_col = IM_COL32(30, 30, 30, 140);

    // 2. 左侧弧：RM2027 双红线热量弧（135° -> 225°，从下往上增长，整弧映射 0 ~ Q2）
    const float left_start = 0.75f * kPi;
    const float left_end = 1.25f * kPi;
    draw_list->PathArcTo(center, arc_radius, left_start, left_end, 28);
    draw_list->PathStroke(bg_arc_col, arc_thickness + 2.0f, ImDrawFlags_None);

    const float heat_ratio_q2 = std::clamp(cur_heat / q2_heat, 0.0f, 1.0f);
    const float q0_ratio_on_arc = std::clamp(max_heat / q2_heat, 0.1f, 0.95f);

    const bool heat_cutoff_active = state.overheat_video_cutoff || (has_dyn && has_sta && cur_heat > max_heat);
    const bool perm_lock_active = state.shooter_perm_locked || (has_dyn && has_sta && cur_heat >= q2_heat);

    if (has_dyn && heat_ratio_q2 > 0.005f) {
        ImU32 heat_col = IM_COL32(70, 230, 120, 230);
        if (perm_lock_active || heat_cutoff_active) {
            heat_col = blink_on ? IM_COL32(255, 30, 30, 255) : IM_COL32(255, 120, 40, 230);
        } else if (cur_heat > max_heat * 0.8f) {
            heat_col = IM_COL32(255, 85, 50, 235);
        } else if (cur_heat > max_heat * 0.5f) {
            heat_col = IM_COL32(255, 200, 50, 230);
        }
        draw_list->PathArcTo(center, arc_radius, left_start, left_start + heat_ratio_q2 * (left_end - left_start), 28);
        draw_list->PathStroke(heat_col, arc_thickness, ImDrawFlags_None);
    }

    // 绘制 Q0（断图传/锁枪红线）刻度标记
    const float q0_angle = left_start + q0_ratio_on_arc * (left_end - left_start);
    const ImVec2 q0_in(center.x + (arc_radius - 6.0f) * std::cos(q0_angle), center.y + (arc_radius - 6.0f) * std::sin(q0_angle));
    const ImVec2 q0_out(center.x + (arc_radius + 6.0f) * std::cos(q0_angle), center.y + (arc_radius + 6.0f) * std::sin(q0_angle));
    draw_list->AddLine(q0_in, q0_out, IM_COL32(255, 60, 60, 255), 2.5f);

    // RM2027 5.1.3：Q1>Q0 断开图传直到 Q1=0；Q1>=Q2 发射机构当局永久锁定
    if (perm_lock_active && heat_cutoff_active) {
        char warn_buf[96];
        const float recover_sec = cur_heat / cool_rate;
        DrawCenteredText(draw_list, ImVec2(center.x, center.y - arc_radius - 46.0f),
                         "发射机构已当局永久锁定 (>=Q2)!", IM_COL32(255, 45, 45, 255));
        std::snprintf(warn_buf, sizeof(warn_buf), "超热量断图传! 图传归零恢复倒计时: %.1fs", recover_sec);
        DrawCenteredText(draw_list, ImVec2(center.x, center.y - arc_radius - 26.0f),
                         warn_buf, blink_on ? IM_COL32(255, 50, 50, 255) : IM_COL32(255, 210, 60, 255));
    } else if (perm_lock_active) {
        DrawCenteredText(draw_list, ImVec2(center.x, center.y - arc_radius - 26.0f),
                         "发射机构已当局永久锁定!", IM_COL32(255, 45, 45, 255));
    } else if (heat_cutoff_active) {
        char warn_buf[96];
        const float recover_sec = cur_heat / cool_rate;
        std::snprintf(warn_buf, sizeof(warn_buf), "超热量锁枪/断图传! 归零倒计时: %.1fs", recover_sec);
        DrawCenteredText(draw_list, ImVec2(center.x, center.y - arc_radius - 26.0f),
                         warn_buf, blink_on ? IM_COL32(255, 50, 50, 255) : IM_COL32(255, 210, 60, 255));
    }

    // 3. 右侧弧：60J 底盘缓冲能量弧（45° -> -45°，从下往上增长，防断电 5s）
    const float right_bottom = 0.25f * kPi;
    const float right_top = -0.25f * kPi;
    draw_list->PathArcTo(center, arc_radius, right_top, right_bottom, 28);
    draw_list->PathStroke(bg_arc_col, arc_thickness + 2.0f, ImDrawFlags_None);

    const float buf_ratio = std::clamp(cur_buf / max_buf, 0.0f, 1.0f);
    if (has_dyn && buf_ratio > 0.005f) {
        ImU32 buf_col = IM_COL32(70, 200, 255, 230);
        if (cur_buf <= 10.0f) {
            buf_col = blink_on ? IM_COL32(255, 45, 45, 255) : IM_COL32(255, 160, 40, 230);
        } else if (cur_buf <= 20.0f) {
            buf_col = IM_COL32(255, 200, 50, 230);
        }
        const float right_curr = right_bottom - buf_ratio * (right_bottom - right_top);
        draw_list->PathArcTo(center, arc_radius, right_curr, right_bottom, 28);
        draw_list->PathStroke(buf_col, arc_thickness, ImDrawFlags_None);
    }

    if (has_dyn && cur_buf <= 10.0f) {
        DrawCenteredText(draw_list, ImVec2(center.x + arc_radius + 44.0f, center.y),
                         "缓冲低!防断电5s", IM_COL32(255, 70, 70, 255));
    }

    // 4. 准星下方一行极简直读（血量 / 余弹 / 射速）
    if (has_dyn) {
        const uint32_t hp = state.robot_dynamic_status->current_health();
        const uint32_t ammo = state.robot_dynamic_status->remaining_ammo();
        const float speed = state.robot_dynamic_status->last_projectile_fire_rate();
        const float speed_limit = is_heavy ? 16.5f : 25.0f;

        char info_buf[96];
        std::snprintf(info_buf, sizeof(info_buf), "HP %u  |  弹 %u  |  %.1f m/s", hp, ammo, speed);
        ImU32 info_col = IM_COL32(235, 235, 235, 230);
        if (speed >= speed_limit - 0.5f) {
            info_col = IM_COL32(255, 70, 70, 255);
        } else if (ammo <= 20) {
            info_col = IM_COL32(255, 200, 60, 240);
        }
        DrawCenteredText(draw_list, ImVec2(center.x, center.y + arc_radius + 14.0f), info_buf, info_col);
    }

    ImGui::End();
}