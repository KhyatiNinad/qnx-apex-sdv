/*
 * apex_vehicle.h - Shared /dev/vehicle/ contracts & devctl() commands for QNX Apex-SDV.
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef APEX_VEHICLE_H
#define APEX_VEHICLE_H

#include <stdint.h>

#ifdef __QNXNTO__
#include <devctl.h>
#include <sys/iofunc.h>
#define DCMD_VEH_SET_CHASSIS   __DIOT(_DCMD_MISC, 21, apex_chassis_cmd_t)
#define DCMD_VEH_SET_LIMP      __DIOT(_DCMD_MISC, 22, apex_limp_cmd_t)
#define DCMD_VEH_RESPAWN_PUMP  __DION(_DCMD_MISC, 23)
#define DCMD_VEH_DEPLOY_RULE   __DIOTF(_DCMD_MISC, 24, apex_rule_deploy_t)
#define DCMD_VEH_UPDATE_STATE  __DIOT(_DCMD_MISC, 25, apex_vehicle_state_t)
#else
#define DCMD_VEH_SET_CHASSIS   0x4001u
#define DCMD_VEH_SET_LIMP      0x4002u
#define DCMD_VEH_RESPAWN_PUMP  0x4003u
#define DCMD_VEH_DEPLOY_RULE   0x4004u
#define DCMD_VEH_UPDATE_STATE  0x4005u
#endif

#define APEX_MAX_RULES      16
#define APEX_RULE_JSON_MAX  2048

typedef enum {
    APEX_SURF_DRY_TARMAC  = 0,
    APEX_SURF_WET_ASPHALT = 1,
    APEX_SURF_WET_GRAVEL  = 2,
    APEX_SURF_MUD         = 3,
    APEX_SURF_ICE         = 4,
    APEX_SURF_UNKNOWN     = 5
} apex_surface_t;

typedef enum {
    APEX_GEAR_PARK    = 0,
    APEX_GEAR_DRIVE   = 1,
    APEX_GEAR_REVERSE = 2
} apex_gear_t;

typedef enum {
    APEX_DAMPER_COMFORT        = 0,
    APEX_DAMPER_SPORT          = 1,
    APEX_DAMPER_OFFROAD_STABLE = 2
} apex_damper_mode_t;

typedef struct {
    uint64_t tick_100hz;
    float    speed_kph;
    uint8_t  gear;               /* apex_gear_t */
    uint8_t  surface;            /* apex_surface_t */
    uint8_t  pump_alive;         /* 0 or 1 */
    uint8_t  limp_active;        /* 0 or 1 */
    float    ambient_lux;
    float    slip_ratio;
    float    yaw_rate_dps;
    float    inverter_c;
    float    coolant_c;
    float    hvac_kw;
    float    torque_split_front; /* 0.15 .. 0.85 */
    float    regen_pct;          /* 0.0 .. 1.0 */
    float    max_speed_kph;      /* 0.0 .. 180.0 */
    float    max_torque_scale;   /* 0.20 .. 1.00 */
    float    hvac_power_cap_kw;  /* 0.0 .. 6.0 */
    uint8_t  damper_mode;        /* apex_damper_mode_t */
    uint8_t  headlights_on;      /* 0 or 1 */
    uint8_t  mirrors_folded;     /* 0 or 1 */
    uint8_t  reserved;
} apex_vehicle_state_t;

typedef struct {
    float    torque_split_front; /* 0.0 (all rear) .. 1.0 (all front) */
    float    regen_pct;          /* 0.0 .. 1.0 */
    float    max_speed_kph;      /* >= 0.0 */
    uint8_t  damper_mode;        /* apex_damper_mode_t */
    uint8_t  headlights_on;      /* 0 or 1 */
    uint8_t  mirrors_folded;     /* 0 or 1 */
    uint8_t  reserved;
} apex_chassis_cmd_t;

typedef struct {
    float    max_torque_scale;   /* 0.20 .. 1.00 */
    float    hvac_power_cap_kw;  /* 0.0 .. 6.0 */
    uint8_t  limp_active;        /* 0 or 1 */
    uint8_t  reserved[3];
} apex_limp_cmd_t;

typedef struct {
    char     json_payload[APEX_RULE_JSON_MAX];
    int32_t  accepted;           /* 1 = verified & deployed, 0 = rejected */
    int32_t  rule_slot;          /* Active slot index if accepted, else -1 */
    char     violation_code[64]; /* Empty if accepted; INV-* ID if rejected */
    char     reason[192];        /* Actionable feedback for TorqueForge self-correction */
} apex_rule_deploy_t;

#endif /* APEX_VEHICLE_H */
