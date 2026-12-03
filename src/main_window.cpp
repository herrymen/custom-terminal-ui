#include "main_window.h"
#include "keyboard_mouse_state_manager.h"
#include "logging/logging.h"
#include "panel/bottom_panel.h"
#include "panel/buff_panel.h"
#include "panel/crosshair.h"
#include "panel/custom_video_panel.h"
#include "panel/header_panel.h"
#include "panel/log_panel.h"
#include "panel/mini_map.h"
#include "panel/robot_status_panel.h"
#include "panel/start_panel.h"

namespace {

    std::optional<std::pair<std::string, std::string>> SplitByComma(const std::string &param) {
        size_t comma_pos = param.find(',');
        if (comma_pos != std::string::npos) {
            return std::make_pair(param.substr(0, comma_pos), param.substr(comma_pos + 1));
        }
        return std::nullopt;
    }

    void AppendLogBuffer(State &state, std::vector<LogEntry> &buffer, int type, const std::string &text) {
        LogEntry log_entry;
        time_t now = time(nullptr);
        tm *timeinfo = localtime(&now);
        strftime(log_entry.time, sizeof(log_entry.time), "%H:%M:%S", timeinfo);
        log_entry.type = type;
        log_entry.text = text;
        log_entry.sequence = state.next_log_sequence++;
        buffer.push_back(log_entry);
        if (buffer.size() > 50) {
            buffer.erase(buffer.begin());
        }
    }

    void EmitUiLog(int type, const char *scope, const std::string &text) {
        switch (type) {
            case 0:
                SPDLOG_INFO("{}{}", scope, text);
                break;
            case 1:
                SPDLOG_WARN("{}{}", scope, text);
                break;
            case 2:
                SPDLOG_ERROR("{}{}", scope, text);
                break;
            default:
                SPDLOG_INFO("{}{}", scope, text);
                break;
        }
    }

    ImVec2 FitImageSize(const ImVec2 &available_size, const ImVec2 &texture_size) {
        if (available_size.x <= 0.0f || available_size.y <= 0.0f || texture_size.x <= 0.0f || texture_size.y <= 0.0f) {
            return ImVec2(0.0f, 0.0f);
        }

        const float image_aspect = texture_size.x / texture_size.y;
        const float available_aspect = available_size.x / available_size.y;
        if (image_aspect > available_aspect) {
            return ImVec2(available_size.x, available_size.x / image_aspect);
        }
        return ImVec2(available_size.y * image_aspect, available_size.y);
    }

}// namespace

void AppendVehicleLog(State &state, int type, const std::string &text) {
    AppendLogBuffer(state, state.vehicle_logs, type, text);
    EmitUiLog(type, "本车日志: ", text);
}

void AppendSystemLog(State &state, int type, const std::string &text) {
    AppendLogBuffer(state, state.system_logs, type, text);
    EmitUiLog(type, "系统日志: ", text);
}

State CreateInitialState() {
    State state;
    for (size_t i = 0; i < std::size(state.red_robots); i++) {
        RobotStatus robot;
        robot.health = 0;
        robot.bullets = 0;
        state.red_robots[i] = robot;
        state.blue_robots[i] = robot;
    }
    return state;
}

bool ShowMainWindow(const State &state,
                    RoboGo::io::MqttClient &mqtt_client,
                    ImTextureRef video_texture_ref,
                    const ImVec2 &video_size,
                    ImTextureRef custom_video_texture_ref,
                    const ImVec2 &custom_video_size,
                    const bool using_custom_video_as_main,
                    const bool prefer_custom_video_as_main,
                    const bool udp_video_display_ready,
                    const bool custom_video_display_ready,
                    const bool udp_video_inverted,
                    const ImTextureRef mini_map_texture_ref,
                    const ImVec2 &mini_map_texture_size) {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const auto frame_now = std::chrono::steady_clock::now();

    // RM27 7.1.2 合规：黄牌遮挡期间图传画面、小地图、自定义 UI 均不可使用
    if (state.yellow_card_blackout_until.has_value() && frame_now < *state.yellow_card_blackout_until) {
        const float remaining_sec = std::chrono::duration<float>(*state.yellow_card_blackout_until - frame_now).count();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(viewport->Size, ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGuiWindowFlags blackout_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                          ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoBringToFrontOnFocus;
        if (ImGui::Begin("YellowCardBlackout", nullptr, blackout_flags)) {
            ImDrawList *dl = ImGui::GetWindowDrawList();
            const ImVec2 center(viewport->Size.x * 0.5f, viewport->Size.y * 0.5f);
            const char *title = "黄牌处罚遮挡中";
            char countdown_buf[64];
            std::snprintf(countdown_buf, sizeof(countdown_buf), "剩余 %.1f 秒", std::max(0.0f, remaining_sec));

            ImGui::PushFont(ImGui::GetFont(), 32);
            const ImVec2 title_size = ImGui::CalcTextSize(title);
            dl->AddText(ImVec2(center.x - title_size.x * 0.5f, center.y - title_size.y - 8.0f),
                        IM_COL32(255, 210, 40, 255), title);
            ImGui::PopFont();

            ImGui::PushFont(ImGui::GetFont(), 22);
            const ImVec2 cd_size = ImGui::CalcTextSize(countdown_buf);
            dl->AddText(ImVec2(center.x - cd_size.x * 0.5f, center.y + 8.0f),
                        IM_COL32(235, 235, 235, 255), countdown_buf);
            ImGui::PopFont();
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return false;
    }

    ImGuiStyle &style = ImGui::GetStyle();
    float font_size = ImGui::GetFontSize();

    const ImTextureRef background_video_texture_ref = using_custom_video_as_main
                                                              ? custom_video_texture_ref
                                                              : video_texture_ref;
    const ImVec2 background_video_size = using_custom_video_as_main
                                                 ? custom_video_size
                                                 : video_size;
    const bool background_video_display_ready = using_custom_video_as_main
                                                        ? custom_video_display_ready
                                                        : udp_video_display_ready;
    ImVec2 main_image_min(0.0f, 0.0f);
    ImVec2 main_image_max = viewport->Size;
    if (background_video_display_ready && background_video_texture_ref.GetTexID() != ImTextureID_Invalid) {
        ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
        if (background_video_size.x > 0.0f && background_video_size.y > 0.0f && using_custom_video_as_main) {
            const ImVec2 fitted_size = FitImageSize(viewport->Size, background_video_size);
            main_image_min = ImVec2((viewport->Size.x - fitted_size.x) * 0.5f,
                                    (viewport->Size.y - fitted_size.y) * 0.5f);
            main_image_max = ImVec2(main_image_min.x + fitted_size.x, main_image_min.y + fitted_size.y);
            draw_list->AddImage(background_video_texture_ref, main_image_min, main_image_max, ImVec2(0, 0), ImVec2(1, 1));
        } else {
            draw_list->AddImage(background_video_texture_ref, ImVec2(0, 0), viewport->Size, ImVec2(0, 0), ImVec2(1, 1));
        }
    }

    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, viewport->Size.y * 0.15f));
    ShowHeaderPanel(state);

    float robot_status_panel_height = font_size * 11 + style.SeparatorSize + 4.0f * 4 + style.ItemSpacing.y * 11 + style.WindowPadding.y * 2;
    ImGui::SetNextWindowPos(ImVec2(0, viewport->Size.y - robot_status_panel_height), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x * 0.2f, robot_status_panel_height));
    ShowRobotStatusPanel(state);

    const float left_panel_width = viewport->Size.x * 0.2f;
    const float left_panel_top = viewport->Size.y * 0.15f;
    const float left_panel_total_height = viewport->Size.y - viewport->Size.y * 0.2f - robot_status_panel_height;
    const float left_panel_spacing = style.ItemSpacing.y;
    const float custom_video_panel_height = (left_panel_total_height - left_panel_spacing) * 0.5f;
    const float log_panel_height = left_panel_total_height - left_panel_spacing - custom_video_panel_height;
    const ImTextureRef secondary_video_texture_ref = using_custom_video_as_main
                                                             ? video_texture_ref
                                                             : custom_video_texture_ref;
    const ImVec2 secondary_video_size = using_custom_video_as_main
                                                ? video_size
                                                : custom_video_size;
    const bool secondary_video_display_ready = using_custom_video_as_main
                                                       ? udp_video_display_ready
                                                       : custom_video_display_ready;
    const char *secondary_video_title = using_custom_video_as_main
                                                ? "UDP 视频流"
                                                : "本车视频";
    std::string secondary_video_unavailable_message;
    if (!secondary_video_display_ready) {
        if (using_custom_video_as_main) {
            secondary_video_unavailable_message = prefer_custom_video_as_main
                                                          ? "UDP 视频流当前不可用。"
                                                          : "UDP 视频流当前不可用，主画面正在临时使用 CustomByteBlock 视频流；UDP 恢复后会自动切回。";
        } else if (udp_video_display_ready) {
            secondary_video_unavailable_message = prefer_custom_video_as_main
                                                          ? "CustomByteBlock 视频流当前不可用，恢复后会自动切换到主画面。"
                                                          : "等待 CustomByteBlock 视频流...";
        } else {
            secondary_video_unavailable_message = prefer_custom_video_as_main
                                                          ? "当前两路视频都不可用，主画面偏好为 CustomByteBlock 视频流。"
                                                          : "当前两路视频都不可用，主画面偏好为 UDP 视频流。";
        }
    }

    ImGui::SetNextWindowPos(ImVec2(0, left_panel_top), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(left_panel_width, custom_video_panel_height));
    const bool toggle_udp_video_inversion_requested = ShowCustomVideoPanel(
            secondary_video_texture_ref,
            secondary_video_size,
            secondary_video_title,
            secondary_video_display_ready,
            secondary_video_unavailable_message,
            udp_video_inverted);

    ImGui::SetNextWindowPos(ImVec2(0, left_panel_top + custom_video_panel_height + left_panel_spacing), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(left_panel_width, log_panel_height));
    ShowLogPanel(state);

    if (is_in_game_mode()) {
        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, viewport->Size.y));
        ShowCrosshair(state);
    } else {
        float width = 750 * ImGui::GetScale();
        float height = 500 * ImGui::GetScale();
        ImGui::SetNextWindowPos(ImVec2((viewport->Size.x - width) / 2, (viewport->Size.y - height) / 2), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height));
        StartPanel(state, mqtt_client);
    }

    float mini_map_width = viewport->Size.x * 0.2f;
    float mini_map_height = mini_map_width / 28 * 15;
    ImGui::SetNextWindowPos(ImVec2(viewport->Size.x - mini_map_width, viewport->Size.y - mini_map_height), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(mini_map_width, mini_map_height));
    ShowMiniMap(state, mqtt_client, mini_map_texture_ref, mini_map_texture_size);

    float buff_panel_width = viewport->Size.x * 0.2f;
    float buff_panel_height = viewport->Size.y - viewport->Size.y * 0.15f - mini_map_height;
    ImGui::SetNextWindowPos(ImVec2(viewport->Size.x - buff_panel_width, viewport->Size.y * 0.15f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(buff_panel_width, buff_panel_height));
    ShowBuffPanel(state);

    ShowBottomPanel(state);

    if (state.red_card_ejected) {
        ImDrawList *fg = ImGui::GetForegroundDrawList();
        const char *banner_text = "红牌警告：当前机器人已被罚下";
        ImGui::PushFont(ImGui::GetFont(), 22);
        const ImVec2 text_size = ImGui::CalcTextSize(banner_text);
        const float scale = ImGui::GetScale();
        const float pad_x = 18.0f * scale;
        const float pad_y = 8.0f * scale;
        const float center_x = viewport->Size.x * 0.5f;
        const float top_y = viewport->Size.y * 0.16f;
        ImVec2 box_min(center_x - text_size.x * 0.5f - pad_x, top_y);
        ImVec2 box_max(center_x + text_size.x * 0.5f + pad_x, top_y + text_size.y + pad_y * 2.0f);
        fg->AddRectFilled(box_min, box_max, IM_COL32(160, 18, 18, 235), 6.0f * scale);
        fg->AddRect(box_min, box_max, IM_COL32(255, 80, 80, 255), 6.0f * scale, 2.0f * scale);
        fg->AddText(ImVec2(box_min.x + pad_x, box_min.y + pad_y), IM_COL32(255, 255, 255, 255), banner_text);
        ImGui::PopFont();
    }

    return toggle_udp_video_inversion_requested;
}

void UpdateState(State &state) {
    auto now = std::chrono::steady_clock::now();
    const std::size_t previous_size = state.active_buffs.size();
    std::erase_if(state.active_buffs,
                  [now](const BuffWithTimestamp &buff_entry) {
                      auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                                             now - buff_entry.update_time)
                                             .count();
                      return elapsed >= static_cast<int>(buff_entry.buff.buff_left_time());
                  });
    const std::size_t removed = previous_size - state.active_buffs.size();
    if (removed > 0) {
        SPDLOG_DEBUG("清理过期Buff removed={} remaining={}", removed, state.active_buffs.size());
    }
    if (state.map_click_info_time.has_value()
        && (now - *state.map_click_info_time) >= kMapClickMarkerLifetime) {
        state.map_click_info.reset();
        state.map_click_info_time.reset();
    }
    if (state.yellow_card_blackout_until.has_value() && now >= *state.yellow_card_blackout_until) {
        state.yellow_card_blackout_until.reset();
    }
}

void PublishCustomControlIfDue(State &state, RoboGo::io::MqttClient &mqtt_client) {
    const auto now = std::chrono::steady_clock::now();
    if (!IsCustomControlPublishDue(state.last_custom_control_publish_time, now)) {
        return;
    }
    if (!state.robot_static_status.has_value() || !state.global_unit_status.has_value()) {
        return;
    }

    const auto &robot_health = state.global_unit_status->robot_health();
    const auto robot_health_size = robot_health.size();
    const auto half_robot_health_size = robot_health_size / 2;
    if (half_robot_health_size < static_cast<int>(kCustomControlRobotCount)
        || robot_health_size < half_robot_health_size + static_cast<int>(kCustomControlRobotCount)) {
        return;
    }

    std::array<uint16_t, kCustomControlRobotCount> enemy_health{};
    for (size_t k = 0; k < kCustomControlRobotCount; k++) {
        const int enemy_index = half_robot_health_size + static_cast<int>(k);
        const uint16_t hp = static_cast<uint16_t>(std::min(robot_health[enemy_index], uint32_t{65535}));
        enemy_health[k] = hp;
    }

    static uint8_t debug_increment_counter = 0;
    const uint8_t current_debug_counter = debug_increment_counter;
    debug_increment_counter = static_cast<uint8_t>(debug_increment_counter + 1);
    auto data = BuildCustomControlPayload(enemy_health, current_debug_counter);

    CustomControl custom_control;
    custom_control.set_data(std::string(data.begin(), data.end()));
    std::string serialized;
    if (custom_control.SerializeToString(&serialized)) {
        mqtt_client.publish("CustomControl", serialized);
        state.last_custom_control_publish_time = now;
    }
    SPDLOG_DEBUG("CustomControl 已发出: 重装={} 步兵3={} 步兵4={} 哨兵={} 计数器={}",
                 enemy_health[0],
                 enemy_health[1],
                 enemy_health[2],
                 enemy_health[3],
                 data[kCustomControlDebugCounterOffset]);
}

void HandleMqttMessage(State &state,
                       RoboGo::io::MqttClient &mqtt_client,
                       const std::string &topic,
                       const std::string &payload,
                       const CustomByteBlockPacketHandler &custom_byte_block_packet_handler) {
    (void) mqtt_client;
    // MQTT 入站消息的统一分发入口：
    // 1. 根据 topic 选择对应的 protobuf 类型并反序列化 payload。
    // 2. 把最新数据写入 State，供各个 ImGui 面板读取显示。
    const auto log_parse_failure = [&](const std::string &current_topic) {
        SPDLOG_ERROR("MQTT消息解析失败 topic={} bytes={}", current_topic, payload.size());
    };
    const auto log_parse_success = [&](const std::string &current_topic, const auto &) {
        SPDLOG_DEBUG("MQTT消息解析成功 topic={}", current_topic);
    };

    // 普通同步类消息：解析成功后直接覆盖 State 中的最新快照。
    if (topic == "GameStatus") {
        GameStatus game_status;
        if (game_status.ParseFromString(payload)) {
            log_parse_success(topic, game_status);
            const bool round_changed = state.game_status.has_value()
                                       && state.game_status->current_round() != game_status.current_round();
            if (round_changed || game_status.current_stage() < 4) {
                state.overheat_video_cutoff = false;
                state.shooter_perm_locked = false;
                state.yellow_card_blackout_until.reset();
                state.red_card_ejected = false;
            }
            state.game_status = game_status;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "GlobalUnitStatus") {
        GlobalUnitStatus global_unit_status;
        if (global_unit_status.ParseFromString(payload)) {
            log_parse_success(topic, global_unit_status);
            state.global_unit_status = global_unit_status;

            // RM27 GlobalUnitStatus.robot_health 数组顺序：
            // 己方 1(重装), 3(步兵), 4(步兵), 7(哨兵) + 对方 1, 3, 4, 7 (共 8 个)
            const auto &robot_health = global_unit_status.robot_health();
            const auto update_robot_health = [](RobotStatus &robot, uint32_t health) {
                robot.health = health;
                robot.max_health = std::max(robot.max_health, health);
            };
            bool is_red_team = state.robot_static_status.has_value() && state.robot_static_status->robot_id() < 100;
            auto robot_health_size = robot_health.size();
            auto half_robot_health_size = robot_health_size / 2;

            constexpr std::array<int, 4> kRm27ClientIndices = {0, 2, 3, 6};// 1号重装, 3号步兵, 4号步兵, 7号哨兵
            const int health_count = std::min<int>(half_robot_health_size, static_cast<int>(kRm27ClientIndices.size()));
            for (int i = 0; i < health_count; i++) {
                const int self_index = i;
                const int enemy_index = i + half_robot_health_size;
                const int client_index = kRm27ClientIndices[i];
                if (is_red_team) {
                    update_robot_health(state.red_robots[client_index], robot_health[self_index]);
                    update_robot_health(state.blue_robots[client_index], robot_health[enemy_index]);
                } else {
                    update_robot_health(state.blue_robots[client_index], robot_health[self_index]);
                    update_robot_health(state.red_robots[client_index], robot_health[enemy_index]);
                }
            }

            // RM27 GlobalUnitStatus.robot_bullets：己方 1, 3, 4, 7 剩余发弹量（兼容 4 项仅己方或 8 项双方）
            const auto &robot_bullets = global_unit_status.robot_bullets();
            const int robot_bullets_size = robot_bullets.size();
            if (robot_bullets_size == 4) {
                for (int i = 0; i < 4; i++) {
                    const int client_index = kRm27ClientIndices[i];
                    if (is_red_team) {
                        state.red_robots[client_index].bullets = robot_bullets[i];
                    } else {
                        state.blue_robots[client_index].bullets = robot_bullets[i];
                    }
                }
            } else if (robot_bullets_size >= 8) {
                const int half_bullets = robot_bullets_size / 2;
                const int bullets_count = std::min<int>(half_bullets, static_cast<int>(kRm27ClientIndices.size()));
                for (int i = 0; i < bullets_count; i++) {
                    const int client_index = kRm27ClientIndices[i];
                    if (is_red_team) {
                        state.red_robots[client_index].bullets = robot_bullets[i];
                        state.blue_robots[client_index].bullets = robot_bullets[i + half_bullets];
                    } else {
                        state.blue_robots[client_index].bullets = robot_bullets[i];
                        state.red_robots[client_index].bullets = robot_bullets[i + half_bullets];
                    }
                }
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "GlobalLogisticsStatus") {
        GlobalLogisticsStatus global_logistics_status;
        if (global_logistics_status.ParseFromString(payload)) {
            log_parse_success(topic, global_logistics_status);
            state.global_logistics_status = global_logistics_status;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "GlobalSpecialMechanism") {
        GlobalSpecialMechanism global_special_mechanism;
        if (global_special_mechanism.ParseFromString(payload)) {
            log_parse_success(topic, global_special_mechanism);
            state.global_special_mechanism = global_special_mechanism;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "Event") {
        Event event;
        if (event.ParseFromString(payload)) {
            log_parse_success(topic, event);
            LogEntry log_entry;
            time_t now = time(nullptr);
            tm *timeinfo = localtime(&now);
            strftime(log_entry.time, sizeof(log_entry.time), "%H:%M:%S", timeinfo);
            log_entry.type = 0;
            switch (event.event_id()) {
                case 1: {
                    // RM27 协议 p.57: 参数 1 为被击杀者，参数 2 为击杀者（如 "1,101" 代表蓝方重装击毁红方重装）
                    auto parts = SplitByComma(event.param());
                    if (parts.has_value()) {
                        log_entry.text = GetRobotName(parts->second) + " 击毁了 " + GetRobotName(parts->first);
                    } else {
                        log_entry.text = "击杀事件: " + event.param();
                    }
                    break;
                }
                case 2: {
                    // 前哨站被摧毁事件（参数值为被击毁的目标 id，红方前哨站为 11，蓝方前哨站为 111）
                    const std::string &param = event.param();
                    std::string target_name;
                    if (param == "11") {
                        target_name = "红方前哨站";
                    } else if (param == "111") {
                        target_name = "蓝方前哨站";
                    } else {
                        target_name = "前哨站" + param;
                    }
                    log_entry.text = target_name + "被摧毁";
                    break;
                }
                case 3: {
                    // TODO 暂时不处理
                    return;
                    // 当前大能量机关被成功激活的灯臂数量、平均环数（仅大能量机关被激活时触发该事件，参数值为激活成功臂数，平均环数(浮点数)，比如”10,9.6”代表激活十个灯臂，平均环数为 9.6）
                    auto parts = SplitByComma(event.param());
                    if (parts.has_value()) {
                        log_entry.text = "大能量机关激活成功: " + parts->first + "个灯臂，平均环数" + parts->second;
                    } else {
                        log_entry.text = "大能量机关激活: " + event.param();
                    }
                    break;
                }
                case 4: {
                    // 能量机关进入已激活状态（激活类型 1：小能量机关，2：大能量机关）
                    const std::string &param = event.param();
                    if (param == "1") {
                        log_entry.text = "小能量机关已激活";
                    } else if (param == "2") {
                        log_entry.text = "大能量机关已激活";
                    } else {
                        log_entry.text = "能量机关已激活: " + param;
                    }
                    break;
                }
                case 5:
                case 6: {
                    // RM27 协议 p.57: R/B 前哨阵地控制状态 (1=红方临控, 2=红方完控, 3=蓝方临控, 4=蓝方完控)
                    const char *zone_name = (event.event_id() == 5) ? "R 前哨阵地" : "B 前哨阵地";
                    const std::string &param = event.param();
                    std::string state_name;
                    if (param == "1") state_name = "红方临时控制";
                    else if (param == "2") state_name = "红方完全控制";
                    else if (param == "3") state_name = "蓝方临时控制";
                    else if (param == "4") state_name = "蓝方完全控制";
                    else state_name = param;
                    log_entry.text = std::string(zone_name) + (state_name.empty() ? "控制状态变更" : (": " + state_name));
                    break;
                }
                case 7: {
                    // RM27 协议 p.57: R 基地阵地控制方 (1=红方完全控制, 2=蓝方临时控制)
                    const std::string &param = event.param();
                    if (param == "1") {
                        log_entry.text = "R 基地阵地: 红方完全控制";
                    } else if (param == "2") {
                        log_entry.type = 1;
                        log_entry.text = "R 基地阵地: 蓝方临时控制";
                    } else {
                        log_entry.text = "R 基地阵地控制变更" + (param.empty() ? "" : (": " + param));
                    }
                    break;
                }
                case 8: {
                    // RM27 协议 p.57: B 基地阵地控制方 (1=蓝方完全控制, 2=红方临时控制)
                    const std::string &param = event.param();
                    if (param == "1") {
                        log_entry.text = "B 基地阵地: 蓝方完全控制";
                    } else if (param == "2") {
                        log_entry.type = 1;
                        log_entry.text = "B 基地阵地: 红方临时控制";
                    } else {
                        log_entry.text = "B 基地阵地控制变更" + (param.empty() ? "" : (": " + param));
                    }
                    break;
                }
                case 9: {
                    // 飞镖命中（第一个参数为命中方，1 为红方命中，2 为蓝方命中；第二个参数值为命中目标）
                    auto parts = SplitByComma(event.param());
                    if (parts.has_value()) {
                        std::string side_name = (parts->first == "1") ? "红方" : "蓝方";
                        const std::string &target = parts->second;

                        std::string target_name;
                        if (target == "1") target_name = "前哨站";
                        else if (target == "2")
                            target_name = "基地固定目标";
                        else if (target == "3")
                            target_name = "基地随机固定目标";
                        else if (target == "4")
                            target_name = "基地随机移动目标";
                        else if (target == "5")
                            target_name = "基地末端移动目标";
                        else
                            target_name = "目标" + target;

                        log_entry.text = side_name + "飞镖命中" + target_name;
                    } else {
                        log_entry.text = "飞镖命中: " + event.param();
                    }
                    break;
                }
                case 10: {
                    // 对方飞镖闸门开启（无参数）
                    log_entry.text = "对方飞镖闸门开启";
                    break;
                }
                case 11: {
                    // 基地遭到攻击（每次触发存在 5s 内置冷却）
                    log_entry.type = 1;
                    log_entry.text = "基地遭到攻击";
                    break;
                }
                case 12: {
                    // 对方前哨站停转（无参数）
                    log_entry.text = "对方前哨站停转";
                    break;
                }
                case 13: {
                    // 对方基地护甲展开（无参数）
                    log_entry.text = "对方基地护甲展开";
                    break;
                }
                case 14: {
                    // RM27: 重装战亡/装配临时激活缓冲期
                    log_entry.text = "重装战亡，进入临时激活缓冲期";
                    break;
                }
                case 15: {
                    // 装配结果事件
                    const std::string &param = event.param();
                    std::string result_name;
                    if (param == "0") result_name = "成功";
                    else if (param == "1")
                        result_name = "拔出";
                    else if (param == "2")
                        result_name = "超时";
                    else if (param == "3")
                        result_name = "离开装配区过久";
                    else if (param == "4")
                        result_name = "重装战亡";
                    else if (param == "5")
                        result_name = "四级难度未满足完成协作时限";
                    else if (param == "6")
                        result_name = "主动退出";
                    else if (param == "7")
                        result_name = "完成装配但结算时未检测到有能量单元";
                    else if (param == "8")
                        result_name = "缓冲期到期，装配流程强制结束";
                    else
                        result_name = "未知结果(" + param + ")";
                    log_entry.text = "装配结果: " + result_name;
                    break;
                }
                case 16: {
                    // RM27 新增: 重装成功安装 42mm 发射机构
                    log_entry.text = "重装成功安装 42mm 发射机构" + (event.param().empty() ? "" : (": " + event.param()));
                    break;
                }
                default: {
                    log_entry.text = "未知事件: ID=" + std::to_string(event.event_id()) + ", 参数=" + event.param();
                    break;
                }
            }
            AppendSystemLog(state, log_entry.type, log_entry.text);
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotInjuryStat") {
        RobotInjuryStat robot_injury_stat;
        if (robot_injury_stat.ParseFromString(payload)) {
            log_parse_success(topic, robot_injury_stat);
            state.robot_injury_stat = robot_injury_stat;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotRespawnStatus") {
        RobotRespawnStatus robot_respawn_status;
        if (robot_respawn_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_respawn_status);
            state.robot_respawn_status = robot_respawn_status;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotStaticStatus") {
        RobotStaticStatus robot_static_status;
        if (robot_static_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_static_status);
            state.robot_static_status = robot_static_status;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotDynamicStatus") {
        RobotDynamicStatus robot_dynamic_status;
        if (robot_dynamic_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_dynamic_status);
            state.robot_dynamic_status = robot_dynamic_status;

            // RM27 5.1.3 状态锁存：Q1 > Q0 断图传直到 Q1 == 0；Q1 >= Q2 当局永久锁枪
            if (state.robot_static_status.has_value() && state.robot_static_status->max_heat() > 0) {
                const uint32_t robot_id = state.robot_static_status->robot_id();
                const bool is_heavy = (robot_id == 1 || robot_id == 101);
                const float q0 = static_cast<float>(state.robot_static_status->max_heat());
                const float q2 = q0 + (is_heavy ? 200.0f : 100.0f);
                const float cur_heat = robot_dynamic_status.current_heat();

                if (cur_heat >= q2) {
                    if (!state.shooter_perm_locked) {
                        AppendSystemLog(state, 2, "严重超热量(>=Q2)！发射机构当局永久锁定");
                    }
                    state.shooter_perm_locked = true;
                    state.overheat_video_cutoff = true;
                } else if (cur_heat > q0) {
                    if (!state.overheat_video_cutoff) {
                        AppendSystemLog(state, 1, "超热量(>Q0)！锁枪并断开图传，等待热量归零");
                    }
                    state.overheat_video_cutoff = true;
                } else if (state.overheat_video_cutoff && cur_heat <= 0.01f) {
                    state.overheat_video_cutoff = false;
                    AppendSystemLog(state, 0, "热量已归零，图传恢复");
                }
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotModuleStatus") {
        RobotModuleStatus robot_module_status;
        if (robot_module_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_module_status);
            state.robot_module_status = robot_module_status;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotPosition") {
        // TODO 这里文档没有把坐标系没说清楚，需要实际测试。猜测也许与雷达站是一样的？
        RobotPosition robot_position;
        if (robot_position.ParseFromString(payload)) {
            log_parse_success(topic, robot_position);
            state.robot_position = robot_position;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "Buff") {
        Buff buff;
        if (buff.ParseFromString(payload)) {
            log_parse_success(topic, buff);
            BuffWithTimestamp buff_entry;
            buff_entry.buff = buff;
            buff_entry.update_time = std::chrono::steady_clock::now();
            auto it = std::ranges::find_if(state.active_buffs, [&buff](const BuffWithTimestamp &existing) {
                return existing.buff.robot_id() == buff.robot_id() && existing.buff.buff_type() == buff.buff_type();
            });
            if (it != state.active_buffs.end()) {
                it->buff = buff;
                it->update_time = buff_entry.update_time;
                SPDLOG_INFO("更新Buff robot_id={} buff_type={} left_time={}",
                            buff.robot_id(),
                            buff.buff_type(),
                            buff.buff_left_time());
            } else {
                state.active_buffs.push_back(buff_entry);
                SPDLOG_INFO("新增Buff robot_id={} buff_type={} left_time={}",
                            buff.robot_id(),
                            buff.buff_type(),
                            buff.buff_left_time());
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "PenaltyInfo") {
        PenaltyInfo penalty_info;
        if (penalty_info.ParseFromString(payload)) {
            log_parse_success(topic, penalty_info);
            LogEntry log_entry;
            time_t now = time(nullptr);
            tm *timeinfo = localtime(&now);
            strftime(log_entry.time, sizeof(log_entry.time), "%H:%M:%S", timeinfo);
            log_entry.type = 1;
            uint32_t penalty_type = penalty_info.penalty_type();
            uint32_t penalty_effect_sec = penalty_info.penalty_effect_sec();
            std::string penalty_name;
            switch (penalty_type) {
                case 1:
                    penalty_name = "黄牌";
                    break;
                case 2:
                    penalty_name = "双方黄牌";
                    break;
                case 3:
                    penalty_name = "红牌";
                    log_entry.type = 2;
                    state.red_card_ejected = true;
                    break;
                case 4:
                    penalty_name = "超功率";
                    break;
                case 5:
                    penalty_name = "超热量";
                    break;
                case 6:
                    penalty_name = "超射速";
                    break;
                default:
                    penalty_name = "未知判罚类型(" + std::to_string(penalty_type) + ")";
                    break;
            }
            // RM27 7.1.2: 连续黄牌遮挡时间叠加计算，遮挡期强制退出地图标点模式
            if (penalty_type == 1 || penalty_type == 2) {
                const uint32_t blackout_sec = penalty_effect_sec > 0 ? penalty_effect_sec : (penalty_type == 2 ? 2u : 5u);
                const auto steady_now = std::chrono::steady_clock::now();
                const auto base = (state.yellow_card_blackout_until.has_value() && *state.yellow_card_blackout_until > steady_now)
                                          ? *state.yellow_card_blackout_until
                                          : steady_now;
                state.yellow_card_blackout_until = base + std::chrono::seconds(blackout_sec);
                exit_marker_mode();
            }
            log_entry.text = penalty_name + ", 受罚效果时长" + std::to_string(penalty_effect_sec) + "秒";
            AppendSystemLog(state, log_entry.type, log_entry.text);
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotPathPlanInfo") {
        RobotPathPlanInfo robot_path_plan_info;
        if (robot_path_plan_info.ParseFromString(payload)) {
            log_parse_success(topic, robot_path_plan_info);
            state.robot_path_plan_info = robot_path_plan_info;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "MapClickInfo") {
        MapClickInfo map_click_info;
        if (map_click_info.ParseFromString(payload)) {
            log_parse_success(topic, map_click_info);
            state.map_click_info = map_click_info;
            state.map_click_info_time = std::chrono::steady_clock::now();
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RadarInfoToClient") {
        RadarInfoToClient radar_info_to_client;
        if (radar_info_to_client.ParseFromString(payload)) {
            log_parse_success(topic, radar_info_to_client);
            state.radar_info_to_client = radar_info_to_client;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "CustomByteBlock") {
        CustomByteBlock custom_byte_block;
        if (custom_byte_block.ParseFromString(payload)) {
            log_parse_success(topic, custom_byte_block);
            const std::string &data = custom_byte_block.data();
            if (!data.empty() && custom_byte_block_packet_handler) {
                custom_byte_block_packet_handler(std::span<const uint8_t>(
                        reinterpret_cast<const uint8_t *>(data.data()),
                        data.size()));
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "TechCoreMotionStateSync") {
        TechCoreMotionStateSync tech_core_motion_state_sync;
        if (tech_core_motion_state_sync.ParseFromString(payload)) {
            log_parse_success(topic, tech_core_motion_state_sync);
            state.tech_core_motion_state_sync = tech_core_motion_state_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotPerformanceSelectionSync") {
        RobotPerformanceSelectionSync robot_performance_selection_sync;
        if (robot_performance_selection_sync.ParseFromString(payload)) {
            log_parse_success(topic, robot_performance_selection_sync);
            state.robot_performance_selection_sync = robot_performance_selection_sync;
            state.last_received_robot_performance_selection_sync = std::chrono::steady_clock::now();
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RuneStatusSync") {
        RuneStatusSync rune_status_sync;
        if (rune_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, rune_status_sync);
            state.rune_status_sync = rune_status_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "SentryStatusSync") {
        SentryStatusSync sentry_status_sync;
        if (sentry_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, sentry_status_sync);
            state.sentry_status_sync = sentry_status_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "DartSelectTargetStatusSync") {
        DartSelectTargetStatusSync dart_select_target_status_sync;
        if (dart_select_target_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, dart_select_target_status_sync);
            state.dart_select_target_status_sync = dart_select_target_status_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "SentryCtrlResult") {
        SentryCtrlResult sentry_ctrl_result;
        if (sentry_ctrl_result.ParseFromString(payload)) {
            log_parse_success(topic, sentry_ctrl_result);
            state.sentry_ctrl_result = sentry_ctrl_result;
        } else {
            log_parse_failure(topic);
        }
    } else {
        SPDLOG_WARN("收到未处理MQTT话题 topic={} bytes={}", topic, payload.size());
    }
}

std::string GetRobotName(const std::string &robot_id) {
    if (robot_id.empty()) {
        SPDLOG_WARN("收到空机器人ID");
        return "未知机器人";
    }

    int id = 0;
    try {
        id = std::stoi(robot_id);
    } catch (const std::exception &error) {
        SPDLOG_WARN("机器人ID解析失败 robot_id={} message={}", robot_id, error.what());
        return "未知机器人";
    }
    bool is_red = id < 100;
    int num = is_red ? id : id - 100;

    std::string prefix = is_red ? "红方" : "蓝方";
    std::string suffix;

    switch (num) {
        case 1:
            suffix = "重装";
            break;
        case 2:
            suffix = "工程";
            break;
        case 3:
            suffix = "步兵3";
            break;
        case 4:
            suffix = "步兵4";
            break;
        case 5:
            suffix = "步兵5";
            break;
        case 6:
            suffix = "指挥手";
            break;
        case 7:
            suffix = "哨兵";
            break;
        case 8:
            suffix = "飞镖";
            break;
        case 9:
            suffix = "雷达";
            break;
        case 10:
            suffix = "基地";
            break;
        case 11:
            suffix = "前哨站";
            break;
        default:
            suffix = std::to_string(num) + "号";
            break;
    }

    return prefix + suffix;
}
