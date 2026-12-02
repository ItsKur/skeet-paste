#include "skeet/misc/restriction_tests.hpp"
#include "skeet/config_storage/storage.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace skeet;
namespace {
void check(bool condition, const char* message) {
    if (!condition) {
        std::printf("FAIL: %s\n", message);
        std::exit(1);
    }
}
client::Command sample() {
    client::Command command{};
    command.number = 17;
    command.tick = 1024;
    command.angles = {12.0f, 34.0f, -5.0f};
    command.movement.forward_move = 100.0f;
    command.movement.side_move = -20.0f;
    command.movement.buttons = 0x400004u;
    return command;
}
}
int main() {
    misc::RestrictionTestLogState telemetry;
    check(telemetry.sample(1, 17, "roll_45_written"), "first probe logs immediately");
    check(!telemetry.sample(1, 18, "roll_45_written"), "unchanged status is rate limited");
    check(telemetry.sample(1, 19, "skipped_attack"), "brief attack gate is logged immediately");
    check(telemetry.sample(1, 20, "roll_45_written"), "probe resume is logged immediately");
    check(telemetry.sample(2, 21, "nan_pitch_written"), "switching probes logs immediately");
    check(!telemetry.sample(2, 52, "nan_pitch_written"), "steady status waits 32 commands");
    check(telemetry.sample(2, 53, "nan_pitch_written"), "steady probes emit heartbeat");
    check(telemetry.sample(2, 1, "nan_pitch_written"), "command reset resumes logging");
    check(!telemetry.sample(0, 2, "off"), "disabled probe stops runtime samples");
    check(telemetry.sample(2, 3, "nan_pitch_written"), "reenabling probe logs immediately");
    check(!telemetry.sample(2, 0, "skipped_empty_tick"), "zero command never emits runtime sample");
    StandaloneConfigRegistries registry;
    misc::RestrictionTestConfig settings;
    misc::initialize_restriction_test_config(registry, settings);
    check(settings.mode.value == 0, "manual tests default off");
    const auto original = sample();
    auto command = original;
    misc::apply_restriction_test(settings, command);
    check(std::memcmp(&command, &original, sizeof command) == 0, "off preserves entire command");
    for (int mode : {-1, 5, 255}) {
        settings.mode.value = mode;
        command = original;
        misc::apply_restriction_test(settings, command);
        check(std::memcmp(&command, &original, sizeof command) == 0,
              "unknown config values leave commands untouched");
    }
    for (int mode = 1; mode <= 4; ++mode) {
        settings.mode.value = mode;
        command = original;
        misc::apply_restriction_test(settings, command);
        auto expected = original;
        switch (static_cast<misc::RestrictionTest>(mode)) {
        case misc::RestrictionTest::roll_45:
            expected.angles[2] = 45.0f;
            break;
        case misc::RestrictionTest::nan_pitch:
            check(std::isnan(command.angles[0]), "pitch probe produces NaN");
            expected.angles[0] = command.angles[0];
            break;
        case misc::RestrictionTest::nan_yaw:
            check(std::isnan(command.angles[1]), "yaw probe produces NaN");
            expected.angles[1] = command.angles[1];
            break;
        case misc::RestrictionTest::duck_without_bullrush:
            expected.movement.buttons &= ~0x400000u;
            break;
        default:
            break;
        }
        check(std::memcmp(&command, &expected, sizeof command) == 0,
              "each probe changes only its intended field");
        client::save_final_command(command);
        check(std::memcmp(command.saved_angles.data(), command.angles.data(),
                          sizeof(command.angles)) == 0 &&
                  command.saved_buttons == command.movement.buttons,
              "final command capture retains probe values including NaNs");
        for (int number : {0, -1}) {
            command = original;
            command.number = number;
            const auto idle = command;
            misc::apply_restriction_test(settings, command);
            check(std::memcmp(&command, &idle, sizeof command) == 0,
                  "empty and invalid command numbers are untouched");
        }
        ConfigBytes bytes;
        check(serialize_config_registry(registry.descriptors, bytes), "probe config serializes");
        StandaloneConfigRegistries restored_registry;
        misc::RestrictionTestConfig restored;
        misc::initialize_restriction_test_config(restored_registry, restored);
        const auto loaded = deserialize_config_registry(restored_registry.descriptors, bytes, false);
        check(loaded.matched == 1 && restored.mode.value == mode, "every probe round trips");
    }
    for (int mode = 1; mode <= 3; ++mode) {
        settings.mode.value = mode;
        for (unsigned button : {1u, 32u, 2048u}) {
            command = original;
            command.movement.buttons |= button;
            const auto action = command;
            misc::apply_restriction_test(settings, command);
            check(std::memcmp(&command, &action, sizeof command) == 0,
                  "angle probes do not override attack or use commands");
        }
    }
    settings.mode.value = int(misc::RestrictionTest::duck_without_bullrush);
    for (float interval : {1.0f / 64.0f, 1.0f / 128.0f}) {
        const int half = int(0.5f / interval);
        for (int limit : {1, 7, 14, 32}) {
            bool saw_duck = false, saw_stand = false, saw_send = false;
            for (int tick = 1; tick <= half * 2; ++tick) {
                command = original;
                command.number = tick;
                std::uint8_t send = 1;
                const int choked = tick % (std::min(limit, 14) + 1);
                check(misc::prepare_restriction_duck(settings, command, true, interval,
                                                    choked, limit, send), "standalone cycle runs");
                saw_duck |= (command.movement.buttons & 4u) != 0;
                saw_stand |= (command.movement.buttons & 4u) == 0;
                saw_send |= send != 0;
                check(!(command.movement.buttons & 0x400000u), "cycle never needs bullrush");
                check(send == (choked >= std::min(limit, 14)), "cycle respects choke cap");
                check(command.angles == original.angles &&
                          command.movement.forward_move == original.movement.forward_move,
                      "duck cycle preserves aim and movement speed");
            }
            check(saw_duck && saw_stand && saw_send, "cycle actually ducks, releases and sends");
        }
    }
    for (unsigned blocked : {1u, 2u, 32u, 2048u}) {
        command = original;
        command.movement.buttons |= blocked;
        const auto saved = command;
        std::uint8_t send = 1;
        check(!misc::prepare_restriction_duck(settings, command, true, 1.0f / 64.0f, 0, 14, send),
              "duck cycle pauses for attack, jump and use");
        check(std::memcmp(&saved, &command, sizeof command) == 0 && send == 1,
              "paused duck cycle preserves commands and send decision");
    }
    for (float interval : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN()}) {
        command = original;
        std::uint8_t send = 1;
        check(!misc::prepare_restriction_duck(settings, command, true, interval, 0, 14, send),
              "invalid timing cannot drive a duck cycle");
    }
    command = original;
    std::uint8_t send = 1;
    check(!misc::prepare_restriction_duck(settings, command, false, 1.0f / 64.0f, 0, 14, send),
          "airborne commands do not run duck cycle");
    check(!misc::prepare_restriction_duck(settings, command, true, 1.0f / 64.0f, 0, 0, send),
          "zero choke budget does not run duck cycle");
    settings.mode.value = 0;
    check(!misc::prepare_restriction_duck(settings, command, true, 1.0f / 64.0f, 0, 14, send),
          "disabled cycle cannot choke or duck");
    std::puts("PASS: restriction probes, command isolation and config round trips");
}
