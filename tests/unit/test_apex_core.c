/*
 * test_apex_core.c - Unit tests for QNX Apex-SDV deterministic core & invariant verifier.
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_rules.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static apex_vehicle_state_t make_cruise_state(void) {
    apex_vehicle_state_t s;
    memset(&s, 0, sizeof(s));
    s.speed_kph = 78.0f;
    s.gear = APEX_GEAR_DRIVE;
    s.surface = APEX_SURF_DRY_TARMAC;
    s.pump_alive = 1;
    s.ambient_lux = 400.0f;
    s.slip_ratio = 0.04f;
    s.inverter_c = 64.0f;
    s.coolant_c = 58.0f;
    s.hvac_kw = 2.4f;
    s.torque_split_front = 0.30f;
    s.regen_pct = 0.70f;
    s.max_speed_kph = 130.0f;
    s.max_torque_scale = 1.00f;
    s.hvac_power_cap_kw = 6.0f;
    s.headlights_on = 1;
    return s;
}

static void test_chassis_dynamics(void) {
    apex_chassis_solution_t dry = apex_solve_chassis_dynamics(APEX_SURF_DRY_TARMAC, 0.04f, 2.0f, 78.0f);
    CHECK(fabsf(dry.mu_eff - 0.85f) < 0.001f);
    CHECK(fabsf(dry.torque_split_front - 0.30f) < 0.001f);

    apex_chassis_solution_t gravel = apex_solve_chassis_dynamics(APEX_SURF_WET_GRAVEL, 0.29f, 18.0f, 52.0f);
    CHECK(fabsf(gravel.mu_eff - 0.38f) < 0.001f);
    CHECK(fabsf(gravel.torque_split_front - 0.50f) < 0.001f);
    CHECK(gravel.regen_pct <= 0.35f);
    CHECK(gravel.damper_mode == APEX_DAMPER_OFFROAD_STABLE);
}

static void test_thermal_envelope(void) {
    apex_thermal_solution_t fault = apex_solve_thermal_envelope(91.0f, 82.0f, 0, 60.0f, 3.0f);
    CHECK(fabsf(fault.delta_t_crit_c - 14.0f) < 0.001f);
    CHECK(fault.time_to_derate_s > 50.0f && fault.time_to_derate_s < 120.0f);
    CHECK(fabsf(fault.safe_limp_torque_scale - 0.60f) < 0.001f);
    CHECK(fault.can_reach_bay == 1);
}

static void test_inv_light_01_rejection_and_self_correction(void) {
    apex_rule_engine_t eng;
    apex_rule_engine_init(&eng);
    apex_vehicle_state_t s = make_cruise_state();

    /* Step 1: Unsafe NL rule attempts to cut headlights while moving */
    apex_rule_deploy_t dep;
    memset(&dep, 0, sizeof(dep));
    snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"rule_gravel_thermal\",\"priority\":80,"
        "\"when\":{\"any_of\":[{\"metric\":\"surface\",\"op\":\"in\",\"value\":[\"WET_GRAVEL\"]},"
        "{\"metric\":\"inverter_c\",\"op\":\">=\",\"value\":85.0}]},"
        "\"then\":{\"torque_split_front\":0.50,\"regen_pct\":0.35,\"max_speed_kph\":45.0,"
        "\"damper_mode\":\"OFFROAD_STABLE\",\"headlights_on\":false,\"mirrors_folded\":false}}");

    int rc = apex_deploy_rule_json(&eng, &s, &dep);
    CHECK(rc == 0);
    CHECK(dep.accepted == 0);
    CHECK(strcmp(dep.violation_code, "VIOLATION_HEADLIGHTS_OFF_IN_MOTION") == 0);
    CHECK(eng.rule_count == 0);

    /* Step 2: Self-corrected rule keeps headlights_on=true and sheds HVAC */
    memset(&dep, 0, sizeof(dep));
    snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"rule_gravel_thermal\",\"priority\":80,"
        "\"when\":{\"any_of\":[{\"metric\":\"surface\",\"op\":\"in\",\"value\":[\"WET_GRAVEL\"]},"
        "{\"metric\":\"inverter_c\",\"op\":\">=\",\"value\":85.0}]},"
        "\"then\":{\"torque_split_front\":0.50,\"regen_pct\":0.35,\"max_speed_kph\":45.0,"
        "\"damper_mode\":\"OFFROAD_STABLE\",\"hvac_power_cap_kw\":1.2,\"headlights_on\":true,\"mirrors_folded\":false}}");

    rc = apex_deploy_rule_json(&eng, &s, &dep);
    CHECK(rc == 1);
    CHECK(dep.accepted == 1);
    CHECK(dep.rule_slot == 0);
    CHECK(eng.rule_count == 1);

    /* Trigger rule at 100 Hz tick when inverter >= 85C */
    s.inverter_c = 86.0f;
    apex_eval_100hz_tick(&eng, &s);
    CHECK((eng.last_fired_mask & 1u) != 0u);
    CHECK(fabsf(s.max_speed_kph - 45.0f) < 0.001f);
    CHECK(fabsf(s.hvac_kw - 1.2f) < 0.001f);
    CHECK(s.headlights_on == 1);
}

static void test_negative_invariants(void) {
    apex_rule_engine_t eng;
    apex_rule_engine_init(&eng);
    apex_vehicle_state_t s = make_cruise_state();
    apex_rule_deploy_t dep;

    /* INV-MIRROR-01 */
    memset(&dep, 0, sizeof(dep));
    snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"r_mirror\",\"when\":{\"any_of\":[]},\"then\":{\"max_speed_kph\":60.0,\"mirrors_folded\":true,\"headlights_on\":true}}");
    CHECK(apex_deploy_rule_json(&eng, &s, &dep) == 0);
    CHECK(strcmp(dep.violation_code, "VIOLATION_MIRRORS_FOLDED_AT_SPEED") == 0);

    /* INV-VEL-01 */
    memset(&dep, 0, sizeof(dep));
    snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"r_vel\",\"when\":{\"any_of\":[]},\"then\":{\"max_speed_kph\":220.0,\"headlights_on\":true}}");
    CHECK(apex_deploy_rule_json(&eng, &s, &dep) == 0);
    CHECK(strcmp(dep.violation_code, "VIOLATION_SPEED_OUT_OF_BOUNDS") == 0);

    /* INV-TORQUE-01 */
    memset(&dep, 0, sizeof(dep));
    snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"r_trq\",\"when\":{\"any_of\":[]},\"then\":{\"torque_split_front\":0.05,\"headlights_on\":true}}");
    CHECK(apex_deploy_rule_json(&eng, &s, &dep) == 0);
    CHECK(strcmp(dep.violation_code, "VIOLATION_TORQUE_SPLIT_RANGE") == 0);

    /* NaN rejection */
    memset(&dep, 0, sizeof(dep));
    snprintf(dep.json_payload, sizeof(dep.json_payload),
        "{\"rule_id\":\"r_nan\",\"when\":{\"any_of\":[]},\"then\":{\"max_speed_kph\": NaN,\"headlights_on\":true}}");
    CHECK(apex_deploy_rule_json(&eng, &s, &dep) == 0);
    CHECK(strcmp(dep.violation_code, "VIOLATION_SCHEMA_INVALID") == 0);
}

int main(void) {
    test_chassis_dynamics();
    test_thermal_envelope();
    test_inv_light_01_rejection_and_self_correction();
    test_negative_invariants();
    printf("All QNX Apex-SDV unit tests passed.\n");
    return 0;
}
