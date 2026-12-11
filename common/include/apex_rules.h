/*
 * apex_rules.h - Deterministic 100 Hz rule engine, physics solvers, and invariant verifier.
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef APEX_RULES_H
#define APEX_RULES_H

#include "apex_vehicle.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_RULE_MAX_CONDS 4

typedef enum {
    APEX_METRIC_NONE       = 0,
    APEX_METRIC_SURFACE    = 1,
    APEX_METRIC_INVERTER_C = 2,
    APEX_METRIC_SLIP_RATIO = 3,
    APEX_METRIC_SPEED_KPH  = 4
} apex_metric_t;

typedef enum {
    APEX_OP_NONE = 0,
    APEX_OP_EQ   = 1,
    APEX_OP_GE   = 2,
    APEX_OP_LE   = 3,
    APEX_OP_IN   = 4
} apex_op_t;

typedef struct {
    apex_metric_t metric;
    apex_op_t     op;
    float         threshold;
    uint32_t      surface_mask; /* Bitmask of (1u << apex_surface_t) for OP_IN / OP_EQ */
} apex_rule_cond_t;

typedef struct {
    char             rule_id[64];
    uint8_t          enabled;
    uint8_t          match_all; /* 0 = any_of (OR), 1 = all_of (AND) */
    uint8_t          cond_count;
    uint8_t          reserved;
    int32_t          priority;
    apex_rule_cond_t conds[APEX_RULE_MAX_CONDS];

    /* Target actions */
    float            torque_split_front;
    float            regen_pct;
    float            max_speed_kph;
    float            hvac_power_cap_kw;
    uint8_t          damper_mode;
    uint8_t          headlights_on;
    uint8_t          mirrors_folded;
    uint8_t          has_hvac_cap;
} apex_compiled_rule_t;

typedef struct {
    float   mu_eff;
    float   torque_split_front;
    float   regen_pct;
    float   max_speed_kph;
    uint8_t damper_mode;
} apex_chassis_solution_t;

typedef struct {
    float   delta_t_crit_c;
    float   time_to_derate_s;
    float   safe_limp_torque_scale;
    float   est_range_km;
    uint8_t can_reach_bay;
} apex_thermal_solution_t;

typedef struct {
    apex_compiled_rule_t rules[APEX_MAX_RULES];
    int32_t              rule_count;
    uint32_t             last_fired_mask;
} apex_rule_engine_t;

void apex_rule_engine_init(apex_rule_engine_t *eng);

float apex_surface_mu_eff(apex_surface_t surface);
const char *apex_surface_name(apex_surface_t surface);

apex_chassis_solution_t apex_solve_chassis_dynamics(
    apex_surface_t surface,
    float slip_ratio,
    float yaw_rate_dps,
    float speed_kph
);

apex_thermal_solution_t apex_solve_thermal_envelope(
    float inverter_c,
    float coolant_c,
    uint8_t pump_alive,
    float speed_kph,
    float dist_to_bay_km
);

/* Parse JSON rule payload into apex_compiled_rule_t without heap allocation. Returns 0 on success. */
int apex_parse_rule_json(const char *json, apex_compiled_rule_t *out_rule, char *err_buf, size_t err_len);

/* Deterministic invariant verifier (INV-LIGHT-01, INV-MIRROR-01, INV-VEL-01, INV-TORQUE-01). */
int apex_verify_rule_candidate(
    const apex_compiled_rule_t *rule,
    const apex_vehicle_state_t *current_state,
    char *violation_code,
    size_t code_len,
    char *reason,
    size_t reason_len
);

/* Parse, verify, and hot-deploy into engine. Mirrors DCMD_VEH_DEPLOY_RULE contract. */
int apex_deploy_rule_json(
    apex_rule_engine_t *eng,
    const apex_vehicle_state_t *current_state,
    apex_rule_deploy_t *deploy_io
);

/* Zero-AI 100 Hz tick evaluation: runs matching rules by priority, then hard safety clamp. */
void apex_eval_100hz_tick(
    apex_rule_engine_t *eng,
    apex_vehicle_state_t *state
);

#ifdef __cplusplus
}
#endif

#endif /* APEX_RULES_H */
