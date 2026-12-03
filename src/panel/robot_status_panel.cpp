#include "robot_status_panel.h"

#include <algorithm>
#include <iterator>

void ShowProgressBar(const ImVec4 &bar_color, float ratio, float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, bar_color);
    ImGui::ProgressBar(std::clamp(ratio, 0.0f, 1.0f), ImVec2(width, height), "");
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

void ShowRobotStatusPanel(const State &state) {
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration |
                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                    ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("VehicleStatusPanel", nullptr, window_flags)) {
        ImGui::End();
        return;
    }

    ImVec2 content_avail = ImGui::GetContentRegionAvail();
    const float bar_h = 5.0f;

    ImGui::TextColored(ImVec4(1.0f, 1.0f, 1.0f, 1.0f), "机器人状态 (RM27)");
    ImGui::Separator();
    ImGui::Spacing();

    const bool has_dyn = state.robot_dynamic_status.has_value();
    const bool has_sta = state.robot_static_status.has_value();
    const bool is_heavy = has_sta && (state.robot_static_status->robot_id() == 1 || state.robot_static_status->robot_id() == 101);

    const uint32_t cur_hp = has_dyn ? state.robot_dynamic_status->current_health() : 0;
    const uint32_t max_hp = has_sta ? state.robot_static_status->max_health() : 0;
    const float hp_ratio = max_hp > 0 ? static_cast<float>(cur_hp) / static_cast<float>(max_hp) : 0.0f;

    const uint32_t cur_buf = has_dyn ? state.robot_dynamic_status->current_buffer_energy() : 0;
    const uint32_t max_buf = (has_sta && state.robot_static_status->max_buffer_energy() > 0)
                                     ? state.robot_static_status->max_buffer_energy()
                                     : 60;
    const float buf_ratio = static_cast<float>(cur_buf) / static_cast<float>(max_buf);

    const float cur_heat = has_dyn ? state.robot_dynamic_status->current_heat() : 0.0f;
    const uint32_t max_heat = has_sta ? state.robot_static_status->max_heat() : 0;
    const float cool_rate = has_sta ? state.robot_static_status->heat_cooldown_rate() : 0.0f;
    const uint32_t q2_heat = max_heat + (is_heavy ? 200u : 100u);
    const float heat_ratio = max_heat > 0 ? cur_heat / static_cast<float>(max_heat) : 0.0f;

    const uint32_t cur_exp = has_dyn ? state.robot_dynamic_status->current_experience() : 0;
    const uint32_t need_exp = has_dyn ? state.robot_dynamic_status->experience_for_upgrade() : 0;
    const uint32_t level = has_sta ? state.robot_static_status->level() : 0;
    const float exp_ratio = (cur_exp + need_exp) > 0
                                    ? static_cast<float>(cur_exp) / static_cast<float>(cur_exp + need_exp)
                                    : 0.0f;

    const ImVec4 no_data_col(0.6f, 0.6f, 0.6f, 1.0f);

    // 1. 血量条（未读取到裁判系统时保留 UI 外框与空条，不显示假数值/假告警）
    if (has_dyn) {
        ImVec4 hp_col = (max_hp > 0 && hp_ratio < 0.3f) ? ImVec4(1.0f, 0.15f, 0.15f, 1.0f) : ImVec4(1.0f, 0.35f, 0.35f, 1.0f);
        ImGui::TextColored(hp_col, "血量: %u/%u (Lv.%u)", cur_hp, max_hp, level);
        ShowProgressBar(hp_col, hp_ratio, content_avail.x, bar_h);
    } else {
        ImGui::TextColored(no_data_col, "血量: --");
        ShowProgressBar(no_data_col, 0.0f, content_avail.x, bar_h);
    }

    // 2. 60J 缓冲能量条（防断电 5s）
    if (has_dyn) {
        ImVec4 buf_col = cur_buf <= 10 ? ImVec4(1.0f, 0.25f, 0.25f, 1.0f) : ImVec4(0.3f, 0.75f, 1.0f, 1.0f);
        ImGui::TextColored(buf_col, "缓冲能量: %u/%u J%s", cur_buf, max_buf, cur_buf <= 10 ? " [防断电5s!]" : "");
        ShowProgressBar(buf_col, buf_ratio, content_avail.x, bar_h);
    } else {
        ImGui::TextColored(no_data_col, "缓冲能量: --");
        ShowProgressBar(no_data_col, 0.0f, content_avail.x, bar_h);
    }

    // 3. 射击热量条（RM27: 超 Q0 断图传直到归零，超 Q2 当局永久锁枪）
    if (has_dyn) {
        const bool is_overheat = state.overheat_video_cutoff || (max_heat > 0 && cur_heat > static_cast<float>(max_heat));
        ImVec4 heat_col = (state.shooter_perm_locked || is_overheat)
                                  ? ImVec4(1.0f, 0.15f, 0.15f, 1.0f)
                                  : (heat_ratio > 0.8f ? ImVec4(1.0f, 0.5f, 0.2f, 1.0f) : ImVec4(0.3f, 0.9f, 0.45f, 1.0f));
        if (state.shooter_perm_locked) {
            ImGui::TextColored(heat_col, "热量: %.0f/%u [已永久锁枪]", cur_heat, max_heat);
        } else if (is_overheat) {
            const float recover_sec = cur_heat / std::max(cool_rate, 0.1f);
            ImGui::TextColored(heat_col, "热量: %.0f/%u [断图传 %.1fs]", cur_heat, max_heat, recover_sec);
        } else {
            ImGui::TextColored(heat_col, "热量: %.0f/%u (冷%.0f/s 死线%u)", cur_heat, max_heat, cool_rate, q2_heat);
        }
        ShowProgressBar(heat_col, heat_ratio, content_avail.x, bar_h);
        if (state.shooter_perm_locked) {
            ImGui::TextColored(ImVec4(1.0f, 0.15f, 0.15f, 1.0f), "发射机构已永久锁定!");
        }
    } else {
        ImGui::TextColored(no_data_col, "热量: --");
        ShowProgressBar(no_data_col, 0.0f, content_avail.x, bar_h);
    }

    // 4. 经验条
    if (has_dyn) {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "经验: %u (距升级 %u)", cur_exp, need_exp);
        ShowProgressBar(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), exp_ratio, content_avail.x, 3.0f);
    } else {
        ImGui::TextColored(no_data_col, "经验: --");
        ShowProgressBar(no_data_col, 0.0f, content_avail.x, 3.0f);
    }

    // 5. 允许发弹量 + 25m/s 射速防锁枪监控
    if (has_dyn) {
        const uint32_t remaining_ammo = state.robot_dynamic_status->remaining_ammo();
        const float fire_speed = state.robot_dynamic_status->last_projectile_fire_rate();
        const float speed_limit = is_heavy ? 16.5f : 25.0f;
        ImVec4 speed_col = fire_speed >= speed_limit - 0.5f
                                   ? ImVec4(1.0f, 0.2f, 0.2f, 1.0f)
                                   : (fire_speed >= speed_limit - 1.5f ? ImVec4(1.0f, 0.8f, 0.2f, 1.0f)
                                                                       : ImVec4(0.5f, 0.85f, 1.0f, 1.0f));
        ImGui::TextColored(ImVec4(0.5f, 0.85f, 1.0f, 1.0f), "余弹: %u", remaining_ammo);
        ImGui::SameLine(content_avail.x * 0.45f);
        ImGui::TextColored(speed_col, "射速: %.1f/%.1f", fire_speed, speed_limit);
    } else {
        ImGui::TextColored(no_data_col, "余弹: --");
        ImGui::SameLine(content_avail.x * 0.45f);
        ImGui::TextColored(no_data_col, "射速: --");
    }
    ImGui::Spacing();

    // 6. 状态指示灯（去掉 RM26 部署模式，加入脱战与远程补给灯）
    const bool is_ooc = has_dyn && state.robot_dynamic_status->is_out_of_combat();
    const bool can_remote = has_dyn && (state.robot_dynamic_status->can_remote_heal() || state.robot_dynamic_status->can_remote_ammo());
    const ImVec4 on_col(0.2f, 1.0f, 0.4f, 1.0f);
    const ImVec4 off_col(0.45f, 0.45f, 0.45f, 1.0f);

    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "状态:");
    ImGui::SameLine();
    ImGui::TextColored(state.auto_aim ? on_col : off_col, "自瞄");
    ImGui::SameLine();
    ImGui::TextColored(state.gyro ? on_col : off_col, "小陀螺");
    ImGui::SameLine();
    ImGui::TextColored(is_ooc ? on_col : off_col, "脱战");
    ImGui::SameLine();
    ImGui::TextColored(can_remote ? on_col : off_col, "可远补");
    if (is_heavy && state.robot_module_status.has_value()) {
        const bool has_42mm_perm = state.robot_module_status->modular_42mm() == 1;
        ImGui::SameLine();
        ImGui::TextColored(has_42mm_perm ? on_col : off_col, "42mm权限");
    }
    ImGui::Spacing();

    // 7. 关键模块离线告警（按 RM27 去掉激光检测）
    const char *module_names[] = {
            "主控", "电源管理", "图传", "RFID", "UWB",
            "装甲板(扣血)", "17mm测速(锁枪)", "42mm测速", "超电(扣血)", "灯条"};

    ImGui::TextColored(ImVec4(0.8f, 0.4f, 1.0f, 1.0f), "离线模块: ");
    ImGui::SameLine(0, 0);

    if (state.robot_module_status.has_value()) {
        uint32_t module_status[] = {
                state.robot_module_status->main_controller(),
                state.robot_module_status->power_manager(),
                state.robot_module_status->video_transmission(),
                state.robot_module_status->rfid(),
                state.robot_module_status->uwb(),
                state.robot_module_status->armor(),
                state.robot_module_status->small_shooter(),
                state.robot_module_status->big_shooter(),
                state.robot_module_status->capacitor(),
                state.robot_module_status->light_strip()};
        static_assert(std::size(module_names) == std::size(module_status));

        ImGuiTextBuffer buffer;
        for (size_t i = 0; i < std::size(module_names); i++) {
            // 步兵不装 42mm 测速（下标 7），重装不装 17mm 测速（下标 6），避免误报
            if (!is_heavy && i == 7) continue;
            if (is_heavy && i == 6) continue;
            if (module_status[i] != 1) {
                if (!buffer.empty()) buffer.append(", ");
                buffer.appendf("%s", module_names[i]);
            }
        }
        if (buffer.empty()) {
            ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.5f, 1.0f), "全部在线");
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.25f, 1.0f), "%s", buffer.c_str());
        }
    } else {
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "未知");
    }

    ImGui::End();
}