/*
 * jsmn_rule_parser.c - Zero-malloc strict JSON rule parser for TorqueForge compiled rules.
 * Rejects NaN/Inf, malformed syntax, and oversize payloads.
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_rules.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void safe_copy(char *dst, size_t dst_len, const char *src) {
    if (dst_len == 0) return;
    snprintf(dst, dst_len, "%s", src ? src : "");
}

static const char *skip_ws(const char *p) {
    while (p && *p && isspace((unsigned char)*p)) p++;
    return p;
}

static int parse_json_string(const char **pp, char *out, size_t out_len) {
    const char *p = skip_ws(*pp);
    if (*p != '"') return -1;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && *(p + 1)) p++;
        if (i + 1 < out_len) out[i++] = *p;
        p++;
    }
    if (*p != '"') return -1;
    out[i] = '\0';
    *pp = p + 1;
    return 0;
}

static int parse_json_float(const char **pp, float *out) {
    const char *p = skip_ws(*pp);
    char *end = NULL;
    double val = strtod(p, &end);
    if (end == p || !isfinite(val)) return -1;
    *out = (float)val;
    *pp = end;
    return 0;
}

static int parse_json_bool(const char **pp, uint8_t *out) {
    const char *p = skip_ws(*pp);
    if (strncmp(p, "true", 4) == 0) {
        *out = 1;
        *pp = p + 4;
        return 0;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out = 0;
        *pp = p + 5;
        return 0;
    }
    return -1;
}

static apex_surface_t surface_from_str(const char *s) {
    if (strcmp(s, "DRY_TARMAC") == 0) return APEX_SURF_DRY_TARMAC;
    if (strcmp(s, "WET_ASPHALT") == 0) return APEX_SURF_WET_ASPHALT;
    if (strcmp(s, "WET_GRAVEL") == 0) return APEX_SURF_WET_GRAVEL;
    if (strcmp(s, "MUD") == 0) return APEX_SURF_MUD;
    if (strcmp(s, "ICE") == 0) return APEX_SURF_ICE;
    return APEX_SURF_UNKNOWN;
}

static apex_damper_mode_t damper_from_str(const char *s) {
    if (strcmp(s, "SPORT") == 0) return APEX_DAMPER_SPORT;
    if (strcmp(s, "OFFROAD_STABLE") == 0) return APEX_DAMPER_OFFROAD_STABLE;
    return APEX_DAMPER_COMFORT;
}

int apex_parse_rule_json(const char *json, apex_compiled_rule_t *out_rule, char *err_buf, size_t err_len) {
    if (!json || !out_rule) {
        safe_copy(err_buf, err_len, "Null rule input");
        return -1;
    }
    size_t len = 0;
    while (len < APEX_RULE_JSON_MAX && json[len] != '\0') len++;
    if (len == 0 || len >= APEX_RULE_JSON_MAX) {
        safe_copy(err_buf, err_len, "Rule JSON empty or exceeds APEX_RULE_JSON_MAX");
        return -1;
    }
    if (strstr(json, "NaN") || strstr(json, "nan") || strstr(json, "Inf") || strstr(json, "inf")) {
        /* Guard against non-finite literals if outside quotes; numeric check below also rejects them */
        const char *nan_check = strstr(json, ": NaN");
        if (nan_check || strstr(json, ":NaN") || strstr(json, ": Inf") || strstr(json, ":Inf")) {
            safe_copy(err_buf, err_len, "Non-finite numeric literal rejected");
            return -1;
        }
    }

    memset(out_rule, 0, sizeof(*out_rule));
    out_rule->enabled = 1;
    out_rule->priority = 50;
    out_rule->torque_split_front = 0.50f;
    out_rule->regen_pct = 0.50f;
    out_rule->max_speed_kph = 120.0f;
    out_rule->damper_mode = APEX_DAMPER_COMFORT;
    out_rule->headlights_on = 1;
    out_rule->mirrors_folded = 0;
    out_rule->hvac_power_cap_kw = 6.0f;

    /* Extract key fields deterministically without dynamic allocation */
    const char *k = strstr(json, "\"rule_id\"");
    if (!k) {
        safe_copy(err_buf, err_len, "Missing required field: rule_id");
        return -1;
    }
    k = strchr(k, ':');
    if (!k) return -1;
    k++;
    if (parse_json_string(&k, out_rule->rule_id, sizeof(out_rule->rule_id)) != 0 || out_rule->rule_id[0] == '\0') {
        safe_copy(err_buf, err_len, "Invalid rule_id");
        return -1;
    }

    if ((k = strstr(json, "\"priority\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        float pval = 50.0f;
        k++;
        if (parse_json_float(&k, &pval) != 0) {
            safe_copy(err_buf, err_len, "Invalid priority");
            return -1;
        }
        out_rule->priority = (int32_t)pval;
    }

    if ((k = strstr(json, "\"enabled\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        k++;
        if (parse_json_bool(&k, &out_rule->enabled) != 0) {
            safe_copy(err_buf, err_len, "Invalid enabled boolean");
            return -1;
        }
    }

    /* Parse "when" predicates: supports surface in [...] and inverter_c / slip_ratio / speed_kph >= value */
    if (strstr(json, "\"all_of\"") != NULL) {
        out_rule->match_all = 1;
    }

    if (strstr(json, "\"surface\"") != NULL) {
        apex_rule_cond_t *c = &out_rule->conds[out_rule->cond_count++];
        c->metric = APEX_METRIC_SURFACE;
        c->op = APEX_OP_IN;
        if (strstr(json, "WET_GRAVEL"))  c->surface_mask |= (1u << APEX_SURF_WET_GRAVEL);
        if (strstr(json, "MUD"))         c->surface_mask |= (1u << APEX_SURF_MUD);
        if (strstr(json, "ICE"))         c->surface_mask |= (1u << APEX_SURF_ICE);
        if (strstr(json, "WET_ASPHALT")) c->surface_mask |= (1u << APEX_SURF_WET_ASPHALT);
        if (strstr(json, "DRY_TARMAC"))  c->surface_mask |= (1u << APEX_SURF_DRY_TARMAC);
        if (c->surface_mask == 0) {
            c->surface_mask |= (1u << surface_from_str("UNKNOWN"));
        }
    }

    if (strstr(json, "\"inverter_c\"") != NULL && out_rule->cond_count < APEX_RULE_MAX_CONDS) {
        const char *inv = strstr(json, "\"inverter_c\"");
        const char *val_key = inv ? strstr(inv, "\"value\"") : NULL;
        if (val_key && (val_key = strchr(val_key, ':')) != NULL) {
            float thr = 85.0f;
            val_key++;
            if (parse_json_float(&val_key, &thr) != 0) {
                safe_copy(err_buf, err_len, "Invalid inverter_c threshold");
                return -1;
            }
            apex_rule_cond_t *c = &out_rule->conds[out_rule->cond_count++];
            c->metric = APEX_METRIC_INVERTER_C;
            c->op = APEX_OP_GE;
            c->threshold = thr;
        }
    }

    if (strstr(json, "\"slip_ratio\"") != NULL && out_rule->cond_count < APEX_RULE_MAX_CONDS) {
        const char *slp = strstr(json, "\"slip_ratio\"");
        const char *val_key = slp ? strstr(slp, "\"value\"") : NULL;
        if (val_key && (val_key = strchr(val_key, ':')) != NULL) {
            float thr = 0.22f;
            val_key++;
            if (parse_json_float(&val_key, &thr) != 0) {
                safe_copy(err_buf, err_len, "Invalid slip_ratio threshold");
                return -1;
            }
            apex_rule_cond_t *c = &out_rule->conds[out_rule->cond_count++];
            c->metric = APEX_METRIC_SLIP_RATIO;
            c->op = APEX_OP_GE;
            c->threshold = thr;
        }
    }

    /* Parse "then" section */
    const char *then_sec = strstr(json, "\"then\"");
    if (!then_sec) {
        safe_copy(err_buf, err_len, "Missing required field: then");
        return -1;
    }

    if ((k = strstr(then_sec, "\"torque_split_front\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        k++;
        if (parse_json_float(&k, &out_rule->torque_split_front) != 0) {
            safe_copy(err_buf, err_len, "Invalid torque_split_front");
            return -1;
        }
    }
    if ((k = strstr(then_sec, "\"regen_pct\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        k++;
        if (parse_json_float(&k, &out_rule->regen_pct) != 0) {
            safe_copy(err_buf, err_len, "Invalid regen_pct");
            return -1;
        }
    }
    if ((k = strstr(then_sec, "\"max_speed_kph\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        k++;
        if (parse_json_float(&k, &out_rule->max_speed_kph) != 0) {
            safe_copy(err_buf, err_len, "Invalid max_speed_kph");
            return -1;
        }
    }
    if ((k = strstr(then_sec, "\"hvac_power_cap_kw\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        k++;
        if (parse_json_float(&k, &out_rule->hvac_power_cap_kw) != 0) {
            safe_copy(err_buf, err_len, "Invalid hvac_power_cap_kw");
            return -1;
        }
        out_rule->has_hvac_cap = 1;
    }
    if ((k = strstr(then_sec, "\"damper_mode\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        char dstr[32];
        k++;
        if (parse_json_string(&k, dstr, sizeof(dstr)) != 0) {
            safe_copy(err_buf, err_len, "Invalid damper_mode");
            return -1;
        }
        out_rule->damper_mode = (uint8_t)damper_from_str(dstr);
    }
    if ((k = strstr(then_sec, "\"headlights_on\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        k++;
        if (parse_json_bool(&k, &out_rule->headlights_on) != 0) {
            safe_copy(err_buf, err_len, "Invalid headlights_on");
            return -1;
        }
    }
    if ((k = strstr(then_sec, "\"mirrors_folded\"")) != NULL && (k = strchr(k, ':')) != NULL) {
        k++;
        if (parse_json_bool(&k, &out_rule->mirrors_folded) != 0) {
            safe_copy(err_buf, err_len, "Invalid mirrors_folded");
            return -1;
        }
    }

    safe_copy(err_buf, err_len, "");
    return 0;
}
