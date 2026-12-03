#include "custom_control_payload.h"

std::array<uint8_t, kCustomControlPayloadSize> BuildCustomControlPayload(
    std::span<const uint16_t, kCustomControlRobotCount> enemy_health,
    uint8_t debug_counter) {
    std::array<uint8_t, kCustomControlPayloadSize> data{};
    for (size_t k = 0; k < kCustomControlRobotCount; k++) {
        const uint16_t hp = enemy_health[k];
        data[k * 2] = static_cast<uint8_t>(hp & 0xFF);
        data[k * 2 + 1] = static_cast<uint8_t>((hp >> 8) & 0xFF);
    }

    data[kCustomControlDebugCounterOffset] = debug_counter;
    return data;
}

bool IsCustomControlPublishDue(std::optional<std::chrono::steady_clock::time_point> last_publish_time,
                               std::chrono::steady_clock::time_point now) {
    return !last_publish_time.has_value() || now - *last_publish_time >= kCustomControlPublishInterval;
}
