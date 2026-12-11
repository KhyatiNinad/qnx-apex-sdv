/*
 * apex_agents.cpp - Tier 2B ReAct Orchestrator + 3 Sub-Agents (PitWall, WrenchOS, TorqueForge).
 * Built on qnx-agent-runtime SDK (qnx_agent_runtime::sdk):
 *   - agent_gwd::PolicyEngine (fail-closed DENY > ALLOW)
 *   - agent_gwd::AuditLogger (SHA-256 hash-chained audit trail)
 *   - agent_gwd::ToolBroker + agentd::AgentRunner
 *
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_rules.h"
#include "apex_vehicle.h"

#include <agentd/agent_config.h>
#include <agentd/agent_runner.h>
#include <agent-gwd/audit_logger.h>
#include <agent-gwd/policy_engine.h>
#include <agent-gwd/tool_broker.h>

#include <cstring>
#include <iostream>
#include <string>

#ifdef __QNXNTO__
#include <fcntl.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <unistd.h>
#endif

static void register_apex_tools(agentd::AgentRunner& runner,
                                apex_rule_engine_t& eng,
                                apex_vehicle_state_t& state) {
    /* 1. read_vehicle_node (All Sub-Agents) */
    {
        agentd::ToolSpec spec;
        spec.name = "read_vehicle_node";
        spec.description = "Read JSON state from /dev/vehicle/{state,chassis,thermal,rules,events}";
        spec.parameters_json_schema = R"({"type":"object","properties":{"node":{"type":"string"}},"required":["node"]})";
        spec.context = {"telemetry", "Read /dev/vehicle/* node", 95, true};
        spec.security.min_autonomy = 0;
        runner.register_tool(spec, [&state](const std::string& args) {
            return std::string("node[") + args + "] speed_kph=" + std::to_string(state.speed_kph) +
                   " inverter_c=" + std::to_string(state.inverter_c) +
                   " pump_alive=" + (state.pump_alive ? "true" : "false");
        });
    }

    /* 2. solve_chassis_dynamics (PitWall) */
    {
        agentd::ToolSpec spec;
        spec.name = "solve_chassis_dynamics";
        spec.description = "Deterministic tire grip & weight-transfer solver for AWD torque split and regen cap";
        spec.parameters_json_schema = R"({"type":"object","properties":{"surface":{"type":"string"}}})";
        spec.context = {"pitwall", "Deterministic chassis dynamics solver", 90, true};
        spec.security.min_autonomy = 0;
        runner.register_tool(spec, [&state](const std::string&) {
            auto sol = apex_solve_chassis_dynamics(
                static_cast<apex_surface_t>(state.surface), state.slip_ratio, state.yaw_rate_dps, state.speed_kph);
            return "mu_eff=" + std::to_string(sol.mu_eff) +
                   " torque_split_front=" + std::to_string(sol.torque_split_front) +
                   " regen_pct=" + std::to_string(sol.regen_pct);
        });
    }

    /* 3. solve_thermal_envelope (WrenchOS) */
    {
        agentd::ToolSpec spec;
        spec.name = "solve_thermal_envelope";
        spec.description = "Deterministic thermal cutoff & limp-home range solver";
        spec.parameters_json_schema = R"({"type":"object","properties":{"dist_to_bay_km":{"type":"number"}}})";
        spec.context = {"wrenchos", "Deterministic thermal ODE solver", 90, true};
        spec.security.min_autonomy = 0;
        runner.register_tool(spec, [&state](const std::string&) {
            auto sol = apex_solve_thermal_envelope(
                state.inverter_c, state.coolant_c, state.pump_alive, state.speed_kph, 3.0f);
            return "time_to_derate_s=" + std::to_string(sol.time_to_derate_s) +
                   " safe_limp_torque_scale=" + std::to_string(sol.safe_limp_torque_scale) +
                   " can_reach_bay=" + (sol.can_reach_bay ? "true" : "false");
        });
    }

    /* 4. compile_and_verify_rule (TorqueForge) */
    {
        agentd::ToolSpec spec;
        spec.name = "compile_and_verify_rule";
        spec.description = "Verify JSON rule against Tier 0 invariants and deploy to /dev/vehicle/rules";
        spec.parameters_json_schema = R"({"type":"object","properties":{"rule_json":{"type":"string"}},"required":["rule_json"]})";
        spec.context = {"torqueforge", "Compile & verify 100 Hz rule", 100, false};
        spec.security.min_autonomy = 1;
        runner.register_tool(spec, [&eng, &state](const std::string& args) {
            apex_rule_deploy_t dep{};
            std::snprintf(dep.json_payload, sizeof(dep.json_payload), "%s", args.c_str());
            const int ok = apex_deploy_rule_json(&eng, &state, &dep);
            if (ok == 1) {
                return std::string("ACCEPTED slot=") + std::to_string(dep.rule_slot);
            }
            return std::string("REJECTED [") + dep.violation_code + "]: " + dep.reason;
        });
    }
}

int main(int argc, char* argv[]) {
    std::string policy_path = "qnx_runtime/configs/apex_policy.yaml";
    bool demo_mode = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--policy") == 0 && i + 1 < argc) {
            policy_path = argv[++i];
        } else if (std::strcmp(argv[i], "--demo") == 0) {
            demo_mode = true;
        }
    }

    agent_gwd::PolicyEngine policy;
    if (!policy.load_from_file(policy_path)) {
        std::cerr << "[apex_agents] Failed to load policy: " << policy_path << "\n";
        return 1;
    }

    agent_gwd::AuditLogger audit("/tmp/apex_agents_audit.jsonl");
    agent_gwd::ToolBroker broker(policy, audit);

    agentd::AgentConfig cfg;
    agentd::AgentRunner runner(cfg);
    runner.attach_in_process_broker(&broker);

    apex_rule_engine_t eng;
    apex_rule_engine_init(&eng);
    apex_vehicle_state_t state{};
    state.speed_kph = 78.0f;
    state.surface = APEX_SURF_WET_GRAVEL;
    state.slip_ratio = 0.29f;
    state.inverter_c = 91.0f;
    state.coolant_c = 82.0f;
    state.pump_alive = 0;
    state.ambient_lux = 400.0f;
    state.headlights_on = 1;

    register_apex_tools(runner, eng, state);

    if (demo_mode) {
        std::cout << "[apex_agents] Policy loaded (" << policy_path << "), 3-act tools registered via qnx_agent_runtime::sdk.\n";
    }
    return 0;
}
