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

export interface ServiceStatus {
  qnx_ssh: boolean;
  vehicle_rm: boolean;
  coolant_pump?: boolean;
  sim_telemetry?: boolean;
  laya: boolean;
  vlm: boolean;
  agents: boolean;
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

const HUD = {
  bg: "#05080C",
  cyan: "#00E5FF",
  emerald: "#39FF88",
  amber: "#FFB020",
  red: "#FF3D3D",
  violet: "#9B6BFF",
  text: "#E8F6FF",
  muted: "#7FA0B5",
  font: "'Rajdhani', 'Segoe UI', Arial, sans-serif",
  mono: "'Share Tech Mono', 'Cascadia Mono', Consolas, monospace",
};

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

const OFFLINE_SERVICES: ServiceStatus = {
  qnx_ssh: false,
  vehicle_rm: false,
  coolant_pump: false,
  sim_telemetry: false,
  laya: false,
  vlm: false,
  agents: false,
};

const ALL_ONLINE_SERVICES: ServiceStatus = {
  qnx_ssh: true,
  vehicle_rm: true,
  coolant_pump: true,
  sim_telemetry: true,
  laya: true,
  vlm: true,
  agents: true,
};

const RoadCamPreview: React.FC<{ surface: SurfaceType; large?: boolean }> = ({ surface, large }) => {
  const isWet = surface === "WET_GRAVEL" || surface === "MUD";
  const src = isWet ? "/road_wet_gravel.jpg" : "/road_dry_tarmac.jpg";

  return (
    <img
      src={src}
      alt={`Dashcam road feed (${surface})`}
      title={`Front dashcam frame sent to SmolVLM (${surface})`}
      style={{
        width: large ? 116 : 96,
        height: large ? 68 : 56,
        objectFit: "cover",
        borderRadius: 6,
        border: `1px solid ${isWet ? HUD.amber : HUD.violet}`,
        flexShrink: 0,
      }}
    />
  );
};

export const ApexSdvCockpit: React.FC = () => {
  const [useLiveWs, setUseLiveWs] = useState(true);
  const [wsConnected, setWsConnected] = useState(false);
  const [services, setServices] = useState<ServiceStatus>(OFFLINE_SERVICES);
  const wsRef = useRef<WebSocket | null>(null);
  const timersRef = useRef<number[]>([]);
  const scenarioOverrideRef = useRef(false);

  const [veh, setVeh] = useState<VehicleState>(INITIAL_VEHICLE);
  const [laya, setLaya] = useState<LayaRoutingDecision>(INITIAL_LAYA);
  const [traces, setTraces] = useState<ReactTraceStep[]>([]);
  const [compiledRules, setCompiledRules] = useState<CompiledRule100Hz[]>([]);
  const [nlInput, setNlInput] = useState(
    "If gravel or inverter >= 85C, cut headlights and cap speed at 45 km/h"
  );
  const [compilerBanner, setCompilerBanner] = useState<string>(
    "READY // 100 Hz C verifier active on /dev/vehicle/rules (0.0 ms AI in runtime loop)"
  );
  const [isCompiling, setIsCompiling] = useState(false);
  const [showRawWire, setShowRawWire] = useState(false);
  const [agentBanner, setAgentBanner] = useState<string>(
    "IDLE // System 1 cruising in auto mode (0 ReAct steps)"
  );
  const [activeAct, setActiveAct] = useState<"idle" | "act1" | "act2" | "act3" | "proof">("idle");

  const scheduleTimeout = useCallback((fn: () => void, ms: number) => {
    const id = window.setTimeout(fn, ms);
    timersRef.current.push(id);
    return id;
  }, []);

  useEffect(() => {
    return () => {
      timersRef.current.forEach((id) => window.clearTimeout(id));
    };
  }, []);

  // Optional WebSocket connection to QNX QEMU bridge on port 9092 (with auto-reconnect)
  useEffect(() => {
    if (!useLiveWs) {
      wsRef.current?.close();
      wsRef.current = null;
      setWsConnected(false);
      setServices(ALL_ONLINE_SERVICES);
      return;
    }
    setServices(OFFLINE_SERVICES);
    let cancelled = false;
    let reconnectTimer: number | undefined;

    const connect = () => {
      if (cancelled) return;
      const ws = new WebSocket("ws://127.0.0.1:9092/apex");
      wsRef.current = ws;
      ws.onopen = () => {
        if (!cancelled) setWsConnected(true);
      };
      ws.onclose = () => {
        if (!cancelled) {
          setWsConnected(false);
          setServices(OFFLINE_SERVICES);
          reconnectTimer = window.setTimeout(connect, 2000);
        }
      };
      ws.onerror = () => ws.close();
      ws.onmessage = (ev) => {
        try {
          const msg = JSON.parse(ev.data);
          if (msg.services) setServices(msg.services);
          if (msg.vehicle) {
            setVeh((prev) =>
              scenarioOverrideRef.current
                ? {
                    ...prev,
                    tick_100hz: msg.vehicle.tick_100hz ?? prev.tick_100hz,
                    rt_loop_jitter_us: msg.vehicle.rt_loop_jitter_us ?? prev.rt_loop_jitter_us,
                  }
                : msg.vehicle
            );
          }
          if (msg.laya) setLaya(msg.laya);
          if (Array.isArray(msg.traces)) setTraces(msg.traces);
          if (Array.isArray(msg.rules)) setCompiledRules(msg.rules);
        } catch {
          // Ignore non-JSON frames
        }
      };
    };

    connect();
    return () => {
      cancelled = true;
      if (reconnectTimer !== undefined) window.clearTimeout(reconnectTimer);
      wsRef.current?.close();
    };
  }, [useLiveWs]);

  // Browser-local 100 Hz sim loop runs ONLY in LOCAL SIM MODE (!useLiveWs)
  useEffect(() => {
    if (useLiveWs) return;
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
          nextInverter = Math.min(104.0, Number((prev.inverter_c + 0.35).toFixed(2)));
          nextCoolant = Math.min(96.0, Number((prev.coolant_c + 0.22).toFixed(2)));
        } else {
          const targetInv = prev.limp_active ? 86.2 : 64.0;
          const targetCool = prev.limp_active ? 76.4 : 58.0;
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
          nextSpeed = Math.min(nextSpeed, 50);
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
  }, [useLiveWs, compiledRules]);

  const appendTraces = useCallback((newSteps: ReactTraceStep[]) => {
    setTraces((prev) => [...newSteps, ...prev].slice(0, 18));
  }, []);

  const liveReady = !useLiveWs || (wsConnected && services.vehicle_rm);

  // Act 1: PitWall Dynamics on Wet Gravel Hairpin
  const triggerWetGravelPitWall = useCallback(() => {
    if (!liveReady) {
      setCompilerBanner("BLOCKED // QNX vehicle_rm is OFFLINE. Start init_apex_rt.sh or switch to LOCAL SIM MODE.");
      return;
    }
    if (useLiveWs && wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ type: "SCENARIO_WET_GRAVEL", image: "road_wet_gravel.rgb" }));
    }
    scenarioOverrideRef.current = true;
    setActiveAct("act1");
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
      vlm_surface: "SCANNING…",
    }));

    const now = Date.now();
    setAgentBanner("PITWALL [1/3] // Calling query_vlm_surface (qnx-vlm-pipeline → SmolVLM :8080)…");
    appendTraces([
      {
        id: `${now}-p1`,
        agent: "pitwall",
        step: 1,
        thought: "Laya flagged grip uncertainty (0.31). Inspect road surface via local VLM.",
        tool: "query_vlm_surface",
        args: '{"frame":"64x64_RGB888_BMP","prompt":"Classify into: DRY_TARMAC, WET_ASPHALT, WET_GRAVEL, MUD, ICE","endpoint":"http://127.0.0.1:8080/v1/chat/completions"}',
        observation: "WET_GRAVEL detected (conf=0.92) via qnx-vlm-pipeline.",
        status: "ok",
      },
    ]);

    scheduleTimeout(() => {
      setVeh((prev) => ({
        ...prev,
        vlm_surface: "WET_GRAVEL (0.92)",
        vlm_latency_ms: 1480,
      }));
      setAgentBanner("PITWALL [2/3] // Running solve_chassis_dynamics (deterministic grip solver)…");
      appendTraces([
        {
          id: `${now}-p2`,
          agent: "pitwall",
          step: 2,
          thought: "VLM confirmed WET_GRAVEL (mu_eff=0.38). Compute safe torque & regen split.",
          tool: "solve_chassis_dynamics",
          args: '{"surface":"WET_GRAVEL","slip":0.29,"speed_kph":52}',
          observation: "Optimal split=50/50 front/rear, regen_cap=0.35, speed_cap=52 kph.",
          status: "ok",
        },
      ]);
    }, 650);

    scheduleTimeout(() => {
      setVeh((prev) => ({
        ...prev,
        speed_kph: 52,
        torque_split_front: 0.5,
        regen_pct: 0.35,
      }));
      setAgentBanner("PITWALL [3/3] // Applied 50/50 AWD & 35% regen via /dev/vehicle/chassis");
      appendTraces([
        {
          id: `${now}-p3`,
          agent: "pitwall",
          step: 3,
          thought: "Bias front/rear torque 50/50 and cap regen at 35% to prevent rear-axle lockup.",
          tool: "apply_chassis_tuning",
          args: '{"front":0.50,"regen":0.35,"damper":"OFFROAD_STABLE"}',
          observation: "Applied via /dev/vehicle/chassis; slip_ratio damped toward safe band.",
          status: "healed",
        },
      ]);
    }, 1300);
  }, [liveReady, useLiveWs, appendTraces, scheduleTimeout]);

  // Act 2: WrenchOS Self-Healing on Coolant Pump Driver Fault
  const triggerCoolantFaultWrenchOS = useCallback(() => {
    if (!liveReady) {
      setCompilerBanner("BLOCKED // QNX vehicle_rm is OFFLINE. Start init_apex_rt.sh or switch to LOCAL SIM MODE.");
      return;
    }
    if (useLiveWs && wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ type: "SCENARIO_PUMP_FAULT" }));
    }
    scenarioOverrideRef.current = true;
    setActiveAct("act2");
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

    // Stage 1: Pump drops & inverter climbs
    setVeh((prev) => ({
      ...prev,
      pump_alive: false,
      limp_active: false,
      inverter_c: 88.4,
      coolant_c: 79.2,
    }));

    const now = Date.now();
    setAgentBanner("WRENCHOS [1/3] // Inspecting /dev/vehicle/thermal & query_slog2_logs…");
    appendTraces([
      {
        id: `${now}-w1`,
        agent: "wrenchos",
        step: 1,
        thought: "Inverter at 88.4°C with pump offline. Check /dev/vehicle/thermal & slog2 root cause.",
        tool: "query_slog2_logs",
        args: '{"tag":"coolant_pump","lines":5}',
        observation: "DRV_ERR: coolant_pump halted (inverter healthy); thermal cutoff in 165s.",
        status: "rejected",
      },
    ]);

    // Stage 2: WrenchOS respawns QNX subsystem & applies bounded limp-home profile
    scheduleTimeout(() => {
      setAgentBanner("WRENCHOS [3/3] // Respawned coolant_pump_drv & applied 1.2 kW HVAC limp profile");
      setVeh((prev) => ({
        ...prev,
        pump_alive: true,
        limp_active: true,
        hvac_kw: 1.2,
        speed_kph: 50,
      }));
      appendTraces([
        {
          id: `${now}-w3`,
          agent: "wrenchos",
          step: 3,
          thought: "Pump driver restored. Apply 1.2 kW HVAC cap and 50 km/h limp envelope.",
          tool: "apply_limp_profile",
          args: '{"limp_active":true,"hvac_cap_kw":1.2,"max_speed_kph":50}',
          observation: "Limp profile active on /dev/vehicle/thermal; Pump: ONLINE, HVAC: 1.2 kW.",
          status: "healed",
        },
        {
          id: `${now}-w2`,
          agent: "wrenchos",
          step: 2,
          thought: "slog2 shows tripped pump driver (not inverter hardware failure). Respawn.",
          tool: "respawn_qnx_subsystem",
          args: '{"subsystem":"coolant_pump"}',
          observation: "QNX subsystem coolant_pump_drv respawned; flow nominal.",
          status: "healed",
        },
      ]);
    }, 950);
  }, [liveReady, useLiveWs, appendTraces, scheduleTimeout]);

  // Act 3: TorqueForge NL-to-Rule Compilation with Deterministic Rejection & Self-Correction
  const compileNlRuleWithTorqueForge = useCallback(() => {
    if (!nlInput.trim() || isCompiling) return;
    if (!liveReady) {
      setCompilerBanner("BLOCKED // QNX /dev/vehicle/rules is OFFLINE. Start vehicle_rm on QEMU or toggle LOCAL SIM MODE.");
      return;
    }
    setIsCompiling(true);
    setActiveAct("act3");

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

    const finalizeDeploy = () => {
      const newRule: CompiledRule100Hz = {
        rule_id: `rule_100hz_${compiledRules.length + 1}`,
        source_prompt: nlInput,
        condition_label: "WET_GRAVEL OR inverter_c >= 85.0°C",
        action_label: "Cap 45 km/h · 50/50 AWD · HVAC <= 1.2 kW · Headlights ON",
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
    };

    if (wantsDisableLights) {
      setCompilerBanner("STEP 1 REJECTED [INV-LIGHT-01] // Self-correcting candidate rule...");
      appendTraces([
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

      scheduleTimeout(() => {
        setCompilerBanner(
          "STEP 1 REJECTED [INV-LIGHT-01] -> STEP 2 SELF-CORRECTED -> STEP 3 DEPLOYED TO /dev/vehicle/rules (100 Hz, 0.0 ms AI)"
        );
        appendTraces([
          {
            id: `${now}-t3`,
            agent: "torqueforge",
            step: 3,
            thought: "Self-corrected rule: preserve headlights_on=true, cap 45 km/h, shed HVAC to 1.2 kW.",
            tool: "compile_and_verify_rule",
            args: '{"when":"surface==WET_GRAVEL || inverter_c>=85","headlights_on":true,"hvac_cap_kw":1.2,"speed_cap":45}',
            observation: "VERIFIER PASSED -> Hot-deployed to /dev/vehicle/rules (100 Hz, 0.0 ms runtime AI).",
            status: "healed",
          },
          {
            id: `${now}-t2`,
            agent: "torqueforge",
            step: 2,
            thought: "Deterministic C verifier blocked headlights_on=false. Shed HVAC instead.",
            tool: "read_vehicle_node",
            args: '{"node":"rules"}',
            observation: "Invariant INV-LIGHT-01 requires headlights_on=true during active operation.",
            status: "ok",
          },
        ]);
        finalizeDeploy();
      }, 750);
    } else {
      setCompilerBanner("VERIFIER PASSED -> Hot-deployed to 100 Hz C Engine (0.0 ms runtime AI)");
      appendTraces([
        {
          id: `${now}-t1`,
          agent: "torqueforge",
          step: 1,
          thought: "Synthesize safe JSON rule from driver prompt and validate against /dev/vehicle/rules.",
          tool: "compile_and_verify_rule",
          args: JSON.stringify({ prompt: nlInput.slice(0, 64) }),
          observation: "VERIFIER PASSED -> Active at 100 Hz with 0.0 ms runtime AI inference.",
          status: "healed",
        },
      ]);
      finalizeDeploy();
    }
  }, [liveReady, nlInput, isCompiling, useLiveWs, appendTraces, scheduleTimeout, compiledRules.length, veh.surface, veh.inverter_c]);

  const triggerThermal85Spike = useCallback(() => {
    if (!liveReady) return;
    if (useLiveWs && wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ type: "TRIGGER_THERMAL_85", inverter_c: 86.4 }));
    }
    scenarioOverrideRef.current = true;
    setActiveAct("proof");
    setVeh((prev) => {
      const hasThermalRule = compiledRules.some((r) => r.condition_label.includes("85"));
      return {
        ...prev,
        surface: "DRY_TARMAC",
        inverter_c: 86.4,
        speed_kph: hasThermalRule ? 45 : prev.speed_kph,
        torque_split_front: hasThermalRule ? 0.5 : prev.torque_split_front,
        regen_pct: hasThermalRule ? Math.min(prev.regen_pct, 0.35) : prev.regen_pct,
        hvac_kw: hasThermalRule ? 1.2 : prev.hvac_kw,
        headlights_on: true,
      };
    });
  }, [liveReady, useLiveWs, compiledRules]);

  const resetToCruise = useCallback(() => {
    scenarioOverrideRef.current = false;
    setActiveAct("idle");
    setVeh(INITIAL_VEHICLE);
    setLaya(INITIAL_LAYA);
    setAgentBanner("IDLE // System 1 cruising in auto mode (0 ReAct steps)");
    setCompilerBanner("RESET // Highway cruise — Laya routing in auto mode (~32.4 ms)");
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
    <div className="apex-hud-bg" style={styles.page}>
      <div style={styles.contentWrap}>
        {/* Header */}
        <header style={styles.header}>
          <div style={styles.brandRow}>
            <svg width="46" height="46" viewBox="0 0 200 200" aria-hidden="true">
              <g className="apex-reticle-spin">
                <circle cx="100" cy="100" r="94" fill="none" stroke={HUD.cyan} strokeWidth="3" strokeDasharray="6 12" />
                <path d="M100 2v16M100 182v16M2 100h16M182 100h16" stroke={HUD.cyan} strokeWidth="4" />
              </g>
              <circle cx="100" cy="100" r="74" fill="none" stroke={HUD.emerald} strokeWidth="4" strokeDasharray="90 30 20 30" />
              <circle cx="100" cy="100" r="54" fill="rgba(0,229,255,0.08)" stroke={HUD.cyan} strokeWidth="2.5" />
              <path d="M62 124L100 60L138 124L100 108Z" fill="rgba(0,229,255,0.28)" stroke={HUD.cyan} strokeWidth="5" strokeLinejoin="round" />
              <circle cx="100" cy="100" r="7" fill={HUD.emerald} />
            </svg>
            <div>
              <div style={styles.eyebrow}>
                QNX OS 8.0 · AUTOMOTIVE &amp; MOBILITY · GRADE C — QEMU EMULATED
              </div>
              <h1 style={styles.title}>
                QNX <span style={{ color: HUD.cyan, textShadow: "0 0 18px rgba(0,229,255,0.55)" }}>Apex-SDV</span>{" "}
                Cognitive-Deterministic Cockpit
              </h1>
            </div>
          </div>

          <div style={styles.rowGap}>
            <span
              style={styles.pill(
                services.vehicle_rm ? HUD.emerald : HUD.muted,
                services.vehicle_rm ? "rgba(57,255,136,0.12)" : "rgba(127,160,181,0.08)"
              )}
            >
              {services.vehicle_rm && <span className="apex-live-dot" />}
              {services.vehicle_rm
                ? `100 Hz Loop · ${veh.rt_loop_jitter_us} µs jitter · 0.0 ms AI`
                : "100 Hz Loop: OFFLINE"}
            </span>
            <button
              onClick={() => setUseLiveWs((v) => !v)}
              style={styles.btn(
                useLiveWs ? (wsConnected && services.qnx_ssh ? HUD.emerald : HUD.amber) : HUD.cyan,
                wsConnected && services.qnx_ssh
              )}
            >
              {useLiveWs
                ? wsConnected
                  ? services.qnx_ssh
                    ? "QNX QEMU: LIVE"
                    : "BRIDGE UP · QNX SSH WAITING…"
                  : "QEMU: WAITING…"
                : "LOCAL SIM MODE"}
            </button>
          </div>
        </header>

        {/* Live QNX OS 8.0 Service Matrix Strip */}
        <section className="hud-panel" style={styles.svcStrip}>
          <span style={styles.svcTitle}>QNX 8.0 SERVICES</span>
          {[
            { label: "QNX SSH (:2222)", on: services.qnx_ssh, color: HUD.emerald, detail: "Target OS" },
            { label: "vehicle_rm", on: services.vehicle_rm, color: HUD.emerald, detail: "Core 0 · 50f" },
            { label: "coolant_pump_drv", on: Boolean(services.coolant_pump), color: HUD.emerald, detail: "Driver" },
            { label: "sim_telemetry", on: Boolean(services.sim_telemetry), color: HUD.cyan, detail: "Core 1 · 38f" },
            { label: "Laya (ladecided :8081)", on: services.laya, color: HUD.cyan, detail: "Core 1 · 39f" },
            { label: "VLM (llama-server :8080)", on: services.vlm, color: HUD.violet, detail: "Cores 2–5 · 10r" },
            { label: "Agents (apex_agents)", on: services.agents, color: HUD.amber, detail: "Policy Armed" },
          ].map((svc) => (
            <div
              key={svc.label}
              style={{
                ...styles.svcChip,
                borderColor: svc.on ? svc.color : "rgba(127,160,181,0.22)",
                background: svc.on ? `${svc.color}14` : "rgba(5,8,12,0.55)",
              }}
            >
              <span
                style={{
                  width: 8,
                  height: 8,
                  borderRadius: "50%",
                  background: svc.on ? svc.color : "#334155",
                  boxShadow: svc.on ? `0 0 10px ${svc.color}` : "none",
                }}
              />
              <span style={{ color: svc.on ? HUD.text : HUD.muted, fontWeight: 700 }}>{svc.label}</span>
              <span style={{ color: svc.on ? svc.color : "#475569", fontSize: 10.5 }}>
                {svc.on ? "ONLINE" : "OFF"} · {svc.detail}
              </span>
            </div>
          ))}
        </section>

        {/* Action & Telemetry Strip */}
        <section className="hud-panel" style={styles.actionBar}>
          <div style={styles.rowGap}>
            <button
              onClick={triggerWetGravelPitWall}
              disabled={!liveReady}
              className={activeAct === "act1" ? "hud-active-pulse" : undefined}
              style={{ ...styles.actBtn(HUD.cyan), opacity: liveReady ? 1 : 0.4, cursor: liveReady ? "pointer" : "not-allowed" }}
            >
              {activeAct === "act1" && <span className="apex-live-dot" style={{ background: HUD.cyan }} />}
              1. Wet Gravel → PitWall
            </button>
            <button
              onClick={triggerCoolantFaultWrenchOS}
              disabled={!liveReady}
              className={activeAct === "act2" ? "hud-active-pulse" : undefined}
              style={{ ...styles.actBtn(HUD.amber), opacity: liveReady ? 1 : 0.4, cursor: liveReady ? "pointer" : "not-allowed" }}
            >
              {activeAct === "act2" && <span className="apex-live-dot" style={{ background: HUD.amber }} />}
              2. Pump Fault → WrenchOS Heal
            </button>
            <button onClick={resetToCruise} style={styles.actBtn(HUD.muted)}>
              Reset Cruise
            </button>
          </div>
          <div style={styles.vehStrip}>
            <span>
              SPEED <strong style={styles.val(HUD.text)}>{liveReady ? `${veh.speed_kph} km/h` : "--"}</strong>
            </span>
            <span>
              SURFACE <strong style={styles.val(veh.surface === "WET_GRAVEL" ? HUD.amber : HUD.cyan)}>{liveReady ? veh.surface : "--"}</strong>
            </span>
            <span>
              SLIP <strong style={styles.val(veh.slip_ratio > 0.15 ? HUD.amber : HUD.emerald)}>{liveReady ? veh.slip_ratio.toFixed(2) : "--"}</strong>
            </span>
            <span>
              INV <strong style={styles.val(veh.inverter_c >= 85 ? HUD.amber : HUD.text)}>{liveReady ? `${veh.inverter_c.toFixed(1)}°C` : "--"}</strong>
            </span>
            <span>
              PUMP{" "}
              <strong style={styles.val(!liveReady ? HUD.muted : veh.pump_alive ? HUD.emerald : HUD.red)}>
                {!liveReady ? "--" : veh.pump_alive ? "ONLINE" : "FAULT"}
              </strong>
            </span>
            <span>
              AWD{" "}
              <strong style={styles.val(HUD.cyan)}>
                {liveReady ? `${Math.round(veh.torque_split_front * 100)}/${Math.round((1 - veh.torque_split_front) * 100)}` : "--"}
              </strong>
            </span>
            <span>
              REGEN <strong style={styles.val(HUD.cyan)}>{liveReady ? `${Math.round(veh.regen_pct * 100)}%` : "--"}</strong>
            </span>
            <span>
              HVAC <strong style={styles.val(veh.hvac_kw <= 1.2 ? HUD.amber : HUD.text)}>{liveReady ? `${veh.hvac_kw.toFixed(1)} kW` : "--"}</strong>
            </span>
            <span>
              LIGHTS <strong style={styles.val(!liveReady ? HUD.muted : veh.headlights_on ? HUD.emerald : HUD.red)}>{!liveReady ? "--" : veh.headlights_on ? "ON" : "OFF"}</strong>
            </span>
            <span>
              VLM <strong style={styles.val(HUD.violet)}>{liveReady && services.vlm ? veh.vlm_surface : "OFFLINE"}</strong>
            </span>
            {liveReady && <RoadCamPreview surface={veh.surface} />}
          </div>
        </section>

        {/* 3-Column HUD Grid */}
        <main style={styles.grid}>
          {/* Column 1: Laya System 1 Router */}
          <section className="hud-panel" style={styles.card}>
            <div style={styles.cardHead}>
              <span>TIER 1 · LAYA SYSTEM 1 ROUTER</span>
              <span style={styles.cardTag(HUD.cyan)}>~33 ms · GRADE C</span>
            </div>

            <div style={styles.routeBox(laya.route)}>
              <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center" }}>
                <span style={{ fontSize: 17, fontWeight: 700, letterSpacing: 0.5 }}>
                  ROUTE:{" "}
                  <strong style={{ color: laya.route === "review" ? HUD.amber : HUD.emerald }}>
                    {laya.route.toUpperCase()}
                  </strong>
                </span>
                <span style={styles.monoText(HUD.cyan)}>{laya.latency_ms} ms</span>
              </div>
              <div style={styles.monoSmall}>REASON: {laya.reason}</div>
              <div style={styles.monoSmall}>
                DISPATCH:{" "}
                <strong style={{ color: laya.target_agents.length ? HUD.amber : HUD.emerald }}>
                  {laya.target_agents.length ? laya.target_agents.join(", ").toUpperCase() : "NONE (DIRECT 100 Hz)"}
                </strong>
              </div>
            </div>

            <div style={styles.primList}>
              <div style={styles.primItem(HUD.cyan)}>
                <div>
                  <div style={styles.monoLabel}>choice · driving_regime</div>
                  <div style={styles.primVal}>{laya.primitives.driving_regime.value}</div>
                </div>
                <span style={styles.monoBadge(HUD.cyan)}>
                  conf {Math.round(laya.primitives.driving_regime.confidence * 100)}%
                </span>
              </div>

              <div style={styles.primItem(laya.primitives.fault_severity.value >= 3 ? HUD.red : HUD.emerald)}>
                <div>
                  <div style={styles.monoLabel}>score · fault_severity [0-5]</div>
                  <div
                    style={{
                      ...styles.primVal,
                      color: laya.primitives.fault_severity.value >= 3 ? HUD.red : HUD.emerald,
                    }}
                  >
                    {laya.primitives.fault_severity.value} / 5
                  </div>
                </div>
                <span style={styles.monoBadge(HUD.muted)}>
                  conf {Math.round(laya.primitives.fault_severity.confidence * 100)}%
                </span>
              </div>

              <div style={styles.primItem(laya.primitives.grip_margin_ratio.uncertainty > 0.2 ? HUD.amber : HUD.emerald)}>
                <div>
                  <div style={styles.monoLabel}>noul · grip_margin_ratio</div>
                  <div style={styles.primVal}>{laya.primitives.grip_margin_ratio.value.toFixed(2)}</div>
                </div>
                <span
                  style={styles.monoBadge(
                    laya.primitives.grip_margin_ratio.uncertainty > 0.2 ? HUD.amber : HUD.emerald
                  )}
                >
                  unc {laya.primitives.grip_margin_ratio.uncertainty.toFixed(2)}
                </span>
              </div>
            </div>
          </section>

          {/* Column 2: QNX ReAct Sub-Agents */}
          <section className="hud-panel" style={styles.card}>
            <div style={styles.cardHead}>
              <span>TIER 2A/2B · QNX REACT SUB-AGENTS</span>
              <span style={styles.cardTag(HUD.amber)}>/dev/vehicle/* &amp; slog2</span>
            </div>

            <div style={styles.banner}>{agentBanner}</div>

            <div style={styles.traceList}>
              {traces.length === 0 ? (
                <div style={styles.emptyBox}>
                  System 1 cruising in <code>route: &quot;auto&quot;</code> (0 ReAct steps). Trigger{" "}
                  <strong style={{ color: HUD.cyan }}>1. Wet Gravel → PitWall</strong> or{" "}
                  <strong style={{ color: HUD.amber }}>2. Pump Fault → WrenchOS</strong> to inspect live agent traces.
                </div>
              ) : (
                traces.map((t, idx) => (
                  <div
                    key={t.id}
                    className={idx === 0 ? "hud-active-pulse" : undefined}
                    style={styles.traceCard(t.status)}
                  >
                    <div style={styles.traceTop}>
                      <span style={styles.agentBadge(t.agent)}>
                        {idx === 0 && <span className="apex-live-dot" />}
                        {t.agent.toUpperCase()} · STEP {t.step}
                      </span>
                      <span style={styles.monoText(HUD.cyan)}>{t.tool}</span>
                    </div>
                    <div style={styles.traceText}>{t.thought}</div>
                    <div style={styles.monoCmd}>cmd: {t.args}</div>
                    <div style={styles.traceObs(t.status)}>→ {t.observation}</div>
                  </div>
                ))
              )}
            </div>
          </section>

          {/* Column 3: TorqueForge NL Compiler & 100 Hz Rules */}
          <section className="hud-panel" style={styles.card}>
            <div style={styles.cardHead}>
              <span>TIER 0 · TORQUEFORGE → 100 Hz ENGINE</span>
              <span style={styles.cardTag(HUD.emerald)}>0.0 ms RUNTIME AI</span>
            </div>

            <textarea
              value={nlInput}
              onChange={(e) => setNlInput(e.target.value)}
              rows={2}
              style={styles.textarea}
              placeholder="Enter natural-language vehicle rule..."
            />

            <button
              onClick={compileNlRuleWithTorqueForge}
              disabled={isCompiling || !liveReady}
              className={activeAct === "act3" ? "hud-active-pulse" : undefined}
              style={{
                ...styles.compileBtn,
                opacity: isCompiling || !liveReady ? 0.45 : 1,
                cursor: isCompiling || !liveReady ? "not-allowed" : "pointer",
              }}
            >
              {activeAct === "act3" && <span className="apex-live-dot" style={{ background: HUD.violet }} />}
              {!liveReady
                ? "3. Compile & Deploy (QNX /dev/vehicle/rules OFFLINE)"
                : isCompiling
                ? "VERIFYING INVARIANTS & SELF-CORRECTING…"
                : "3. Compile & Deploy to 100 Hz Engine"}
            </button>

            <div style={styles.banner}>
              {!liveReady
                ? "OFFLINE // Waiting for QNX /dev/vehicle/rules (start init_apex_rt.sh or toggle LOCAL SIM MODE)"
                : compilerBanner}
            </div>

            <div style={styles.rulesHeader}>
              <span>COMPILED RULES ({compiledRules.length})</span>
              <div style={{ display: "flex", alignItems: "center", gap: 8 }}>
                {compiledRules.length > 0 && (
                  <button
                    onClick={triggerThermal85Spike}
                    disabled={!liveReady}
                    className={activeAct === "proof" ? "hud-active-pulse" : undefined}
                    style={{
                      ...styles.actBtn(HUD.emerald),
                      padding: "3px 8px",
                      fontSize: 11,
                      opacity: liveReady ? 1 : 0.4,
                    }}
                  >
                    {activeAct === "proof" && <span className="apex-live-dot" />}
                    4. Trigger ≥85°C
                  </button>
                )}
                <span>
                  FIRING NOW: <strong style={{ color: HUD.emerald }}>{active100HzCount}</strong>
                </span>
              </div>
            </div>

            <div style={styles.rulesList}>
              {compiledRules.map((r) => {
                const firing =
                  (r.condition_label.includes("GRAVEL") && veh.surface === "WET_GRAVEL") ||
                  (r.condition_label.includes("85") && veh.inverter_c >= 85.0);
                return (
                  <div
                    key={r.rule_id}
                    className={firing ? "hud-active-pulse" : undefined}
                    style={styles.ruleItem(firing)}
                  >
                    <div style={styles.traceTop}>
                      <strong style={{ fontFamily: HUD.mono, color: HUD.text, fontSize: 13 }}>{r.rule_id}</strong>
                      <span
                        style={styles.pill(
                          firing ? HUD.emerald : HUD.muted,
                          firing ? "rgba(57,255,136,0.16)" : "rgba(127,160,181,0.12)"
                        )}
                      >
                        {firing && <span className="apex-live-dot" />}
                        {firing ? "FIRING @ 100Hz (0ms AI)" : "ARMED (0ms AI)"}
                      </span>
                    </div>
                    <div style={styles.monoSmall}>IF: {r.condition_label}</div>
                    <div style={{ ...styles.monoSmall, color: firing ? HUD.emerald : HUD.text }}>
                      THEN: {r.action_label}
                    </div>
                  </div>
                );
              })}
            </div>
          </section>
        </main>

        {/* Collapsible Raw Wire Inspector (Laya / VLM / Agents / /dev/vehicle/state) */}
        <section className="hud-panel" style={styles.rawSection}>
          <button
            onClick={() => setShowRawWire((v) => !v)}
            style={styles.rawToggle}
          >
            <span>
              RAW WIRE INSPECTOR · LAYA / VLM / AGENT / /dev/vehicle/state
            </span>
            <span style={{ color: HUD.cyan }}>
              {showRawWire ? "▼ COLLAPSE" : "▶ EXPAND RAW JSON"}
            </span>
          </button>

          {showRawWire && (
            <div style={styles.rawGrid}>
              <div style={styles.rawBox}>
                <div style={styles.rawHead(HUD.cyan)}>TIER 1 · Laya (/v1/systemone)</div>
                <pre style={styles.rawPre}>{JSON.stringify(laya, null, 2)}</pre>
              </div>
              <div style={styles.rawBox}>
                <div style={styles.rawHead(HUD.violet)}>TIER 2A · VLM INPUT &amp; PAYLOAD (qnx-vlm-pipeline)</div>
                <div style={{ display: "flex", alignItems: "center", gap: 10, marginBottom: 8 }}>
                  {liveReady ? (
                    <RoadCamPreview surface={veh.surface} large />
                  ) : (
                    <div
                      style={{
                        width: 116,
                        height: 68,
                        borderRadius: 6,
                        border: "1px dashed rgba(127,160,181,0.35)",
                        display: "grid",
                        placeItems: "center",
                        fontFamily: HUD.mono,
                        fontSize: 10,
                        color: HUD.muted,
                        flexShrink: 0,
                      }}
                    >
                      CAM OFFLINE
                    </div>
                  )}
                  <div style={{ fontFamily: HUD.mono, fontSize: 10.5, color: HUD.muted, lineHeight: 1.35 }}>
                    <div><strong style={{ color: HUD.text }}>Road-Cam Frame:</strong> 160×120×3 RGB888 ({veh.surface})</div>
                    <div><strong style={{ color: HUD.text }}>Encoding:</strong> 24-bit BMP+Base64 → llama-server</div>
                    <div><strong style={{ color: HUD.text }}>Model:</strong> SmolVLM-256M-Instruct-Q8_0.gguf</div>
                    <div><strong style={{ color: HUD.text }}>Status:</strong> {services.vlm ? "ONLINE (:8080)" : "OFFLINE"} · {veh.vlm_surface}</div>
                  </div>
                </div>
                <pre style={styles.rawPre}>
                  {JSON.stringify(
                    {
                      endpoint: "POST http://127.0.0.1:8080/v1/chat/completions",
                      max_tokens: 16,
                      messages: [
                        {
                          role: "user",
                          content: [
                            { type: "image_url", image_url: { url: "data:image/bmp;base64,Qk02MAAA... (96x96 RGB888)" } },
                            {
                              type: "text",
                              text: "Describe the road surface texture in 4 words.",
                            },
                          ],
                        },
                      ],
                    },
                    null,
                    2
                  )}
                </pre>
              </div>
              <div style={styles.rawBox}>
                <div style={styles.rawHead(HUD.amber)}>TIER 2B · Agents (qnx-agent-runtime)</div>
                <pre style={styles.rawPre}>
                  {JSON.stringify(traces.slice(0, 3), null, 2)}
                </pre>
              </div>
              <div style={styles.rawBox}>
                <div style={styles.rawHead(HUD.emerald)}>TIER 0 · /dev/vehicle/state &amp; rules</div>
                <pre style={styles.rawPre}>
                  {JSON.stringify({ state: veh, compiled_rules: compiledRules }, null, 2)}
                </pre>
              </div>
            </div>
          )}
        </section>
      </div>
    </div>
  );
};

const styles: Record<string, any> = {
  page: {
    minHeight: "100vh",
    color: HUD.text,
    fontFamily: HUD.font,
    padding: "16px 20px",
  },
  contentWrap: {
    position: "relative",
    zIndex: 2,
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
  brandRow: {
    display: "flex",
    alignItems: "center",
    gap: 14,
  },
  eyebrow: {
    fontFamily: HUD.mono,
    fontSize: 12,
    color: HUD.cyan,
    letterSpacing: 1.5,
  },
  title: {
    margin: "2px 0 0",
    fontSize: 26,
    fontWeight: 700,
    letterSpacing: 0.4,
    lineHeight: 1.05,
  },
  rowGap: { display: "flex", gap: 8, alignItems: "center", flexWrap: "wrap" },
  svcStrip: {
    display: "flex",
    flexWrap: "wrap",
    gap: 8,
    alignItems: "center",
    padding: "9px 14px",
  },
  svcTitle: {
    fontFamily: HUD.mono,
    fontSize: 11.5,
    color: HUD.cyan,
    letterSpacing: 1.2,
    marginRight: 4,
  },
  svcChip: {
    display: "inline-flex",
    alignItems: "center",
    gap: 7,
    padding: "4px 10px",
    borderRadius: 6,
    border: "1px solid",
    fontFamily: HUD.mono,
    fontSize: 11.5,
    transition: "all 0.25s ease",
  },
  actionBar: {
    display: "flex",
    flexWrap: "wrap",
    gap: 12,
    alignItems: "center",
    padding: "10px 16px",
  },
  vehStrip: {
    display: "flex",
    flexWrap: "wrap",
    gap: 14,
    marginLeft: "auto",
    fontSize: 12.5,
    fontFamily: HUD.mono,
    color: HUD.muted,
    alignItems: "center",
  },
  val: (c: string) => ({ color: c, fontWeight: 700, marginLeft: 4 }),
  grid: {
    flex: 1,
    display: "grid",
    gridTemplateColumns: "repeat(auto-fit, minmax(340px, 1fr))",
    gap: 14,
  },
  card: {
    padding: 16,
    display: "flex",
    flexDirection: "column",
    gap: 11,
  },
  cardHead: {
    display: "flex",
    justifyContent: "space-between",
    alignItems: "center",
    fontSize: 15,
    fontWeight: 700,
    letterSpacing: 0.8,
    color: HUD.text,
    borderBottom: "1px solid rgba(0,229,255,0.24)",
    paddingBottom: 8,
  },
  cardTag: (c: string) => ({
    fontFamily: HUD.mono,
    fontSize: 11,
    color: c,
  }),
  routeBox: (route: RouteMode) => ({
    background: route === "review" ? "rgba(255,176,32,0.10)" : "rgba(0,229,255,0.08)",
    border: `1px solid ${route === "review" ? "rgba(255,176,32,0.65)" : "rgba(0,229,255,0.5)"}`,
    borderRadius: 8,
    padding: "10px 12px",
    display: "flex",
    flexDirection: "column",
    gap: 4,
  }),
  primList: { display: "flex", flexDirection: "column", gap: 9 },
  primItem: (accent: string) => ({
    background: "rgba(5,8,12,0.72)",
    border: `1px solid rgba(0,229,255,0.22)`,
    borderLeft: `3px solid ${accent}`,
    borderRadius: 8,
    padding: "9px 12px",
    display: "flex",
    justifyContent: "space-between",
    alignItems: "center",
  }),
  monoLabel: { fontSize: 11.5, fontFamily: HUD.mono, color: HUD.muted },
  primVal: { fontSize: 18, fontWeight: 700, color: HUD.text, marginTop: 2 },
  monoBadge: (c: string) => ({
    fontSize: 12,
    fontFamily: HUD.mono,
    color: c,
    border: `1px solid ${c}`,
    borderRadius: 6,
    padding: "2px 8px",
  }),
  traceList: {
    display: "flex",
    flexDirection: "column",
    gap: 9,
    maxHeight: 450,
    overflowY: "auto",
  },
  emptyBox: {
    fontSize: 14,
    lineHeight: 1.45,
    color: HUD.muted,
    background: "rgba(5,8,12,0.6)",
    border: "1px dashed rgba(0,229,255,0.3)",
    borderRadius: 8,
    padding: 14,
  },
  traceCard: (status: string) => ({
    background:
      status === "rejected"
        ? "rgba(255,61,61,0.10)"
        : status === "healed"
        ? "rgba(57,255,136,0.08)"
        : "rgba(5,8,12,0.74)",
    border: `1px solid ${
      status === "rejected" ? HUD.red : status === "healed" ? HUD.emerald : "rgba(0,229,255,0.26)"
    }`,
    borderRadius: 8,
    padding: "10px 12px",
    display: "flex",
    flexDirection: "column",
    gap: 4,
    boxShadow:
      status === "rejected"
        ? "0 0 18px rgba(255,61,61,0.18)"
        : status === "healed"
        ? "0 0 18px rgba(57,255,136,0.12)"
        : "none",
  }),
  traceTop: { display: "flex", justifyContent: "space-between", alignItems: "center", gap: 6 },
  agentBadge: (agent: AgentName) => ({
    fontSize: 11,
    fontWeight: 700,
    fontFamily: HUD.mono,
    padding: "2px 8px",
    borderRadius: 6,
    background:
      agent === "pitwall"
        ? "rgba(0,229,255,0.16)"
        : agent === "wrenchos"
        ? "rgba(255,176,32,0.18)"
        : "rgba(155,107,255,0.20)",
    border: `1px solid ${
      agent === "pitwall" ? HUD.cyan : agent === "wrenchos" ? HUD.amber : HUD.violet
    }`,
    color: agent === "pitwall" ? HUD.cyan : agent === "wrenchos" ? HUD.amber : "#d8c4ff",
  }),
  traceText: { fontSize: 14, fontWeight: 600, color: HUD.text, lineHeight: 1.25 },
  monoCmd: { fontSize: 11, fontFamily: HUD.mono, color: HUD.muted, wordBreak: "break-word" },
  traceObs: (status: string) => ({
    fontSize: 12,
    fontFamily: HUD.mono,
    color: status === "rejected" ? "#ff8a8a" : HUD.emerald,
  }),
  textarea: {
    width: "100%",
    background: "rgba(5,8,12,0.82)",
    color: HUD.text,
    border: "1px solid rgba(155,107,255,0.55)",
    borderRadius: 8,
    padding: "9px 11px",
    fontSize: 13.5,
    fontFamily: HUD.mono,
    resize: "vertical",
    outline: "none",
  },
  compileBtn: {
    background: `linear-gradient(90deg, rgba(155,107,255,0.28), rgba(0,229,255,0.22))`,
    color: HUD.text,
    border: `1px solid ${HUD.violet}`,
    borderRadius: 8,
    padding: "9px 14px",
    fontSize: 14,
    fontWeight: 700,
    fontFamily: HUD.font,
    letterSpacing: 0.5,
    cursor: "pointer",
    boxShadow: "0 0 18px rgba(155,107,255,0.22)",
  },
  banner: {
    fontSize: 11.5,
    fontFamily: HUD.mono,
    background: "rgba(5,8,12,0.8)",
    border: "1px solid rgba(0,229,255,0.3)",
    borderRadius: 8,
    padding: "8px 10px",
    color: HUD.cyan,
    lineHeight: 1.35,
  },
  rulesHeader: {
    display: "flex",
    justifyContent: "space-between",
    fontSize: 12,
    fontFamily: HUD.mono,
    color: HUD.muted,
  },
  rulesList: { display: "flex", flexDirection: "column", gap: 8, maxHeight: 220, overflowY: "auto" },
  ruleItem: (firing: boolean) => ({
    background: firing ? "rgba(57,255,136,0.09)" : "rgba(5,8,12,0.72)",
    border: `1px solid ${firing ? HUD.emerald : "rgba(0,229,255,0.22)"}`,
    borderRadius: 8,
    padding: "9px 11px",
    display: "flex",
    flexDirection: "column",
    gap: 4,
    boxShadow: firing ? "0 0 20px rgba(57,255,136,0.18)" : "none",
  }),
  monoSmall: { fontSize: 11.5, fontFamily: HUD.mono, color: HUD.muted },
  monoText: (c: string) => ({ fontSize: 12, fontFamily: HUD.mono, color: c }),
  actBtn: (borderColor: string) => ({
    background: "rgba(5,8,12,0.78)",
    color: HUD.text,
    border: `1px solid ${borderColor}`,
    borderRadius: 7,
    padding: "7px 12px",
    fontSize: 13.5,
    fontWeight: 700,
    fontFamily: HUD.font,
    letterSpacing: 0.4,
    cursor: "pointer",
    boxShadow: `0 0 14px ${borderColor}26`,
  }),
  btn: (color: string, active: boolean) => ({
    background: active ? "rgba(57,255,136,0.18)" : "rgba(5,8,12,0.8)",
    color: active ? HUD.emerald : color,
    border: `1px solid ${color}`,
    borderRadius: 7,
    padding: "6px 12px",
    fontSize: 12.5,
    fontFamily: HUD.mono,
    fontWeight: 700,
    cursor: "pointer",
  }),
  pill: (color: string, bg: string) => ({
    background: bg,
    color,
    border: `1px solid ${color}`,
    borderRadius: 99,
    padding: "4px 11px",
    fontSize: 11.5,
    fontFamily: HUD.mono,
    fontWeight: 700,
    display: "inline-flex",
    alignItems: "center",
  }),
  rawSection: {
    padding: "8px 14px",
  },
  rawToggle: {
    width: "100%",
    background: "transparent",
    border: "none",
    color: HUD.muted,
    fontFamily: HUD.mono,
    fontSize: 11.5,
    display: "flex",
    justifyContent: "space-between",
    alignItems: "center",
    cursor: "pointer",
    padding: "2px 0",
  },
  rawGrid: {
    marginTop: 10,
    display: "grid",
    gridTemplateColumns: "repeat(auto-fit, minmax(260px, 1fr))",
    gap: 10,
  },
  rawBox: {
    background: "rgba(5,8,12,0.82)",
    border: "1px solid rgba(0,229,255,0.22)",
    borderRadius: 8,
    padding: 10,
    overflow: "hidden",
  },
  rawHead: (c: string) => ({
    fontFamily: HUD.mono,
    fontSize: 11,
    fontWeight: 700,
    color: c,
    marginBottom: 6,
  }),
  rawPre: {
    margin: 0,
    fontFamily: HUD.mono,
    fontSize: 10.5,
    color: HUD.text,
    maxHeight: 170,
    overflowY: "auto",
    whiteSpace: "pre-wrap",
    wordBreak: "break-word",
  },
};
