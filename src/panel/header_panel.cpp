#include "header_panel.h"

void AddTextInTheCenterOfRect(ImDrawList *draw_list, const char *text_begin, const char *text_end, float left, float top, float right, float bottom, ImU32 col) {
    ImVec2 text_size = ImGui::CalcTextSize(text_begin, text_end);
    draw_list->AddText(ImVec2(left + (right - left) / 2 - text_size.x / 2, top + (bottom - top) / 2 - text_size.y / 2), col, text_begin, text_end);
}

const char *GetGameResultName(uint32_t game_result) {
    switch (game_result) {
        case 0:
            return "平局";
        case 1:
            return "红方胜利";
        case 2:
            return "蓝方胜利";
        default:
            return nullptr;
    }
}

const char *GetGameEndReasonName(uint32_t end_reason) {
    switch (end_reason) {
        case 1:
            return "基地被摧毁";
        case 2:
            return "控制度";
        case 3:
            return "总伤害";
        case 4:
            return "总血量";
        case 5:
            return "平局";
        case 6:
            return "异常终止";
        case 7:
            return "裁判判定";
        default:
            return nullptr;
    }
}

struct OutpostControlDisplay {
    const char *tag = "";
    ImU32 border_color;
    bool highlight_border = false;
};

// RM27 协议 p.54: outpost_R/B_status 1=己方完控, 2=己方临控, 3=对方临控, 4=对方完控
OutpostControlDisplay GetOutpostControlDisplay(uint32_t status,
                                               bool is_red_team,
                                               bool is_red_outpost,
                                               ImU32 red_color,
                                               ImU32 blue_color) {
    const ImU32 default_border = is_red_outpost ? red_color : blue_color;
    if (status < 1 || status > 4) {
        return {"", default_border, false};
    }
    const bool ally_controls = (status == 1 || status == 2);
    const bool is_full = (status == 1 || status == 4);
    const bool red_controls = is_red_team ? ally_controls : !ally_controls;

    if (red_controls == is_red_outpost && is_full) {
        return {"", default_border, false};
    }
    if (red_controls) {
        return {is_full ? " [红控]" : " [红临]",
                is_full ? red_color : IM_COL32(255, 200, 60, 255),
                true};
    }
    return {is_full ? " [蓝控]" : " [蓝临]",
            is_full ? blue_color : IM_COL32(255, 200, 60, 255),
            true};
}

void ShowHeaderPanel(const State &state) {
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("HeaderWindow", nullptr, window_flags)) {
        ImGui::End();
        return;
    }
    const ImVec2 window_pos = ImGui::GetWindowPos();
    const ImVec2 window_size = ImGui::GetWindowSize();
    ImDrawList *draw_list = ImGui::GetWindowDrawList();
    const char *text_begin, *text_end;

    uint32_t current_stage;
    int32_t stage_countdown_sec;
    bool is_paused;
    if (state.game_status.has_value()) {
        current_stage = state.game_status->current_stage();
        stage_countdown_sec = state.game_status->stage_countdown_sec();
        is_paused = state.game_status->is_paused();
        if (current_stage == 0) {
            stage_countdown_sec = 0;
        }
    } else {
        current_stage = 0;
        stage_countdown_sec = 0;
        is_paused = false;
    }

    // 比赛阶段显示
    ImGui::PushFont(ImGui::GetFont(), 14);
    const char *stage_text;
    std::string stage_text_storage;
    if (state.game_status.has_value()) {
        if (is_paused) {
            stage_text = "技术暂停中";
        } else {
            switch (current_stage) {
                case 0:
                    stage_text = "未开始比赛";
                    break;
                case 1:
                    stage_text = "准备阶段";
                    break;
                case 2:
                    stage_text = "裁判系统自检";
                    break;
                case 3:
                    stage_text = "五秒倒计时";
                    break;
                case 4:
                    stage_text = "比赛中";
                    break;
                case 5:
                    if (state.game_status->has_game_result()) {
                        const char *game_result_name = GetGameResultName(state.game_status->game_result());
                        if (game_result_name != nullptr) {
                            stage_text_storage = std::string("比赛结算: ") + game_result_name;
                            if (state.game_status->has_end_reason()) {
                                if (const char *reason_name = GetGameEndReasonName(state.game_status->end_reason())) {
                                    stage_text_storage += " (";
                                    stage_text_storage += reason_name;
                                    stage_text_storage += ")";
                                }
                            }
                            stage_text = stage_text_storage.c_str();
                            break;
                        }
                    }
                    stage_text = "比赛结算中";
                    break;
                default:
                    stage_text = "未知阶段";
                    break;
            }
        }
    } else {
        stage_text = "未连接";
    }
    ImVec2 stage_text_size = ImGui::CalcTextSize(stage_text);
    float stage_left = window_pos.x + (window_size.x - stage_text_size.x) / 2;
    float stage_top = window_pos.y + 12 * ImGui::GetScale() + 5 * ImGui::GetScale();
    draw_list->AddText(ImVec2(stage_left, stage_top), IM_COL32(255, 255, 255, 255), stage_text);
    ImGui::PopFont();

    // 倒计时
    ImGui::PushFont(ImGui::GetFont(), 22);
    if (state.game_status.has_value()) {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "%02d:%02d", stage_countdown_sec / 60, stage_countdown_sec % 60);
    } else {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "--:--");
    }
    ImVec2 countdown_text_size = ImGui::CalcTextSize(text_begin, text_end);
    float countdown_left = window_pos.x + (window_size.x - countdown_text_size.x) / 2;
    float countdown_right = countdown_left + countdown_text_size.x;
    float countdown_top = stage_top + stage_text_size.y + 10 * ImGui::GetScale();
    float countdown_bottom = countdown_top + 20 * ImGui::GetScale();
    draw_list->AddText(ImVec2(countdown_left, countdown_top + (countdown_bottom - countdown_top - countdown_text_size.y) / 2), IM_COL32(255, 255, 255, 255), text_begin, text_end);
    ImGui::PopFont();

    // 金币显示
    ImGui::PushFont(ImGui::GetFont(), 16);
    if (state.global_logistics_status.has_value()) {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "经济 %u", state.global_logistics_status->remaining_economy());
    } else {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "经济 --");
    }
    ImVec2 gold_size = ImGui::CalcTextSize(text_begin, text_end);
    float gold_top = countdown_bottom + 6 * ImGui::GetScale();
    draw_list->AddText(ImVec2(window_pos.x + (window_size.x - gold_size.x) / 2, gold_top), IM_COL32(255, 215, 0, 255), text_begin, text_end);
    ImGui::PopFont();

    // 前哨站血条和基地血条 (RM27: 前哨上限 1000, 基地上限 10000, 新增累计控制度 CP)
    ImU32 red_color = IM_COL32(250, 63, 64, 255);
    ImU32 blue_color = IM_COL32(3, 187, 245, 255);
    ImU32 red_color_translated = IM_COL32(250, 63, 64, 50);
    ImU32 blue_color_translated = IM_COL32(3, 187, 245, 50);
    float rounding = 15 * ImGui::GetScale();
    float base_health_horizontal_padding = 24 * ImGui::GetScale();
    float outpost_length_ratio = 0.2f;
    float building_health_top = window_pos.y + 12 * ImGui::GetScale();
    float building_health_bottom = building_health_top + 30 * ImGui::GetScale();
    float red_health_left = window_pos.x + base_health_horizontal_padding;
    float red_health_right = countdown_left - base_health_horizontal_padding;
    float blue_health_left = countdown_right + base_health_horizontal_padding;
    float blue_health_right = window_pos.x + window_size.x - base_health_horizontal_padding;
    float red_outpost_health_left = red_health_left;
    float red_outpost_health_right = red_health_left + (red_health_right - red_health_left) * outpost_length_ratio - base_health_horizontal_padding / 2;
    float red_base_health_left = red_health_left + (red_health_right - red_health_left) * outpost_length_ratio + base_health_horizontal_padding / 2;
    float red_base_health_right = red_health_right;
    float blue_outpost_health_left = blue_health_right - (blue_health_right - blue_health_left) * outpost_length_ratio + base_health_horizontal_padding / 2;
    float blue_outpost_health_right = blue_health_right;
    float blue_base_health_left = blue_health_left;
    float blue_base_health_right = blue_health_right - (blue_health_right - blue_health_left) * outpost_length_ratio - base_health_horizontal_padding / 2;
    constexpr uint32_t outpost_max_health = 1000;
    constexpr uint32_t base_max_health = 10000;
    const bool is_red_team = !state.robot_static_status.has_value() || state.robot_static_status->robot_id() < 100;
    uint32_t red_outpost_health = 0, red_outpost_status = 0, red_base_health = 0, red_base_ctrl = 0;
    uint32_t blue_outpost_health = 0, blue_outpost_status = 0, blue_base_health = 0, blue_base_ctrl = 0;
    uint32_t red_cp = 0, blue_cp = 0;
    if (state.global_unit_status.has_value()) {
        const auto &unit = *state.global_unit_status;
        red_outpost_health = unit.outpost_r_health();
        red_outpost_status = unit.outpost_r_status();
        blue_outpost_health = unit.outpost_b_health();
        blue_outpost_status = unit.outpost_b_status();
        if (is_red_team) {
            red_base_health = unit.base_health();
            red_base_ctrl = unit.base_shield();
            blue_base_health = unit.enemy_base_health();
            blue_base_ctrl = unit.enemy_base_shield();
            red_cp = unit.total_cp_ally();
            blue_cp = unit.total_cp_enemy();
        } else {
            red_base_health = unit.enemy_base_health();
            red_base_ctrl = unit.enemy_base_shield();
            blue_base_health = unit.base_health();
            blue_base_ctrl = unit.base_shield();
            red_cp = unit.total_cp_enemy();
            blue_cp = unit.total_cp_ally();
        }
    }

    // RM27 累计控制度显示
    const bool has_unit_status = state.global_unit_status.has_value();
    ImGui::PushFont(ImGui::GetFont(), 13);
    if (has_unit_status) {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "CP %u : %u", red_cp, blue_cp);
    } else {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "CP -- : --");
    }
    ImVec2 cp_size = ImGui::CalcTextSize(text_begin, text_end);
    draw_list->AddText(ImVec2(window_pos.x + (window_size.x - cp_size.x) / 2, gold_top + gold_size.y + 4 * ImGui::GetScale()), IM_COL32(140, 235, 255, 255), text_begin, text_end);
    ImGui::PopFont();

    // 绘制血条背景
    draw_list->AddRectFilled(ImVec2(red_outpost_health_left, building_health_top), ImVec2(red_outpost_health_right, building_health_bottom), red_color_translated, rounding, ImDrawFlags_RoundCornersLeft);
    draw_list->AddRectFilled(ImVec2(red_base_health_left, building_health_top), ImVec2(red_base_health_right, building_health_bottom), red_color_translated, rounding, ImDrawFlags_RoundCornersLeft);
    draw_list->AddRectFilled(ImVec2(blue_outpost_health_left, building_health_top), ImVec2(blue_outpost_health_right, building_health_bottom), blue_color_translated, rounding, ImDrawFlags_RoundCornersRight);
    draw_list->AddRectFilled(ImVec2(blue_base_health_left, building_health_top), ImVec2(blue_base_health_right, building_health_bottom), blue_color_translated, rounding, ImDrawFlags_RoundCornersRight);

    // 绘制血条填充
    if (has_unit_status && red_outpost_health > 0) {
        const float ratio = std::clamp(static_cast<float>(red_outpost_health) / static_cast<float>(outpost_max_health), 0.0f, 1.0f);
        draw_list->AddRectFilled(ImVec2(red_outpost_health_left + (red_outpost_health_right - red_outpost_health_left) * (1.0f - ratio), building_health_top), ImVec2(red_outpost_health_right, building_health_bottom), red_color, rounding, ImDrawFlags_RoundCornersLeft);
    }
    if (has_unit_status && red_base_health > 0) {
        const float ratio = std::clamp(static_cast<float>(red_base_health) / static_cast<float>(base_max_health), 0.0f, 1.0f);
        draw_list->AddRectFilled(ImVec2(red_base_health_left + (red_base_health_right - red_base_health_left) * (1.0f - ratio), building_health_top), ImVec2(red_base_health_right, building_health_bottom), red_color, rounding, ImDrawFlags_RoundCornersLeft);
    }
    if (has_unit_status && blue_outpost_health > 0) {
        const float ratio = std::clamp(static_cast<float>(blue_outpost_health) / static_cast<float>(outpost_max_health), 0.0f, 1.0f);
        draw_list->AddRectFilled(ImVec2(blue_outpost_health_left, building_health_top), ImVec2(blue_outpost_health_left + (blue_outpost_health_right - blue_outpost_health_left) * ratio, building_health_bottom), blue_color, rounding, ImDrawFlags_RoundCornersRight);
    }
    if (has_unit_status && blue_base_health > 0) {
        const float ratio = std::clamp(static_cast<float>(blue_base_health) / static_cast<float>(base_max_health), 0.0f, 1.0f);
        draw_list->AddRectFilled(ImVec2(blue_base_health_left, building_health_top), ImVec2(blue_base_health_left + (blue_base_health_right - blue_base_health_left) * ratio, building_health_bottom), blue_color, rounding, ImDrawFlags_RoundCornersRight);
    }

    // 绘制血条边框（阵地处于临控或易主状态时加粗高亮警示边框）
    const ImU32 contested_border_color = IM_COL32(255, 200, 60, 255);
    const OutpostControlDisplay red_outpost_ctrl = has_unit_status
                                                           ? GetOutpostControlDisplay(red_outpost_status, is_red_team, true, red_color, blue_color)
                                                           : OutpostControlDisplay{"", red_color, false};
    const OutpostControlDisplay blue_outpost_ctrl = has_unit_status
                                                            ? GetOutpostControlDisplay(blue_outpost_status, is_red_team, false, red_color, blue_color)
                                                            : OutpostControlDisplay{"", blue_color, false};
    const bool red_base_contested = has_unit_status && red_base_ctrl == 2;
    const bool blue_base_contested = has_unit_status && blue_base_ctrl == 2;

    draw_list->AddRect(ImVec2(red_outpost_health_left, building_health_top), ImVec2(red_outpost_health_right, building_health_bottom),
                       red_outpost_ctrl.border_color, rounding, red_outpost_ctrl.highlight_border ? 2.5f : 1.0f, ImDrawFlags_RoundCornersLeft);
    draw_list->AddRect(ImVec2(red_base_health_left, building_health_top), ImVec2(red_base_health_right, building_health_bottom),
                       red_base_contested ? contested_border_color : red_color, rounding, red_base_contested ? 2.5f : 1.0f, ImDrawFlags_RoundCornersLeft);
    draw_list->AddRect(ImVec2(blue_outpost_health_left, building_health_top), ImVec2(blue_outpost_health_right, building_health_bottom),
                       blue_outpost_ctrl.border_color, rounding, blue_outpost_ctrl.highlight_border ? 2.5f : 1.0f, ImDrawFlags_RoundCornersRight);
    draw_list->AddRect(ImVec2(blue_base_health_left, building_health_top), ImVec2(blue_base_health_right, building_health_bottom),
                       blue_base_contested ? contested_border_color : blue_color, rounding, blue_base_contested ? 2.5f : 1.0f, ImDrawFlags_RoundCornersRight);

    // 血条文本 (RM27: base_shield/outpost_*_status 为阵地控制状态，不叠加到血量数值；无数据时显示 --)
    ImGui::PushFont(ImGui::GetFont(), 16);
    if (has_unit_status) {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "%u/%u%s", red_outpost_health, outpost_max_health, red_outpost_ctrl.tag);
    } else {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "--");
    }
    AddTextInTheCenterOfRect(draw_list, text_begin, text_end, red_outpost_health_left, building_health_top, red_outpost_health_right, building_health_bottom, IM_COL32(255, 255, 255, 255));
    if (has_unit_status) {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "%u/%u%s", red_base_health, base_max_health, red_base_ctrl == 2 ? " [临控]" : "");
    } else {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "--");
    }
    AddTextInTheCenterOfRect(draw_list, text_begin, text_end, red_base_health_left, building_health_top, red_base_health_right, building_health_bottom, IM_COL32(255, 255, 255, 255));
    if (has_unit_status) {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "%u/%u%s", blue_outpost_health, outpost_max_health, blue_outpost_ctrl.tag);
    } else {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "--");
    }
    AddTextInTheCenterOfRect(draw_list, text_begin, text_end, blue_outpost_health_left, building_health_top, blue_outpost_health_right, building_health_bottom, IM_COL32(255, 255, 255, 255));
    if (has_unit_status) {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "%u/%u%s", blue_base_health, base_max_health, blue_base_ctrl == 2 ? " [临控]" : "");
    } else {
        ImFormatStringToTempBuffer(&text_begin, &text_end, "--");
    }
    AddTextInTheCenterOfRect(draw_list, text_begin, text_end, blue_base_health_left, building_health_top, blue_base_health_right, building_health_bottom, IM_COL32(255, 255, 255, 255));
    ImGui::PopFont();

    // RM27 机器人血量条（4 地面作战槽位：1 重装 / 3 步兵 / 4 步兵 / 7 哨兵）
    float robot_bar_top = building_health_bottom + 30 * ImGui::GetScale();
    float robot_bar_bottom = robot_bar_top + 4 * ImGui::GetScale();
    float red_robot_bar_left = red_health_left;
    float red_robot_bar_right = red_health_right;
    float blue_robot_bar_left = blue_health_left;
    float blue_robot_bar_right = blue_health_right;
    const char *robot_names[] = {"重装", "工程", "步兵", "步兵", "步兵", "指挥手", "哨兵", "飞镖", "雷达"};
    static_assert(sizeof(state.red_robots) / sizeof(state.red_robots[0]) == sizeof(robot_names) / sizeof(robot_names[0]));
    int ids[] = {1, 3, 4, 7};
    int ids_size = std::size(ids);
    float robot_bar_spacing = 10.0f * ImGui::GetScale();
    ImU32 bg_color = IM_COL32(50, 50, 50, 255);
    float red_robot_bar_item_width = (red_robot_bar_right - red_robot_bar_left - robot_bar_spacing * static_cast<float>(ids_size - 1)) / static_cast<float>(ids_size);
    float blue_robot_bar_item_width = (blue_robot_bar_right - blue_robot_bar_left - robot_bar_spacing * static_cast<float>(ids_size - 1)) / static_cast<float>(ids_size);
    ImGui::PushFont(ImGui::GetFont(), 12);
    for (int i = 0; i < ids_size; i++) {
        int id = ids[i];
        const RobotStatus &robot = state.red_robots[id - 1];
        float bar_left = red_robot_bar_left + static_cast<float>(i) * (red_robot_bar_item_width + robot_bar_spacing);
        float bar_right = bar_left + red_robot_bar_item_width;
        bool show_health = robot.max_health > 0;
        draw_list->AddRectFilled(ImVec2(bar_left, robot_bar_top), ImVec2(bar_right, robot_bar_bottom), bg_color, 2.0f);
        if (show_health) {
            float ratio = std::clamp(static_cast<float>(robot.health) / static_cast<float>(robot.max_health), 0.0f, 1.0f);
            if (ratio > 0.0f) {
                draw_list->AddRectFilled(ImVec2(bar_left, robot_bar_top), ImVec2(bar_left + (bar_right - bar_left) * ratio, robot_bar_bottom), red_color, 2.0f);
            }
        }
        ImFormatStringToTempBuffer(&text_begin, &text_end, "%d %s", id, robot_names[id - 1]);
        ImVec2 id_size = ImGui::CalcTextSize(text_begin, text_end);
        draw_list->AddText(ImVec2(bar_left + (red_robot_bar_item_width - id_size.x) / 2, robot_bar_top - 2 - id_size.y), IM_COL32(255, 255, 255, 255), text_begin, text_end);
        if (show_health) {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "%u/%u", robot.health, robot.max_health);
        } else {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "-");
        }
        ImVec2 health_size = ImGui::CalcTextSize(text_begin, text_end);
        float health_text_y = robot_bar_bottom + 2;
        draw_list->AddText(ImVec2(bar_left + (red_robot_bar_item_width - health_size.x) / 2, health_text_y), IM_COL32(255, 255, 255, 255), text_begin, text_end);
        if (has_unit_status && (is_red_team || robot.bullets > 0)) {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "弹:%d", robot.bullets);
        } else {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "弹:-");
        }
        ImVec2 bullets_size = ImGui::CalcTextSize(text_begin, text_end);
        draw_list->AddText(ImVec2(bar_left + (red_robot_bar_item_width - bullets_size.x) / 2, health_text_y + health_size.y + 1), IM_COL32(200, 200, 200, 255), text_begin, text_end);
    }
    for (int i = 0; i < ids_size; i++) {
        int id = ids[i];
        const RobotStatus &robot = state.blue_robots[id - 1];
        float bar_left = blue_robot_bar_left + static_cast<float>(i) * (blue_robot_bar_item_width + robot_bar_spacing);
        float bar_right = bar_left + blue_robot_bar_item_width;
        bool show_health = robot.max_health > 0;
        draw_list->AddRectFilled(ImVec2(bar_left, robot_bar_top), ImVec2(bar_right, robot_bar_bottom), bg_color, 2.0f);
        if (show_health) {
            float ratio = std::clamp(static_cast<float>(robot.health) / static_cast<float>(robot.max_health), 0.0f, 1.0f);
            if (ratio > 0.0f) {
                draw_list->AddRectFilled(ImVec2(bar_left, robot_bar_top), ImVec2(bar_left + (bar_right - bar_left) * ratio, robot_bar_bottom), blue_color, 2.0f);
            }
        }
        ImFormatStringToTempBuffer(&text_begin, &text_end, "%d %s", id, robot_names[id - 1]);
        ImVec2 id_size = ImGui::CalcTextSize(text_begin, text_end);
        draw_list->AddText(ImVec2(bar_left + (blue_robot_bar_item_width - id_size.x) / 2, robot_bar_top - 2 - id_size.y), IM_COL32(255, 255, 255, 255), text_begin, text_end);
        if (show_health) {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "%u/%u", robot.health, robot.max_health);
        } else {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "-");
        }
        ImVec2 health_size = ImGui::CalcTextSize(text_begin, text_end);
        float health_text_y = robot_bar_bottom + 2;
        draw_list->AddText(ImVec2(bar_left + (blue_robot_bar_item_width - health_size.x) / 2, health_text_y), IM_COL32(255, 255, 255, 255), text_begin, text_end);
        if (has_unit_status && (!is_red_team || robot.bullets > 0)) {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "弹:%d", robot.bullets);
        } else {
            ImFormatStringToTempBuffer(&text_begin, &text_end, "弹:-");
        }
        ImVec2 bullets_size = ImGui::CalcTextSize(text_begin, text_end);
        draw_list->AddText(ImVec2(bar_left + (blue_robot_bar_item_width - bullets_size.x) / 2, health_text_y + health_size.y + 1), IM_COL32(200, 200, 200, 255), text_begin, text_end);
    }
    ImGui::PopFont();

    ImGui::End();
}
