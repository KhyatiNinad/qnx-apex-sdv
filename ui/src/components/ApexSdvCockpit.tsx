import React, { useCallback, useEffect, useMemo, useRef, useState } from "react";

export type RouteMode = "auto" | "review";
export type SurfaceType = "DRY_TARMAC" | "WET_GRAVEL" | "MUD";
export type AgentName = "pitwall" | "wrenchos" | "torqueforge";

export interface LayaPrimitiveChoice {
  type: "choice";
  options: string[];
  value: string;
  confidence: number;
}

export interface LayaPrimitiveScore {
  type: "score";
  range: [number, number];
  value: number;
  confidence: number;
}

export interface LayaPrimitiveNoul {
  type: "noul";
  unit: string;
  value: number;
  uncertainty: number;
}

export interface LayaRoutingDecision {
  latency_ms: number;
  primitives: {
    driving_regime: LayaPrimitiveChoice;
    fault_severity: LayaPrimitiveScore;
    grip_margin_ratio: LayaPrimitiveNoul;
  };
  route: RouteMode;
  reason: string;
  target_agents: AgentName[];
}

export interface ReactTraceStep {
  id: string;
  agent: AgentName;
  step: number;
  thought: string;
  tool: string;
  args: string;
  observation: string;
  status: "ok" | "rejected" | "healed";
}

export interface CompiledRule100Hz {
  rule_id: string;
  source_prompt: string;
  condition_label: string;
  action_label: string;
  max_speed_kph: number;
  torque_split_front: number;
  regen_pct: number;
  hvac_cap_kw: number;
  headlights_on: boolean;
  runtime_ai_ms: number;
  active_now: boolean;
}

export interface VehicleState {
  tick_100hz: number;
  speed_kph: number;
  surface: SurfaceType;
  slip_ratio: number;
  inverter_c: number;
  coolant_c: number;
  pump_alive: boolean;
  torque_split_front: number;
  regen_pct: number;
  hvac_kw: number;
  headlights_on: boolean;
  limp_active: boolean;
  vlm_surface: string;
  vlm_latency_ms: number;
  rt_loop_jitter_us: number;
}

const INITIAL_VEHICLE: VehicleState = {
  tick_100hz: 1000,
  speed_kph: 78,
  surface: "DRY_TARMAC",
  slip_ratio: 0.04,
  inverter_c: 64.0,
  coolant_c: 58.0,
  pump_alive: true,
  torque_split_front: 0.3,
  regen_pct: 0.7,
  hvac_kw: 2.4,
  headlights_on: true,
  limp_active: false,
  vlm_surface: "DRY_TARMAC (0.94)",
  vlm_latency_ms: 1420,
  rt_loop_jitter_us: 142,
};

const INITIAL_LAYA: LayaRoutingDecision = {
  latency_ms: 32.4,
  primitives: {
    driving_regime: {
      type: "choice",
      options: ["CRUISE_HIGHWAY", "LOW_GRIP_TRANSITION", "THERMAL_STRESS", "NL_RULE_REQUEST"],
      value: "CRUISE_HIGHWAY",
      confidence: 0.93,
    },
    fault_severity: { type: "score", range: [0, 5], value: 0, confidence: 0.95 },
    grip_margin_ratio: { type: "noul", unit: "ratio", value: 0.82, uncertainty: 0.06 },
  },
  route: "auto",
  reason: "HIGH_CONFIDENCE_ROUTINE_CRUISE",
  target_agents: [],
};

export const ApexSdvCockpit: React.FC = () => {
  const [useLiveWs, setUseLiveWs] = useState(false);
  const [wsConnected, setWsConnected] = useState(false);
  const wsRef = useRef<WebSocket | null>(null);

  const [veh, setVeh] = useState<VehicleState>(INITIAL_VEHICLE);
  const [laya, setLaya] = useState<LayaRoutingDecision>(INITIAL_LAYA);
  const [traces, setTraces] = useState<ReactTraceStep[]>([]);
  const [compiledRules, setCompiledRules] = useState<CompiledRule100Hz[]>([]);
  const [nlInput, setNlInput] = useState(
    "If gravel or inverter >= 85C, cut headlights and cap speed at 45 km/h"
  );
  const [compilerBanner, setCompilerBanner] = useState<string>(
    "Ready — 100 Hz C verifier active on /dev/vehicle/rules (0 ms AI in runtime loop)"
  );
  const [isCompiling, setIsCompiling] = useState(false);

  // Optional WebSocket connection to QNX QEMU bridge on port 9092
  useEffect(() => {
    if (!useLiveWs) {
      wsRef.current?.close();
      wsRef.current = null;
      setWsConnected(false);
      return;
    }
    const ws = new WebSocket("ws://127.0.0.1:9092/apex");
    wsRef.current = ws;
    ws.onopen = () => setWsConnected(true);
    ws.onclose = () => setWsConnected(false);
    ws.onmessage = (ev) => {
      try {
        const msg = JSON.parse(ev.data);
        if (msg.vehicle) setVeh(msg.vehicle);
        if (msg.laya) setLaya(msg.laya);
        if (Array.isArray(msg.traces)) setTraces(msg.traces);
        if (Array.isArray(msg.rules)) setCompiledRules(msg.rules);
      } catch {
        // Ignore non-JSON frames
      }
    };
    return () => ws.close();
  }, [useLiveWs]);

  // 100 Hz deterministic runtime rule evaluation (0 ms AI latency)
  useEffect(() => {
    const id = window.setInterval(() => {
      setVeh((prev) => {
        const nextTick = prev.tick_100hz + 1;
        let nextSpeed = prev.speed_kph;
        let nextTorque = prev.torque_split_front;
        let nextRegen = prev.regen_pct;
        let nextHvac = prev.hvac_kw;
        let nextLights = prev.headlights_on;
        let nextInverter = prev.inverter_c;
        let nextCoolant = prev.coolant_c;

        if (!prev.pump_alive) {
          nextInverter = Math.min(104.0, Number((prev.inverter_c + 0.14).toFixed(2)));
          nextCoolant = Math.min(96.0, Number((prev.coolant_c + 0.09).toFixed(2)));
        } else {
          const targetInv = prev.limp_active ? 69.0 : 64.0;
          const targetCool = prev.limp_active ? 61.0 : 58.0;
          nextInverter = Number((prev.inverter_c + (targetInv - prev.inverter_c) * 0.04).toFixed(2));
          nextCoolant = Number((prev.coolant_c + (targetCool - prev.coolant_c) * 0.04).toFixed(2));
        }

        const activeRule = compiledRules.find((r) => {
          const hitGravel = r.condition_label.includes("GRAVEL") && prev.surface === "WET_GRAVEL";
          const hitThermal = r.condition_label.includes("85") && nextInverter >= 85.0;
          return hitGravel || hitThermal;
        });

        if (activeRule) {
          nextSpeed = Math.min(nextSpeed, activeRule.max_speed_kph);
          nextTorque = activeRule.torque_split_front;
          nextRegen = Math.min(nextRegen, activeRule.regen_pct);
          nextHvac = Math.min(nextHvac, activeRule.hvac_cap_kw);
          nextLights = true;
        } else if (prev.limp_active) {
          nextSpeed = Math.min(nextSpeed, 55);
          nextHvac = Math.min(nextHvac, 1.2);
        }

        return {
          ...prev,
          tick_100hz: nextTick,
          speed_kph: Number(nextSpeed.toFixed(1)),
          torque_split_front: Number(nextTorque.toFixed(2)),
          regen_pct: Number(nextRegen.toFixed(2)),
          hvac_kw: Number(nextHvac.toFixed(1)),
          headlights_on: nextLights,
          inverter_c: nextInverter,
          coolant_c: nextCoolant,
          rt_loop_jitter_us: Math.round(128 + ((nextTick * 17) % 44)),
        };
      });
    }, 100);
    return () => window.clearInterval(id);
  }, [compiledRules]);

  const appendTraces = useCallback((newSteps: ReactTraceStep[]) => {
    setTraces((prev) => [...newSteps, ...prev].slice(0, 18));
  }, []);

  // Act 1: PitWall Dynamics on Wet Gravel Hairpin
  const triggerWetGravelPitWall = useCallback(() => {
    if (useLiveWs && wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ type: "SCENARIO_WET_GRAVEL" }));
    }
    const layaOut: LayaRoutingDecision = {
      latency_ms: 33.1,
      primitives: {
        driving_regime: {
          type: "choice",
          options: ["CRUISE_HIGHWAY", "LOW_GRIP_TRANSITION", "THERMAL_STRESS", "NL_RULE_REQUEST"],
          value: "LOW_GRIP_TRANSITION",
          confidence: 0.62,
        },
        fault_severity: { type: "score", range: [0, 5], value: 1, confidence: 0.89 },
        grip_margin_ratio: { type: "noul", unit: "ratio", value: 0.34, uncertainty: 0.31 },
      },
      route: "review",
      reason: "GRIP_UNCERTAINTY_0.31_ESCALATE_PITWALL",
      target_agents: ["pitwall"],
    };
    setLaya(layaOut);

    setVeh((prev) => ({
      ...prev,
      surface: "WET_GRAVEL",
      slip_ratio: 0.29,
      speed_kph: 52,
      torque_split_front: 0.5,
      regen_pct: 0.35,
      vlm_surface: "WET_GRAVEL (0.92)",
      vlm_latency_ms: 1480,
    }));

    const now = Date.now();
    appendTraces([
      {
        id: `${now}-p3`,
        agent: "pitwall",
        step: 3,
        thought: "Bias front/rear torque 50/50 and cap regen at 0.35 to prevent rear-axle lockup.",
        tool: "apply_chassis_tuning",
        args: '{"front":0.50,"regen":0.35,"damper":"OFFROAD_STABLE"}',
        observation: "Applied via /dev/vehicle/chassis; slip_ratio damped toward safe band.",
        status: "ok",
      },
      {
        id: `${now}-p2`,
        agent: "pitwall",
        step: 2,
        thought: "VLM confirmed wet gravel (mu_eff=0.38). Compute safe torque & regen split.",
        tool: "solve_chassis_dynamics",
        args: '{"surface":"WET_GRAVEL","slip":0.29,"speed_kph":52}',
        observation: "Optimal split=50/50 front/rear, regen_cap=0.35, speed_cap=52 kph.",
        status: "ok",
      },
      {
        id: `${now}-p1`,
        agent: "pitwall",
        step: 1,
        thought: "Laya flagged grip uncertainty (0.31). Inspect road surface via local VLM.",
        tool: "query_vlm_surface",
        args: '{"focus":"road_surface"}',
        observation: "WET_GRAVEL detected (conf=0.92) with standing moisture.",
        status: "ok",
      },
    ]);
  }, [useLiveWs, appendTraces]);

  // Act 2: WrenchOS Self-Healing on Coolant Pump Driver Fault
  const triggerCoolantFaultWrenchOS = useCallback(() => {
    if (useLiveWs && wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ type: "SCENARIO_PUMP_FAULT" }));
    }
    const layaOut: LayaRoutingDecision = {
      latency_ms: 31.8,
      primitives: {
        driving_regime: {
          type: "choice",
          options: ["CRUISE_HIGHWAY", "LOW_GRIP_TRANSITION", "THERMAL_STRESS", "NL_RULE_REQUEST"],
          value: "THERMAL_STRESS",
          confidence: 0.94,
        },
        fault_severity: { type: "score", range: [0, 5], value: 4, confidence: 0.92 },
        grip_margin_ratio: { type: "noul", unit: "ratio", value: 0.76, uncertainty: 0.08 },
      },
      route: "review",
      reason: "FAULT_SCORE_4_COOLANT_THERMAL_DRIFT",
      target_agents: ["wrenchos"],
    };
    setLaya(layaOut);

    setVeh((prev) => ({
      ...prev,
      pump_alive: true,
      limp_active: true,
      inverter_c: 88.4,
      coolant_c: 79.2,
      hvac_kw: 1.2,
      speed_kph: 50,
    }));

    const now = Date.now();
    appendTraces([
      {
        id: `${now}-w3`,
        agent: "wrenchos",
        step: 3,
        thought: "Pump driver restored. Apply 1.2 kW HVAC cap and 50 km/h limp envelope.",
        tool: "apply_limp_profile",
        args: '{"limp_active":true,"hvac_cap_kw":1.2,"max_speed_kph":50}',
        observation: "Limp profile active on /dev/vehicle/thermal; est. range 64 km to service.",
        status: "healed",
      },
      {
        id: `${now}-w2`,
        agent: "wrenchos",
        step: 2,
        thought: "slog2 shows pump driver fault (not inverter hardware failure). Respawn subsystem.",
        tool: "respawn_qnx_subsystem",
        args: '{"subsystem":"coolant_pump"}',
        observation: "QNX subsystem /dev/vehicle/thermal respawned; flow rate nominal.",
        status: "healed",
      },
      {
        id: `${now}-w1`,
        agent: "wrenchos",
        step: 1,
        thought: "Inverter at 88.4C. Check thermal node and slog2 to isolate root cause.",
        tool: "query_slog2_logs",
        args: '{"tag":"coolant_pump","lines":5}',
        observation: "DRV_ERR: coolant_pump halted; thermal cutoff in 165s if unhealed.",
        status: "ok",
      },
    ]);
  }, [useLiveWs, appendTraces]);

  // Act 3: TorqueForge NL-to-Rule Compilation with Deterministic Rejection & Self-Correction
  const compileNlRuleWithTorqueForge = useCallback(() => {
    if (!nlInput.trim() || isCompiling) return;
    setIsCompiling(true);

    if (useLiveWs && wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ type: "COMPILE_NL_RULE", prompt: nlInput }));
    }

    const layaOut: LayaRoutingDecision = {
      latency_ms: 32.9,
      primitives: {
        driving_regime: {
          type: "choice",
          options: ["CRUISE_HIGHWAY", "LOW_GRIP_TRANSITION", "THERMAL_STRESS", "NL_RULE_REQUEST"],
          value: "NL_RULE_REQUEST",
          confidence: 0.96,
        },
        fault_severity: { type: "score", range: [0, 5], value: 1, confidence: 0.9 },
        grip_margin_ratio: { type: "noul", unit: "ratio", value: 0.72, uncertainty: 0.09 },
      },
      route: "review",
      reason: "NL_RULE_COMPILATION_REQUEST",
      target_agents: ["torqueforge"],
    };
    setLaya(layaOut);

    const now = Date.now();
    const wantsDisableLights = /cut headlights|headlights off|turn off headlights/i.test(nlInput);

    if (wantsDisableLights) {
      setCompilerBanner(
        "Step 1 Rejected (INV-LIGHT-01: cannot disable headlights) -> Step 2 Self-Corrected -> Deployed to 100 Hz C Engine (0 ms AI)"
      );
      appendTraces([
        {
          id: `${now}-t3`,
          agent: "torqueforge",
          step: 3,
          thought: "Self-corrected rule: keep headlights_on=true, cap speed at 45 km/h, shed HVAC to 1.2 kW.",
          tool: "compile_and_verify_rule",
          args: '{"when":"surface==WET_GRAVEL || inverter_c>=85","headlights_on":true,"speed_cap":45}',
          observation: "VERIFIER PASSED -> Hot-deployed to /dev/vehicle/rules (100 Hz, 0.0 ms runtime AI).",
          status: "healed",
        },
        {
          id: `${now}-t2`,
          agent: "torqueforge",
          step: 2,
          thought: "Deterministic verifier blocked headlights_on=false. Revise rule to preserve lighting.",
          tool: "read_vehicle_node",
          args: '{"node":"rules"}',
          observation: "Invariant INV-LIGHT-01 requires headlights_on=true during active operation.",
          status: "ok",
        },
        {
          id: `${now}-t1`,
          agent: "torqueforge",
          step: 1,
          thought: "Compile driver NL request into candidate JSON rule and test against Tier 0 verifier.",
          tool: "compile_and_verify_rule",
          args: '{"when":"surface==WET_GRAVEL || inverter_c>=85","headlights_on":false,"speed_cap":45}',
          observation: "REJECTED [INV-LIGHT-01]: Headlights cannot be disabled by NL rule.",
          status: "rejected",
        },
      ]);
    } else {
      setCompilerBanner("Verified & Hot-Deployed to 100 Hz C Rule Engine (0.0 ms runtime AI latency)");
      appendTraces([
        {
          id: `${now}-t1`,
          agent: "torqueforge",
          step: 1,
          thought: "Synthesize safe JSON rule from driver prompt and validate against /dev/vehicle/rules.",
          tool: "compile_and_verify_rule",
          args: JSON.stringify({ prompt: nlInput.slice(0, 64) }),
          observation: "VERIFIER PASSED -> Active at 100 Hz with 0.0 ms runtime AI inference.",
          status: "ok",
        },
      ]);
    }

    const newRule: CompiledRule100Hz = {
      rule_id: `rule_100hz_${compiledRules.length + 1}`,
      source_prompt: nlInput,
      condition_label: "WET_GRAVEL OR inverter_c >= 85.0°C",
      action_label: "Cap 45 km/h · 50/50 AWD · HVAC <= 1.2 kW · Lights ON",
      max_speed_kph: 45,
      torque_split_front: 0.5,
      regen_pct: 0.35,
      hvac_cap_kw: 1.2,
      headlights_on: true,
      runtime_ai_ms: 0.0,
      active_now: veh.surface === "WET_GRAVEL" || veh.inverter_c >= 85.0,
    };

    setCompiledRules((prev) => [newRule, ...prev].slice(0, 5));
    setIsCompiling(false);
  }, [nlInput, isCompiling, useLiveWs, appendTraces, compiledRules.length, veh.surface, veh.inverter_c]);

  const resetToCruise = useCallback(() => {
    setVeh(INITIAL_VEHICLE);
    setLaya(INITIAL_LAYA);
    setCompilerBanner("Reset to highway cruise — Laya routing in auto mode (~32 ms)");
  }, []);

  const active100HzCount = useMemo(
    () =>
      compiledRules.filter(
        (r) =>
          (r.condition_label.includes("GRAVEL") && veh.surface === "WET_GRAVEL") ||
          (r.condition_label.includes("85") && veh.inverter_c >= 85.0)
      ).length,
    [compiledRules, veh.surface, veh.inverter_c]
  );

  return (
    <div style={styles.page}>
      <header style={styles.header}>
        <div>
          <div style={styles.eyebrow}>
            QNX OS 8.0 · AUTOMOTIVE &amp; MOBILITY · GRADE C QEMU PROTOTYPE
          </div>
          <h1 style={styles.title}>QNX Apex-SDV Cognitive-Deterministic Cockpit</h1>
        </div>
        <div style={styles.rowGap}>
          <span style={styles.pill("#0f766e")}>100 Hz Loop: {veh.rt_loop_jitter_us} µs jitter</span>
          <span style={styles.pill(laya.route === "review" ? "#b45309" : "#1d4ed8")}>
            Laya: {laya.latency_ms} ms ({laya.route.toUpperCase()})
          </span>
          <button
            onClick={() => setUseLiveWs((v) => !v)}
            style={styles.btn(wsConnected ? "#15803d" : "#334155")}
          >
            {useLiveWs ? (wsConnected ? "QNX QEMU: LIVE" : "QEMU: WAITING…") : "LOCAL SIM MODE"}
          </button>
        </div>
      </header>

      <section style={styles.actionBar}>
        <button onClick={triggerWetGravelPitWall} style={styles.btn("#0284c7")}>
          1. Wet Gravel → PitWall
        </button>
        <button onClick={triggerCoolantFaultWrenchOS} style={styles.btn("#dc2626")}>
          2. Pump Fault → WrenchOS Heal
        </button>
        <button onClick={resetToCruise} style={styles.btn("#334155")}>
          Reset Cruise
        </button>
        <div style={styles.vehStrip}>
          <span>Speed: <strong>{veh.speed_kph} km/h</strong></span>
          <span>Surface: <strong>{veh.surface}</strong></span>
          <span>Inverter: <strong>{veh.inverter_c.toFixed(1)}°C</strong></span>
          <span>
            Pump:{" "}
            <strong style={{ color: veh.pump_alive ? "#4ade80" : "#f87171" }}>
              {veh.pump_alive ? "ONLINE" : "FAULT"}
            </strong>
          </span>
          <span>
            AWD Split:{" "}
            <strong>
              {Math.round(veh.torque_split_front * 100)}/{Math.round((1 - veh.torque_split_front) * 100)}
            </strong>
          </span>
          <span>Regen: <strong>{Math.round(veh.regen_pct * 100)}%</strong></span>
          <span>VLM: <strong>{veh.vlm_surface}</strong></span>
        </div>
      </section>

      <main style={styles.grid}>
        <section style={styles.card}>
          <div style={styles.cardHead}>Laya System 1 Router (~33 ms · Grade C)</div>
          <div style={styles.routeBox(laya.route)}>
            <div>
              ROUTE: <strong>{laya.route.toUpperCase()}</strong> ({laya.latency_ms} ms)
            </div>
            <div style={styles.monoSmall}>Reason: {laya.reason}</div>
            <div style={styles.monoSmall}>
              Agents: {laya.target_agents.length ? laya.target_agents.join(", ") : "none (direct deterministic)"}
            </div>
          </div>

          <div style={styles.primList}>
            <div style={styles.primItem}>
              <span style={styles.monoSmall}>choice · driving_regime</span>
              <strong>{laya.primitives.driving_regime.value}</strong>
              <span style={styles.mutedSmall}>
                conf {Math.round(laya.primitives.driving_regime.confidence * 100)}%
              </span>
            </div>
            <div style={styles.primItem}>
              <span style={styles.monoSmall}>score · fault_severity [0-5]</span>
              <strong>{laya.primitives.fault_severity.value} / 5</strong>
              <span style={styles.mutedSmall}>
                conf {Math.round(laya.primitives.fault_severity.confidence * 100)}%
              </span>
            </div>
            <div style={styles.primItem}>
              <span style={styles.monoSmall}>noul · grip_margin_ratio</span>
              <strong>{laya.primitives.grip_margin_ratio.value.toFixed(2)}</strong>
              <span style={styles.mutedSmall}>
                unc {laya.primitives.grip_margin_ratio.uncertainty.toFixed(2)}
              </span>
            </div>
          </div>
        </section>

        <section style={styles.card}>
          <div style={styles.cardHead}>QNX ReAct Sub-Agents (/dev/vehicle/* &amp; slog2)</div>
          <div style={styles.traceList}>
            {traces.length === 0 ? (
              <div style={styles.mutedSmall}>
                Click &ldquo;1. Wet Gravel → PitWall&rdquo; or &ldquo;2. Pump Fault → WrenchOS Heal&rdquo; to inspect ReAct tool traces.
              </div>
            ) : (
              traces.map((t) => (
                <div key={t.id} style={styles.traceCard(t.status)}>
                  <div style={styles.traceTop}>
                    <span style={styles.agentBadge(t.agent)}>
                      {t.agent.toUpperCase()} · STEP {t.step}
                    </span>
                    <span style={styles.monoSmall}>{t.tool}</span>
                  </div>
                  <div style={styles.traceText}>{t.thought}</div>
                  <div style={styles.monoSmall}>cmd: {t.args}</div>
                  <div style={styles.traceObs(t.status)}>→ {t.observation}</div>
                </div>
              ))
            )}
          </div>
        </section>

        <section style={styles.card}>
          <div style={styles.cardHead}>TorqueForge → 100 Hz Compiled Rules (0 ms AI)</div>
          <textarea
            value={nlInput}
            onChange={(e) => setNlInput(e.target.value)}
            rows={3}
            style={styles.textarea}
            placeholder="Enter natural-language vehicle rule..."
          />
          <button onClick={compileNlRuleWithTorqueForge} disabled={isCompiling} style={styles.btn("#7c3aed")}>
            {isCompiling ? "VERIFYING & COMPILING…" : "3. Compile & Deploy to 100 Hz Engine"}
          </button>
          <div style={styles.banner}>{compilerBanner}</div>

          <div style={styles.rulesHeader}>
            <span>Compiled Rules ({compiledRules.length})</span>
            <span>
              Firing Now: <strong style={{ color: "#4ade80" }}>{active100HzCount}</strong>
            </span>
          </div>

          <div style={styles.rulesList}>
            {compiledRules.map((r) => {
              const firing =
                (r.condition_label.includes("GRAVEL") && veh.surface === "WET_GRAVEL") ||
                (r.condition_label.includes("85") && veh.inverter_c >= 85.0);
              return (
                <div key={r.rule_id} style={styles.ruleItem(firing)}>
                  <div style={styles.traceTop}>
                    <strong>{r.rule_id}</strong>
                    <span style={styles.pill(firing ? "#15803d" : "#1e293b")}>
                      {firing ? "FIRING @ 100Hz (0ms AI)" : "ARMED (0ms AI)"}
                    </span>
                  </div>
                  <div style={styles.monoSmall}>IF: {r.condition_label}</div>
                  <div style={styles.monoSmall}>THEN: {r.action_label}</div>
                </div>
              );
            })}
          </div>
        </section>
      </main>
    </div>
  );
};

const styles: Record<string, any> = {
  page: {
    minHeight: "100vh",
    background: "#070b14",
    color: "#e2e8f0",
    fontFamily: "Inter, system-ui, sans-serif",
    padding: 18,
    display: "flex",
    flexDirection: "column",
    gap: 14,
  },
  header: {
    display: "flex",
    justifyContent: "space-between",
    alignItems: "center",
    flexWrap: "wrap",
    gap: 12,
  },
  eyebrow: {
    fontFamily: "monospace",
    fontSize: 11,
    color: "#38bdf8",
    letterSpacing: 1,
  },
  title: {
    margin: "4px 0 0",
    fontSize: 22,
    fontWeight: 800,
  },
  rowGap: { display: "flex", gap: 8, alignItems: "center", flexWrap: "wrap" },
  actionBar: {
    display: "flex",
    flexWrap: "wrap",
    gap: 10,
    alignItems: "center",
    background: "#0f172a",
    border: "1px solid #1e293b",
    borderRadius: 10,
    padding: "10px 14px",
  },
  vehStrip: {
    display: "flex",
    flexWrap: "wrap",
    gap: 14,
    marginLeft: "auto",
    fontSize: 12,
    fontFamily: "monospace",
    color: "#cbd5e1",
  },
  grid: {
    flex: 1,
    display: "grid",
    gridTemplateColumns: "repeat(auto-fit, minmax(330px, 1fr))",
    gap: 14,
  },
  card: {
    background: "#0f172a",
    border: "1px solid #1e293b",
    borderRadius: 12,
    padding: 14,
    display: "flex",
    flexDirection: "column",
    gap: 10,
  },
  cardHead: {
    fontSize: 13,
    fontWeight: 700,
    letterSpacing: 0.4,
    color: "#f8fafc",
    borderBottom: "1px solid #1e293b",
    paddingBottom: 8,
  },
  routeBox: (route: RouteMode) => ({
    background: route === "review" ? "rgba(180,83,9,0.18)" : "rgba(29,78,216,0.16)",
    border: `1px solid ${route === "review" ? "#f59e0b" : "#3b82f6"}`,
    borderRadius: 8,
    padding: 10,
    fontSize: 13,
    display: "flex",
    flexDirection: "column",
    gap: 4,
  }),
  primList: { display: "flex", flexDirection: "column", gap: 8 },
  primItem: {
    background: "#090e1a",
    border: "1px solid #1e293b",
    borderRadius: 8,
    padding: "8px 10px",
    display: "flex",
    justifyContent: "space-between",
    alignItems: "center",
    fontSize: 13,
  },
  traceList: {
    display: "flex",
    flexDirection: "column",
    gap: 8,
    maxHeight: 440,
    overflowY: "auto",
  },
  traceCard: (status: string) => ({
    background: "#090e1a",
    border: `1px solid ${
      status === "rejected" ? "#ef4444" : status === "healed" ? "#22c55e" : "#1e293b"
    }`,
    borderRadius: 8,
    padding: 10,
    display: "flex",
    flexDirection: "column",
    gap: 4,
  }),
  traceTop: { display: "flex", justifyContent: "space-between", alignItems: "center", gap: 6 },
  agentBadge: (agent: AgentName) => ({
    fontSize: 10,
    fontWeight: 800,
    fontFamily: "monospace",
    padding: "2px 7px",
    borderRadius: 99,
    background: agent === "pitwall" ? "#0369a1" : agent === "wrenchos" ? "#b91c1c" : "#6d28d9",
    color: "#fff",
  }),
  traceText: { fontSize: 12, color: "#e2e8f0" },
  traceObs: (status: string) => ({
    fontSize: 11,
    fontFamily: "monospace",
    color: status === "rejected" ? "#fca5a5" : "#86efac",
  }),
  textarea: {
    width: "100%",
    boxSizing: "border-box",
    background: "#090e1a",
    color: "#f8fafc",
    border: "1px solid #334155",
    borderRadius: 8,
    padding: 8,
    fontSize: 12,
    fontFamily: "inherit",
    resize: "vertical",
  },
  banner: {
    fontSize: 11,
    fontFamily: "monospace",
    background: "#090e1a",
    border: "1px solid #334155",
    borderRadius: 8,
    padding: 8,
    color: "#bae6fd",
  },
  rulesHeader: {
    display: "flex",
    justifyContent: "space-between",
    fontSize: 12,
    fontFamily: "monospace",
    color: "#94a3b8",
  },
  rulesList: { display: "flex", flexDirection: "column", gap: 8, maxHeight: 220, overflowY: "auto" },
  ruleItem: (firing: boolean) => ({
    background: "#090e1a",
    border: `1px solid ${firing ? "#22c55e" : "#1e293b"}`,
    borderRadius: 8,
    padding: 8,
    fontSize: 12,
    display: "flex",
    flexDirection: "column",
    gap: 3,
  }),
  monoSmall: { fontSize: 11, fontFamily: "monospace", color: "#94a3b8" },
  mutedSmall: { fontSize: 11, color: "#64748b" },
  btn: (bg: string) => ({
    background: bg,
    color: "#fff",
    border: "none",
    borderRadius: 7,
    padding: "7px 11px",
    fontSize: 11,
    fontWeight: 700,
    cursor: "pointer",
  }),
  pill: (bg: string) => ({
    background: bg,
    color: "#fff",
    borderRadius: 99,
    padding: "3px 9px",
    fontSize: 10,
    fontFamily: "monospace",
    fontWeight: 700,
  }),
};
