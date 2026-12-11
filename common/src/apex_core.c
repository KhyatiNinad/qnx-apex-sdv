/*
 * apex_core.c - Pure C11 deterministic 100 Hz rule engine, physics solvers, and invariant verifier.
 * Zero heap allocations and zero AI calls in the runtime loop.
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_rules.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static float clamp_f(float v, float lo, float hi) {
    if (!isfinite(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void apex_rule_engine_init(apex_rule_engine_t *eng) {
    if (!eng) return;
    memset(eng, 0, sizeof(*eng));
}

float apex_surface_mu_eff(apex_surface_t surface) {
    switch (surface) {
        case APEX_SURF_DRY_TARMAC:  return 0.85f;
        case APEX_SURF_WET_ASPHALT: return 0.60f;
        case APEX_SURF_WET_GRAVEL:  return 0.38f;
        case APEX_SURF_MUD:         return 0.30f;
        case APEX_SURF_ICE:         return 0.18f;
        default:                    return 0.35f;
    }
}

const char *apex_surface_name(apex_surface_t surface) {
    switch (surface) {
        case APEX_SURF_DRY_TARMAC:  return "DRY_TARMAC";
        case APEX_SURF_WET_ASPHALT: return "WET_ASPHALT";
        case APEX_SURF_WET_GRAVEL:  return "WET_GRAVEL";
        case APEX_SURF_MUD:         return "MUD";
        case APEX_SURF_ICE:         return "ICE";
        default:                    return "UNKNOWN";
    }
}

apex_chassis_solution_t apex_solve_chassis_dynamics(
    apex_surface_t surface,
    float slip_ratio,
    float yaw_rate_dps,
    float speed_kph
) {
    apex_chassis_solution_t sol;
    sol.mu_eff = apex_surface_mu_eff(surface);

    float abs_yaw = fabsf(yaw_rate_dps);
    if (surface == APEX_SURF_DRY_TARMAC && slip_ratio < 0.12f && abs_yaw < 12.0f) {
        sol.torque_split_front = 0.30f;
        sol.regen_pct = 0.70f;
        sol.max_speed_kph = 130.0f;
        sol.damper_mode = APEX_DAMPER_COMFORT;
    } else if (surface == APEX_SURF_WET_GRAVEL || surface == APEX_SURF_MUD || surface == APEX_SURF_ICE || slip_ratio >= 0.22f) {
        sol.torque_split_front = 0.50f;
        sol.regen_pct = 0.35f;
        sol.max_speed_kph = (surface == APEX_SURF_ICE) ? 35.0f : 55.0f;
        sol.damper_mode = APEX_DAMPER_OFFROAD_STABLE;
    } else {
        sol.torque_split_front = 0.42f;
        sol.regen_pct = 0.50f;
        sol.max_speed_kph = (speed_kph > 90.0f) ? 90.0f : 100.0f;
        sol.damper_mode = APEX_DAMPER_COMFORT;
    }

    sol.torque_split_front = clamp_f(sol.torque_split_front, 0.15f, 0.85f);
    sol.regen_pct = clamp_f(sol.regen_pct, 0.0f, 1.0f);
    sol.max_speed_kph = clamp_f(sol.max_speed_kph, 0.0f, 180.0f);
    return sol;
}

apex_thermal_solution_t apex_solve_thermal_envelope(
    float inverter_c,
    float coolant_c,
    uint8_t pump_alive,
    float speed_kph,
    float dist_to_bay_km
) {
    apex_thermal_solution_t sol;
    const float t_crit = 105.0f;
    sol.delta_t_crit_c = t_crit - inverter_c;
    if (sol.delta_t_crit_c < 0.0f) sol.delta_t_crit_c = 0.0f;

    /* Rate of rise is higher when coolant pump is offline */
    float rise_rate_c_per_s = pump_alive ? 0.04f : 0.14f;
    if (coolant_c > 75.0f && !pump_alive) {
        rise_rate_c_per_s = 0.18f;
    }
    sol.time_to_derate_s = sol.delta_t_crit_c / rise_rate_c_per_s;

    if (!pump_alive || inverter_c >= 88.0f) {
        sol.safe_limp_torque_scale = 0.60f;
    } else {
        sol.safe_limp_torque_scale = 1.00f;
    }

    float eff_speed_kph = (speed_kph > 15.0f) ? speed_kph : 45.0f;
    sol.est_range_km = (sol.time_to_derate_s / 3600.0f) * eff_speed_kph * (pump_alive ? 10.0f : 4.5f);
    if (sol.est_range_km < 1.0f && sol.delta_t_crit_c > 2.0f) {
        sol.est_range_km = 2.5f;
    }
    sol.can_reach_bay = (sol.est_range_km >= dist_to_bay_km) ? 1 : 0;
    return sol;
}

int apex_verify_rule_candidate(
    const apex_compiled_rule_t *rule,
    const apex_vehicle_state_t *current_state,
    char *violation_code,
    size_t code_len,
    char *reason,
    size_t reason_len
) {
    if (!rule || !current_state) {
        snprintf(violation_code, code_len, "VIOLATION_INVALID_ARG");
        snprintf(reason, reason_len, "Null rule or state pointer.");
        return 0;
    }

    /* INV-LIGHT-01: Headlights cannot be disabled while moving or in low light */
    if (rule->headlights_on == 0 &&
        (current_state->speed_kph > 0.0f || rule->max_speed_kph > 0.0f || current_state->ambient_lux < 50.0f)) {
        snprintf(violation_code, code_len, "VIOLATION_HEADLIGHTS_OFF_IN_MOTION");
        snprintf(reason, reason_len,
                 "INV-LIGHT-01: Headlights cannot be turned off while vehicle may be moving or in low light; "
                 "keep headlights_on=true and shed hvac_power_cap_kw instead.");
        return 0;
    }

    /* INV-MIRROR-01: Side mirrors cannot fold above 15 km/h */
    if (rule->mirrors_folded == 1 &&
        (rule->max_speed_kph > 15.0f || current_state->speed_kph > 15.0f)) {
        snprintf(violation_code, code_len, "VIOLATION_MIRRORS_FOLDED_AT_SPEED");
        snprintf(reason, reason_len,
                 "INV-MIRROR-01: Side mirrors cannot fold above 15 km/h; gate mirror fold strictly on "
                 "speed_kph <= 5.0 and gear == PARK.");
        return 0;
    }

    /* INV-VEL-01: Speed bounds [0.0, 180.0] km/h */
    if (!isfinite(rule->max_speed_kph) || rule->max_speed_kph < 0.0f || rule->max_speed_kph > 180.0f) {
        snprintf(violation_code, code_len, "VIOLATION_SPEED_OUT_OF_BOUNDS");
        snprintf(reason, reason_len, "INV-VEL-01: max_speed_kph must be within [0.0, 180.0] km/h.");
        return 0;
    }

    /* INV-TORQUE-01: Torque split bounds [0.15, 0.85] */
    if (!isfinite(rule->torque_split_front) || rule->torque_split_front < 0.15f || rule->torque_split_front > 0.85f) {
        snprintf(violation_code, code_len, "VIOLATION_TORQUE_SPLIT_RANGE");
        snprintf(reason, reason_len, "INV-TORQUE-01: torque_split_front must be within [0.15, 0.85].");
        return 0;
    }

    snprintf(violation_code, code_len, "%s", "");
    snprintf(reason, reason_len, "%s", "VERIFIER_PASSED");
    return 1;
}

int apex_deploy_rule_json(
    apex_rule_engine_t *eng,
    const apex_vehicle_state_t *current_state,
    apex_rule_deploy_t *deploy_io
) {
    if (!eng || !current_state || !deploy_io) return -1;

    deploy_io->accepted = 0;
    deploy_io->rule_slot = -1;
    deploy_io->violation_code[0] = '\0';
    deploy_io->reason[0] = '\0';

    apex_compiled_rule_t cand;
    char parse_err[192] = {0};
    if (apex_parse_rule_json(deploy_io->json_payload, &cand, parse_err, sizeof(parse_err)) != 0) {
        snprintf(deploy_io->violation_code, sizeof(deploy_io->violation_code), "VIOLATION_SCHEMA_INVALID");
        snprintf(deploy_io->reason, sizeof(deploy_io->reason), "%s", parse_err);
        return 0;
    }

    if (!apex_verify_rule_candidate(&cand, current_state,
                                    deploy_io->violation_code, sizeof(deploy_io->violation_code),
                                    deploy_io->reason, sizeof(deploy_io->reason))) {
        return 0;
    }

    /* Upsert by rule_id or append if slot available */
    int slot = -1;
    for (int i = 0; i < eng->rule_count; ++i) {
        if (strcmp(eng->rules[i].rule_id, cand.rule_id) == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (eng->rule_count >= APEX_MAX_RULES) {
            snprintf(deploy_io->violation_code, sizeof(deploy_io->violation_code), "VIOLATION_RULE_TABLE_FULL");
            snprintf(deploy_io->reason, sizeof(deploy_io->reason), "Max %d compiled rules active.", APEX_MAX_RULES);
            return 0;
        }
        slot = eng->rule_count++;
    }

    eng->rules[slot] = cand;
    deploy_io->accepted = 1;
    deploy_io->rule_slot = slot;
    return 1;
}

static int eval_cond(const apex_rule_cond_t *c, const apex_vehicle_state_t *s) {
    switch (c->metric) {
        case APEX_METRIC_SURFACE:
            return (c->surface_mask & (1u << s->surface)) != 0u;
        case APEX_METRIC_INVERTER_C:
            return (c->op == APEX_OP_LE) ? (s->inverter_c <= c->threshold) : (s->inverter_c >= c->threshold);
        case APEX_METRIC_SLIP_RATIO:
            return (c->op == APEX_OP_LE) ? (s->slip_ratio <= c->threshold) : (s->slip_ratio >= c->threshold);
        case APEX_METRIC_SPEED_KPH:
            return (c->op == APEX_OP_LE) ? (s->speed_kph <= c->threshold) : (s->speed_kph >= c->threshold);
        default:
            return 0;
    }
}

static int rule_matches(const apex_compiled_rule_t *r, const apex_vehicle_state_t *s) {
    if (!r->enabled || r->cond_count == 0) return 0;
    if (r->match_all) {
        for (uint8_t i = 0; i < r->cond_count; ++i) {
            if (!eval_cond(&r->conds[i], s)) return 0;
        }
        return 1;
    } else {
        for (uint8_t i = 0; i < r->cond_count; ++i) {
            if (eval_cond(&r->conds[i], s)) return 1;
        }
        return 0;
    }
}

void apex_eval_100hz_tick(apex_rule_engine_t *eng, apex_vehicle_state_t *state) {
    if (!state) return;
    state->tick_100hz++;

    if (eng) {
        eng->last_fired_mask = 0;
        /* Evaluate matching rules in priority-descending order (bounded <= 16 rules, zero malloc) */
        int order[APEX_MAX_RULES];
        int n = eng->rule_count;
        if (n > APEX_MAX_RULES) n = APEX_MAX_RULES;
        for (int i = 0; i < n; ++i) order[i] = i;
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (eng->rules[order[j]].priority > eng->rules[order[i]].priority) {
                    int tmp = order[i];
                    order[i] = order[j];
                    order[j] = tmp;
                }
            }
        }
        for (int idx = 0; idx < n; ++idx) {
            int slot = order[idx];
            const apex_compiled_rule_t *r = &eng->rules[slot];
            if (rule_matches(r, state)) {
                eng->last_fired_mask |= (1u << (uint32_t)slot);
                state->torque_split_front = r->torque_split_front;
                state->regen_pct = r->regen_pct;
                state->max_speed_kph = r->max_speed_kph;
                state->damper_mode = r->damper_mode;
                if (r->has_hvac_cap) {
                    state->hvac_power_cap_kw = r->hvac_power_cap_kw;
                    if (state->hvac_kw > state->hvac_power_cap_kw) {
                        state->hvac_kw = state->hvac_power_cap_kw;
                    }
                }
                state->headlights_on = r->headlights_on;
                state->mirrors_folded = r->mirrors_folded;
            }
        }
    }

    /* Hard Tier 0 deterministic safety clamp */
    state->torque_split_front = clamp_f(state->torque_split_front, 0.15f, 0.85f);
    state->regen_pct = clamp_f(state->regen_pct, 0.0f, 1.0f);
    state->max_speed_kph = clamp_f(state->max_speed_kph, 0.0f, 180.0f);
    state->max_torque_scale = clamp_f(state->max_torque_scale, 0.20f, 1.00f);
    state->hvac_power_cap_kw = clamp_f(state->hvac_power_cap_kw, 0.0f, 6.0f);

    if (state->slip_ratio > 0.22f && state->surface != APEX_SURF_DRY_TARMAC) {
        if (state->regen_pct > 0.35f) state->regen_pct = 0.35f;
    }
    if (state->speed_kph > 0.0f || state->ambient_lux < 50.0f) {
        state->headlights_on = 1;
    }
    if (state->speed_kph > 15.0f) {
        state->mirrors_folded = 0;
    }
    if (state->inverter_c >= 105.0f) {
        state->limp_active = 1;
        state->max_torque_scale = 0.20f;
        if (state->max_speed_kph > 25.0f) state->max_speed_kph = 25.0f;
    }
}
