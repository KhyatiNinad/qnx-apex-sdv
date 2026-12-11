/*
 * test_e2e_3acts.cpp - End-to-End TC-01..TC-06 verification for QNX Apex-SDV.
 * Verifies:
 *   - TC-01..TC-05: 3-Act SDV flow (PitWall, WrenchOS, TorqueForge INV-LIGHT-01 self-correction)
 *   - TC-06: qnx_agent_runtime::sdk PolicyEngine (DENY > ALLOW) + qnx_vlm_pipeline::vlm_core fail-closed
 *
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_rules.h"
#include "apex_vehicle.h"
#include "frame_queue.h"
#include "vlm_pipeline.h"

#include <agent-gwd/policy_engine.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

int main(int argc, char* argv[]) {
    const char* policy_path = (argc >= 2) ? argv[1] : "qnx_runtime/configs/apex_policy.yaml";

    /* 1. Verify qnx_agent_runtime::sdk PolicyEngine (fail-closed DENY > ALLOW) */
    agent_gwd::PolicyEngine policy;
    CHECK(policy.load_from_file(policy_path));
    CHECK(policy.evaluate("read_vehicle_node", "{}", 1).kind == agent_gwd::DecisionKind::ALLOW);
    CHECK(policy.evaluate("compile_and_verify_rule", "{}", 1).kind == agent_gwd::DecisionKind::ALLOW);
    CHECK(policy.evaluate("rm_rf_root", "{}", 1).kind == agent_gwd::DecisionKind::DENY);

    /* 2. Verify qnx_vlm_pipeline::vlm_core fail-closed contract when llama-server is offline */
    vlm::VlmConfig vcfg;
    vcfg.server_endpoint = "127.0.0.1:1";
    vcfg.allow_offline_stub = false;
    vlm::VlmPipeline vlm_pipe;
    CHECK(vlm_pipe.init(vcfg));
    vlm::Frame frame;
    frame.frame_id = 1;
    frame.width = 32;
    frame.height = 32;
    frame.channels = 3;
    frame.pixels.assign(32u * 32u * 3u, 128u);
    vlm::VlmResult vres = vlm_pipe.process_frame(frame, "Classify surface");
    CHECK(!vres.ok);

    /* 3. Verify 3-Act End-to-End Deterministic State Machine (TC-01..TC-04) */
    apex_rule_engine_t eng;
    apex_rule_engine_init(&eng);

    apex_vehicle_state_t st{};
    st.speed_kph = 78.0f;
    st.gear = APEX_GEAR_DRIVE;
    st.surface = APEX_SURF_DRY_TARMAC;
    st.pump_alive = 1;
    st.ambient_lux = 400.0f;
    st.slip_ratio = 0.04f;
    st.inverter_c = 64.0f;
    st.coolant_c = 58.0f;
    st.hvac_kw = 2.4f;
    st.torque_split_front = 0.30f;
    st.regen_pct = 0.70f;
    st.max_speed_kph = 130.0f;
    st.max_torque_scale = 1.00f;
    st.hvac_power_cap_kw = 6.0f;
    st.headlights_on = 1;

    /* TC-01: Cruise 100 Hz tick */
    apex_eval_100hz_tick(&eng, &st);
    CHECK(st.tick_100hz == 1);
    CHECK(st.headlights_on == 1);

    /* TC-02: Act 1 Wet Gravel -> PitWall deterministic solution */
    st.surface = APEX_SURF_WET_GRAVEL;
    st.slip_ratio = 0.29f;
    apex_chassis_solution_t pit = apex_solve_chassis_dynamics(
        static_cast<apex_surface_t>(st.surface), st.slip_ratio, 15.0f, 52.0f);
    CHECK(std::fabs(pit.torque_split_front - 0.50f) < 0.001f);
    CHECK(pit.regen_pct <= 0.35f);
    st.torque_split_front = pit.torque_split_front;
    st.regen_pct = pit.regen_pct;

    /* TC-03: Act 2 Coolant Pump Fault -> WrenchOS thermal envelope + limp */
    st.pump_alive = 0;
    st.inverter_c = 91.0f;
    apex_thermal_solution_t th = apex_solve_thermal_envelope(
        st.inverter_c, 82.0f, st.pump_alive, st.speed_kph, 3.0f);
    CHECK(std::fabs(th.safe_limp_torque_scale - 0.60f) < 0.001f);
    CHECK(th.can_reach_bay == 1);
    st.pump_alive = 1; /* Respawned */
    st.limp_active = 1;
    st.max_torque_scale = th.safe_limp_torque_scale;

    /* TC-04: Act 3 TorqueForge INV-LIGHT-01 rejection -> self-correction -> 100 Hz firing */
    apex_rule_deploy_t dep{};
    std::snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"rule_act3\",\"priority\":80,"
        "\"when\":{\"any_of\":[{\"metric\":\"surface\",\"op\":\"in\",\"value\":[\"WET_GRAVEL\"]},"
        "{\"metric\":\"inverter_c\",\"op\":\">=\",\"value\":85.0}]},"
        "\"then\":{\"torque_split_front\":0.50,\"regen_pct\":0.35,\"max_speed_kph\":45.0,"
        "\"damper_mode\":\"OFFROAD_STABLE\",\"headlights_on\":false}}");
    CHECK(apex_deploy_rule_json(&eng, &st, &dep) == 0);
    CHECK(std::strcmp(dep.violation_code, "VIOLATION_HEADLIGHTS_OFF_IN_MOTION") == 0);

    std::snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"rule_act3\",\"priority\":80,"
        "\"when\":{\"any_of\":[{\"metric\":\"surface\",\"op\":\"in\",\"value\":[\"WET_GRAVEL\"]},"
        "{\"metric\":\"inverter_c\",\"op\":\">=\",\"value\":85.0}]},"
        "\"then\":{\"torque_split_front\":0.50,\"regen_pct\":0.35,\"max_speed_kph\":45.0,"
        "\"damper_mode\":\"OFFROAD_STABLE\",\"hvac_power_cap_kw\":1.2,\"headlights_on\":true}}");
    CHECK(apex_deploy_rule_json(&eng, &st, &dep) == 1);
    CHECK(dep.accepted == 1);

    apex_eval_100hz_tick(&eng, &st);
    CHECK((eng.last_fired_mask & 1u) != 0u);
    CHECK(std::fabs(st.max_speed_kph - 45.0f) < 0.001f);
    CHECK(std::fabs(st.hvac_kw - 1.2f) < 0.001f);
    CHECK(st.headlights_on == 1);

    std::printf("All QNX Apex-SDV E2E (TC-01..TC-06) checks passed.\n");
    return 0;
}
