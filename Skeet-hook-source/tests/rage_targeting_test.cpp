#include "skeet/rage/scanning_geometry.hpp"
#include "skeet/rage/targeting_commit.hpp"
#include "skeet/rage_hitchance.hpp"
#include <vector>
#include <cassert>
#include <cstdlib>

namespace {
using namespace skeet;
using namespace skeet::rage;

class ClearTraceEngine : public BallisticEngine {
public:
    std::int32_t filter_type(const BallisticFilter&) override {
        std::abort();
    }
    void bind_source(const BallisticFilter&, BallisticEntity) override {}
    void bind_last_hit(const BallisticFilter&, BallisticEntity) override {}
    bool accepts(const BallisticFilter&, BallisticEntity, std::uint32_t) override {
        std::abort();
    }
    std::uint32_t point_contents(const BallisticVector&, std::uint32_t, bool) override {
        std::abort();
    }
    void trace_ray(const BallisticTraceRequest& request, BallisticTrace& trace) override {
        trace.fraction = 1.0f;
        for (std::size_t axis = 0; axis != 3; ++axis)
            trace.end[axis] = request.ray.start[axis] + request.ray.delta[axis];
    }
    void clip_ray_to_entity(const BallisticRay&, std::uint32_t, BallisticEntity,
                            BallisticTrace&) override {
        std::abort();
    }
    PenetrationSurface surface(std::int16_t) override {
        std::abort();
    }
    BallisticEntity entity(std::int32_t) override {
        std::abort();
    }
    std::int32_t maximum_clients() override {
        std::abort();
    }
    BallisticEntityInfo entity_info(BallisticEntity) override {
        std::abort();
    }
    BallisticEntityInfo clip_entity_info(BallisticEntity) override {
        std::abort();
    }
    BallisticBreakableInfo breakable_info(BallisticEntity) override {
        std::abort();
    }
    BallisticModelInfo model_info(std::int32_t) override {
        std::abort();
    }
    std::uint8_t damage_mode(BallisticEntity) override {
        std::abort();
    }
    void set_damage_mode(BallisticEntity, std::uint8_t) override {
        std::abort();
    }
    bool has_engine_breakable_callback() override {
        std::abort();
    }
    bool engine_breakable(BallisticEntity) override {
        std::abort();
    }
    BallisticRules rules() override {
        std::abort();
    }
};

void keeps_alternate_hitgroups() {
    std::array<TargetPoint, 3> points{};
    points[0].hitgroup = 2;
    points[0].damage = 111;
    points[0].priority = 300;
    points[1].hitgroup = 2;
    points[1].damage = 110;
    points[1].priority = 200;
    points[2].hitgroup = 3;
    points[2].damage = 100;
    points[2].priority = 100;

    TargetCandidate candidate{};
    select_target_points(candidate, points, ~0U);
    assert(candidate.primary.hitgroup == 2);
    assert((candidate.flags & 8U) && candidate.alternate_first.hitgroup == 3);

    points[0].flags = 1;
    candidate = {};
    candidate.prefer_safe = true;
    select_target_points(candidate, points, ~0U);
    assert((candidate.flags & 8U) && candidate.alternate_first.damage == 110);
    assert((candidate.flags & 0x10U) && candidate.alternate_second.hitgroup == 3);

    candidate = {};
    select_target_points(candidate, std::span(points).first(2), ~0U);
    assert(!(candidate.flags & 0x18U));
}

void safe_shotgun_uses_total_damage() {
    ClearTraceEngine engine;
    BallisticQuery bullet;
    bullet.base_damage = 25.9f;
    bullet.range = 1000.0f;
    bullet.range_modifier = 1.0f;
    bullet.weapon_id = 35;
    bullet.reserved = 4;
    RageScanHitbox body{};
    body.hitgroup = 2;
    body.capsule = {{120, 0, 0}, {120, 0, 0}, 5};
    const std::span<const RageScanHitbox> pose(&body, 1);
    const std::uint8_t penetration = 0;
    FinalHitchanceSample input{
        nullptr,     0,           penetration,
        1,           2,           {0, 0, 0},
        {120, 0, 0}, {120, 0, 0}, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
        100,         2,           1.0f,
        1.0f,        true,        {pose, pose, pose},
        {},          {},          {},
    };
    input.captured_bullet = &bullet;
    const auto plan = plan_final_hitchance(true, 0.75f, 0, 2, {});
    const std::array<RageSpreadSample, 128> samples{};
    assert(evaluate_final_hitchance_inline(engine, input, samples, plan).fraction == 1.0f);
    input.minimum_damage = 101;
    assert(evaluate_final_hitchance_inline(engine, input, samples, plan).fraction == 0.0f);
}
// Only index 7 (leg) is on the ray; a short model must still reach it past missing 15..18.
void short_model_reaches_legs() {
    const RageBoxClipper no_boxes{nullptr, nullptr};
    for (const std::size_t size : {std::size_t(13), std::size_t(19)}) {
        std::vector<RageScanHitbox> boxes(size);
        for (std::size_t i = 0; i != size; ++i)
            boxes[i] = {2, {{100, 1000, 0}, {100, 1000, 0}, 5}, nullptr, {}};
        boxes[7] = {6, {{100, 0, 0}, {100, 0, 0}, 5}, nullptr, {}};
        const auto hit = intersect_scan_hitboxes({{0, 0, 0}, {200, 0, 0}}, boxes, no_boxes);
        assert(hit.found && hit.hitbox == 7);
        const RageHitchanceInput input{{0, 0, 0}, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 200, boxes,
                                       2, 6, 0.0f};
        assert(evaluate_rage_hitchance(input, {}, no_boxes).hits == 32);
    }
}
// Primary fails final hitchance, alternate on the same record passes: same command fires it.
void falls_back_to_alternate_in_same_command() {
    TargetCandidate base{};
    base.primary.hitgroup = 1;
    base.alternate_first.hitgroup = 3;
    base.flags = 8U;
    const auto passes_body = [](TargetCandidate& c) { return [&c] { return c.primary.hitgroup == 3; }; };

    auto candidate = base;
    assert(evaluate_with_alternates(candidate, true, passes_body(candidate)));
    assert(candidate.primary.hitgroup == 3 && !(candidate.flags & 8U));

    candidate = base;
    assert(!evaluate_with_alternates(candidate, true, [] { return false; }));

    candidate = base; // not firing this tick: keep the primary for the next command
    assert(!evaluate_with_alternates(candidate, false, passes_body(candidate)));
    assert(candidate.primary.hitgroup == 1);
}
} // namespace

int main() {
    falls_back_to_alternate_in_same_command();
    short_model_reaches_legs();
    keeps_alternate_hitgroups();
    safe_shotgun_uses_total_damage();
}
