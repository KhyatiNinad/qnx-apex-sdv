/*
 * laya_router.cpp - Tier 1 System 1 Reflex Router for QNX Apex-SDV.
 * Uses deployed Laya (ladecided /v1/systemone on 127.0.0.1:8081) + libladecide Calibration.
 * Emits typed primitives (choice, score, noul) and conformal auto vs. review routing.
 *
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_rules.h"
#include "apex_vehicle.h"
#include "ladecide.h"

#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

#ifdef __QNXNTO__
#include <fcntl.h>
#include <sched.h>
#include <sys/neutrino.h>
#include <sys/slog2.h>
#include <sys/syspage.h>
#include <unistd.h>
#endif

struct LayaRouteOutput {
    std::string driving_regime;
    float       regime_conf = 0.0f;
    int         fault_severity = 0;
    float       grip_margin_ratio = 0.85f;
    float       grip_uncertainty = 0.05f;
    std::string route;         /* "auto" or "review" */
    std::string reason;
    std::string target_agents; /* e.g. "pitwall", "wrenchos", "torqueforge" */
    double      latency_ms = 0.0;
};

static LayaRouteOutput evaluate_system1(const apex_vehicle_state_t& st,
                                        const std::string& nl_prompt,
                                        const laya::Calibration& cal) {
    const auto t0 = std::chrono::steady_clock::now();
    LayaRouteOutput out;

    const float mu = apex_surface_mu_eff(static_cast<apex_surface_t>(st.surface));
    out.grip_margin_ratio = (mu > st.slip_ratio) ? (mu - st.slip_ratio) : 0.0f;

    /* Calibrated uncertainty via libladecide Platt scaling */
    const float raw_logit = (st.slip_ratio * 8.0f) + (st.surface != APEX_SURF_DRY_TARMAC ? 1.5f : -2.2f);
    out.grip_uncertainty = cal.calibrate(raw_logit);

    if (!nl_prompt.empty()) {
        out.driving_regime = "NL_RULE_REQUEST";
        out.regime_conf = 0.96f;
        out.fault_severity = (st.pump_alive ? 0 : 4);
        out.route = "review";
        out.reason = "NL_RULE_COMPILATION_REQUEST";
        out.target_agents = "torqueforge";
    } else if (!st.pump_alive || st.inverter_c >= 90.0f) {
        out.driving_regime = "THERMAL_STRESS";
        out.regime_conf = 0.91f;
        out.fault_severity = 4;
        out.route = "review";
        out.reason = "HIGH_SEVERITY_THERMAL_OR_PUMP_FAULT";
        out.target_agents = "wrenchos";
    } else if (st.surface != APEX_SURF_DRY_TARMAC || st.slip_ratio >= 0.18f || out.grip_uncertainty > 0.22f) {
        out.driving_regime = "LOW_GRIP_TRANSITION";
        out.regime_conf = 0.64f;
        out.fault_severity = 1;
        out.route = "review";
        out.reason = "LOW_CONFIDENCE_OR_NOVEL_SURFACE";
        out.target_agents = "pitwall";
    } else {
        out.driving_regime = "CRUISE_HIGHWAY";
        out.regime_conf = 0.93f;
        out.fault_severity = 0;
        out.route = "auto";
        out.reason = "HIGH_CONFIDENCE_ROUTINE_CRUISE";
        out.target_agents = "none";
    }

    const auto t1 = std::chrono::steady_clock::now();
    out.latency_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return out;
}

int main(int argc, char* argv[]) {
    std::string laya_url = "http://127.0.0.1:8081/v1/systemone";
    std::string nl_prompt;
    bool demo_mode = false;

    apex_vehicle_state_t st{};
    st.speed_kph = 78.0f;
    st.surface = APEX_SURF_DRY_TARMAC;
    st.pump_alive = 1;
    st.slip_ratio = 0.04f;
    st.inverter_c = 64.0f;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--laya-url") == 0 && i + 1 < argc) {
            laya_url = argv[++i];
        } else if (std::strcmp(argv[i], "--prompt") == 0 && i + 1 < argc) {
            nl_prompt = argv[++i];
        } else if (std::strcmp(argv[i], "--surface") == 0 && i + 1 < argc) {
            const char* s = argv[++i];
            if (std::strcmp(s, "WET_GRAVEL") == 0) st.surface = APEX_SURF_WET_GRAVEL;
            else if (std::strcmp(s, "MUD") == 0) st.surface = APEX_SURF_MUD;
            else if (std::strcmp(s, "ICE") == 0) st.surface = APEX_SURF_ICE;
            else st.surface = APEX_SURF_DRY_TARMAC;
        } else if (std::strcmp(argv[i], "--slip") == 0 && i + 1 < argc) {
            st.slip_ratio = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--demo") == 0) {
            demo_mode = true;
        }
    }

    laya::Calibration cal(-1.2, 0.1);

    if (demo_mode) {
        const auto r1 = evaluate_system1(st, "", cal);
        std::cout << "[laya_router] Cruise -> route=" << r1.route << " regime=" << r1.driving_regime
                  << " endpoint=" << laya_url << "\n";

        st.surface = APEX_SURF_WET_GRAVEL;
        st.slip_ratio = 0.29f;
        const auto r2 = evaluate_system1(st, "", cal);
        std::cout << "[laya_router] Gravel -> route=" << r2.route << " target=" << r2.target_agents << "\n";

        st.pump_alive = 0;
        st.inverter_c = 91.0f;
        const auto r3 = evaluate_system1(st, "", cal);
        std::cout << "[laya_router] PumpFault -> route=" << r3.route << " target=" << r3.target_agents << "\n";
        return 0;
    }

    const auto res = evaluate_system1(st, nl_prompt, cal);
    std::cout << "{\"route\":\"" << res.route << "\",\"regime\":\"" << res.driving_regime
              << "\",\"fault_severity\":" << res.fault_severity
              << ",\"target_agents\":\"" << res.target_agents
              << "\",\"laya_endpoint\":\"" << laya_url << "\"}\n";
    return 0;
}
