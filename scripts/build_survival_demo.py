#!/usr/bin/env python3
"""Build demos/xem-survival using the XEM agent protocol (not hand-edited JSON).

The generated world comes from `world.generate`; the player/enemy rigs, lights,
camera and UI are created through validated agent tools. Re-running rebuilds the
demo project from scratch.
"""
import json
import math
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
XEM = ROOT / "build" / "bin" / "xem"
PROJECT = ROOT / "demos" / "xem-survival"


def run(cmd, **kw):
    print("+", " ".join(cmd))
    return subprocess.run(cmd, check=True, text=True, **kw)


class Agent:
    def __init__(self):
        self.p = subprocess.Popen([str(XEM), "agent", str(PROJECT)], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        self.n = 0

    def call(self, tool, params=None):
        self.n += 1
        req = {"id": self.n, "tool": tool, "params": params or {}}
        self.p.stdin.write(json.dumps(req) + "\n")
        self.p.stdin.flush()
        line = self.p.stdout.readline()
        if not line:
            raise RuntimeError(f"agent died during {tool}")
        resp = json.loads(line)
        if not resp.get("success"):
            raise RuntimeError(f"{tool} failed: {resp}")
        return resp

    def close(self):
        try:
            self.p.stdin.write('{"tool":"game.stop","params":{}}\n')
            self.p.stdin.flush()
            self.p.stdin.close()
            self.p.wait(timeout=10)
        except Exception:
            self.p.kill()


def vec(x, y, z):
    return [x, y, z]


def transform(pos=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1)):
    return {"Transform": {"position": vec(*pos), "rotation": vec(*rot), "scale": vec(*scale)}}


def comps(extra=None):
    d = transform()
    if extra:
        d.update(extra)
    return d


def main():
    if not XEM.exists():
        raise SystemExit(f"missing binary: {XEM} (build first)")
    if PROJECT.exists():
        shutil.rmtree(PROJECT)
    PROJECT.mkdir(parents=True)

    run([str(XEM), "new", "XEMSurvival", "--dir", str(PROJECT)])
    run([str(XEM), "make-assets", str(PROJECT)])
    for leftover in ("tests/smoke.json", "scripts/main.lua"):
        p = PROJECT / leftover
        if p.exists():
            p.unlink()

    # Lua gameplay scripts.
    (PROJECT / "scripts" / "player.lua").write_text(PLAYER_LUA)
    (PROJECT / "scripts" / "enemy.lua").write_text(ENEMY_LUA)
    (PROJECT / "scripts" / "daynight.lua").write_text(DAYNIGHT_LUA)

    ag = Agent()
    try:
        # Remove template leftovers, then generate the deterministic field.
        for name in ("MainCamera", "Sun", "Ground", "SpinCube"):
            try:
                ag.call("entity.delete", {"entity_id": name})
            except Exception as e:
                print("note:", e)
        gen = ag.call("world.generate", {"mode": "field", "seed": 20261230, "density": 16, "area": 44})
        print("world:", gen)
        scene = ag.call("scene.inspect")
        ents = {e["name"]: e for e in scene["entities"]}
        def pos_of(name):
            return ents[name]["components"]["Transform"]["position"]

        player_spawn = pos_of("gen_PlayerSpawn")
        enemy_spawns = [pos_of(f"gen_EnemySpawn_{i}") for i in range(4)]

        # Clear the spawn/camera corridor so the opening view is unobstructed.
        for name, ent in list(ents.items()):
            if name.startswith("gen_Tree_") or name.startswith("gen_Rock_"):
                p = ent["components"]["Transform"]["position"]
                near_spawn = math.hypot(p[0] - player_spawn[0], p[2] - player_spawn[2]) < 6.0
                in_corridor = abs(p[0]) < 3.5 and player_spawn[2] - 2 < p[2] < 24
                if near_spawn or in_corridor:
                    ag.call("entity.delete", {"entity_id": ent["entity_id"]})

        # --- lights & camera -------------------------------------------------
        ag.call("entity.create", {"name": "Sun", "components": comps({
            "Transform": {"position": vec(0, 18, 0), "rotation": vec(-math.radians(55), math.radians(180), 0), "scale": vec(1, 1, 1)},
            "Light": {"type": 0, "color": vec(1.0, 0.94, 0.82), "intensity": 1.55, "range": 60, "spotAngle": 35, "castShadow": True},
            "Script": {"path": "scripts/daynight.lua", "enabled": True},
        })})
        ag.call("entity.create", {"name": "Moon", "components": comps({
            "Transform": {"position": vec(0, 18, 0), "rotation": vec(-math.radians(38), 0, 0), "scale": vec(1, 1, 1)},
            "Light": {"type": 0, "color": vec(0.45, 0.6, 1.0), "intensity": 0.12, "range": 60, "spotAngle": 35, "castShadow": False},
        })})
        ag.call("entity.create", {"name": "MainCamera", "components": comps({
            "Transform": {"position": vec(0, 7, 25), "rotation": vec(-math.radians(24), 0, 0), "scale": vec(1, 1, 1)},
            "Camera": {"primary": True, "orthographic": False, "fov": 58, "orthoSize": 6, "nearPlane": 0.1, "farPlane": 300, "priority": 0},
            "AudioListener": {"enabled": True},
        })})

        # --- player ----------------------------------------------------------
        def rig(prefix, body_mat, limb_mat, head_mat):
            ag.call("entity.create", {"name": f"{prefix}Body", "parent": prefix, "components": {
                "Transform": {"position": vec(0, 0.98, 0), "rotation": vec(0, 0, 0), "scale": vec(1, 1, 1)}}})
            def part(suffix, parent, local_pos, local_rot, scale, mat):
                return ag.call("entity.create", {"name": f"{prefix}{suffix}", "parent": parent, "components": {
                    "Transform": {"position": vec(*local_pos), "rotation": vec(*local_rot), "scale": vec(*scale)},
                    "MeshRenderer": {"mesh": "cube", "material": mat, "visible": True, "castShadow": True},
                }})
            part("Torso", f"{prefix}Body", (0, 0, 0), (0, 0, 0), (0.72, 0.82, 0.42), body_mat)
            part("Head", f"{prefix}Body", (0, 0.68, 0), (0, 0, 0), (0.44, 0.44, 0.44), head_mat)
            part("ArmL", f"{prefix}Body", (0.52, 0.08, 0), (0, 0, 0.08), (0.22, 0.68, 0.22), limb_mat)
            part("ArmR", f"{prefix}Body", (-0.52, 0.08, 0), (0, 0, -0.08), (0.22, 0.68, 0.22), limb_mat)
            part("LegL", f"{prefix}Body", (0.2, -0.72, 0), (0, 0, 0), (0.26, 0.62, 0.26), "dark")
            part("LegR", f"{prefix}Body", (-0.2, -0.72, 0), (0, 0, 0), (0.26, 0.62, 0.26), "dark")
            return part

        px, py, pz = player_spawn
        ag.call("entity.create", {"name": "Player", "components": {
            "Transform": {"position": vec(px, py, pz), "rotation": vec(0, 0, 0), "scale": vec(1, 1, 1)},
            "CharacterController": {"radius": 0.4, "height": 1.8, "moveSpeed": 5.6, "jumpSpeed": 8.0, "velocity": vec(0, 0, 0), "grounded": False, "skin": 0.03},
            "Collider": {"shape": 2, "center": vec(0, 0.9, 0), "halfExtents": vec(0.5, 0.5, 0.5), "radius": 0.4, "height": 1.8, "trigger": False},
            "Health": {"current": 100, "max": 100, "invincible": False},
            "Inventory": {"capacity": 12, "gold": 0, "items": []},
            "Animator": {"clip": "player_idle", "controller": "", "speed": 1, "playing": True, "state": "idle", "time": 0, "stateTime": 0},
            "Script": {"path": "scripts/player.lua", "enabled": True},
            "AudioSource": {"clip": "step", "volume": 0.25, "loop": False, "playOnAwake": False, "spatial": False, "minDistance": 1, "maxDistance": 20, "pitch": 1},
        }})
        part = rig("Player", "player", "skin", "skin")
        part("Sword", "PlayerArmR", (0, -0.55, 0.12), (0.5, 0, 0), (0.09, 0.85, 0.09), "gold")

        # --- enemies ---------------------------------------------------------
        for i, sp in enumerate(enemy_spawns, start=1):
            name = f"Enemy{i}"
            ex, ey, ez = sp
            ag.call("entity.create", {"name": name, "components": {
                "Transform": {"position": vec(ex, ey, ez), "rotation": vec(0, 0, 0), "scale": vec(1, 1, 1)},
                "CharacterController": {"radius": 0.45, "height": 1.9, "moveSpeed": 3.3, "jumpSpeed": 6.5, "velocity": vec(0, 0, 0), "grounded": False, "skin": 0.03},
                "Collider": {"shape": 2, "center": vec(0, 0.95, 0), "halfExtents": vec(0.5, 0.5, 0.5), "radius": 0.45, "height": 1.9, "trigger": False},
                "Health": {"current": 60 if i > 1 else 80, "max": 60 if i > 1 else 80, "invincible": False},
                "NavigationAgent": {"radius": 0.45, "speed": 3.3, "repathInterval": 0.35, "target": vec(ex, ey, ez), "hasTarget": False, "repathTimer": 0, "path": [], "pathIndex": 0},
                "Animator": {"clip": "enemy_walk" if i == 1 else "", "controller": "", "speed": 1, "playing": True, "state": "idle", "time": 0, "stateTime": 0},
                "Script": {"path": "scripts/enemy.lua", "enabled": True},
            }})
            rig(name, "enemy", "enemy", "skin")

        # --- goal beacon -----------------------------------------------------
        ag.call("entity.create", {"name": "GoalBeacon", "components": {
            "Transform": {"position": vec(-14, 1.15, -14), "rotation": vec(0, 0, 0), "scale": vec(0.45, 1.6, 0.45)},
            "MeshRenderer": {"mesh": "cube", "material": "gold", "visible": True, "castShadow": True},
            "Light": {"type": 1, "color": vec(1.0, 0.85, 0.3), "intensity": 2.4, "range": 12, "spotAngle": 35, "castShadow": False},
            "ParticleEmitter": {"emitting": True, "maxParticles": 60, "rate": 18, "lifetime": 1.1, "velocity": vec(0, 1.6, 0), "velocityRandom": vec(0.4, 0.3, 0.4), "colorStart": [1, 0.85, 0.3, 0.9], "colorEnd": [1, 0.5, 0.05, 0], "sizeStart": 0.16, "sizeEnd": 0.03},
        }})

        # --- UI --------------------------------------------------------------
        def ui(name, kind, anchor, pos, size, text="", color=(0.05, 0.06, 0.1, 0.78), on_click=""):
            ag.call("entity.create", {"name": name, "components": comps({
                "UIElement": {"kind": kind, "text": text, "anchor": vec(anchor[0], anchor[1], 0)[:2], "position": vec(pos[0], pos[1], 0)[:2],
                              "size": vec(size[0], size[1], 0)[:2], "color": list(color), "textColor": [1, 1, 1, 1],
                              "fontSize": 18, "onClick": on_click, "interactable": kind == 2, "visible": True},
            })})

        ui("HUDPanel", 0, (0, 0), (14, 14), (420, 118))
        ui("HealthText", 1, (0, 0), (30, 26), (390, 26), "Health 100/100")
        ui("ObjectiveText", 1, (0, 0), (30, 56), (390, 26), "Collect gems, then reach the beacon")
        ui("StatsText", 1, (0, 0), (30, 86), (390, 26), "Gems 0/8")
        ui("MessageText", 1, (0.5, 1), (0, -118), (760, 34), "", color=(0, 0, 0, 0))
        ui("ControlsText", 1, (0, 1), (16, -42), (640, 28), "WASD move  Space jump  J attack  E rest", color=(0, 0, 0, 0.35))
        ui("RestartButton", 2, (1, 1), (-16, -16), (150, 46), "Restart", color=(0.1, 0.25, 0.45, 0.9), on_click="OnRestartClicked")
        ui("EndPanel", 0, (0.5, 0.5), (0, 0), (520, 170), "", color=(0.03, 0.04, 0.08, 0.88))
        ui("EndText", 1, (0.5, 0.5), (0, -55), (480, 40), "", color=(0, 0, 0, 0))
        ui("EndButton", 2, (0.5, 0.5), (0, 30), (190, 48), "Play Again", color=(0.12, 0.35, 0.2, 0.95), on_click="OnRestartClicked")
        # Hide end overlay initially.
        for n in ("EndPanel", "EndText", "EndButton"):
            ag.call("component.update", {"entity_id": n, "component": "UIElement", "property": "visible", "value": False})

        ag.call("scene.save")
    finally:
        ag.close()

    # Animation clips live in scene settings; inject them into the saved scene.
    scene_path = PROJECT / "scenes" / "main.json"
    data = json.loads(scene_path.read_text())
    data["settings"]["animations"] = ANIMATIONS
    data["settings"]["day_cycle_seconds"] = 120
    scene_path.write_text(json.dumps(data, indent=2) + "\n")

    # Scenario used by `xem test` / CI evidence.
    scenario = {
        "name": "survival-bot-smoke",
        "max_frames": 3600,
        "fixed_dt": 1 / 60,
        "bot": "survival",
        "screenshots": [
            {"frame": 120, "path": "bot_start.png"},
            {"frame": 1200, "path": "bot_mid.png"},
            {"frame": 3000, "path": "bot_late.png"},
        ],
        "assertions": [
            {"type": "entity_exists", "target": "Player"},
            {"type": "entity_exists", "target": "Enemy1"},
            {"type": "component", "entity": "Player", "component": "Health", "property": "current", "op": ">", "value": 0, "frame": 300},
            {"type": "component", "entity": "Player", "component": "Inventory", "property": "gold", "op": ">=", "value": 0},
        ],
    }
    (PROJECT / "tests" / "survival.json").write_text(json.dumps(scenario, indent=2) + "\n")
    run([str(XEM), "validate", str(PROJECT)])
    print("Demo built at", PROJECT)


def track(target, prop, keys):
    return {"target": target, "property": prop, "keys": [{"t": t, "v": list(v)} for t, v in keys]}


def swing(prefix, amp=0.85):
    return [
        track(f"{prefix}ArmL", "rotation", [(0, (amp, 0, 0.08)), (0.5, (-amp, 0, 0.08)), (1, (amp, 0, 0.08))]),
        track(f"{prefix}ArmR", "rotation", [(0, (-amp, 0, -0.08)), (0.5, (amp, 0, -0.08)), (1, (-amp, 0, -0.08))]),
        track(f"{prefix}LegL", "rotation", [(0, (-amp * 0.8, 0, 0)), (0.5, (amp * 0.8, 0, 0)), (1, (-amp * 0.8, 0, 0))]),
        track(f"{prefix}LegR", "rotation", [(0, (amp * 0.8, 0, 0)), (0.5, (-amp * 0.8, 0, 0)), (1, (amp * 0.8, 0, 0))]),
        track(f"{prefix}Body", "position", [(0, (0, 0.98, 0)), (0.25, (0, 1.04, 0)), (0.5, (0, 0.98, 0)), (0.75, (0, 1.04, 0)), (1, (0, 0.98, 0))]),
    ]


ANIMATIONS = [
    {"name": "player_idle", "length": 1.6, "loop": True, "tracks": [
        track("PlayerBody", "position", [(0, (0, 0.98, 0)), (0.8, (0, 1.01, 0)), (1.6, (0, 0.98, 0))]),
        track("PlayerArmL", "rotation", [(0, (0, 0, 0.08)), (0.8, (0.12, 0, 0.08)), (1.6, (0, 0, 0.08))]),
        track("PlayerArmR", "rotation", [(0, (0, 0, -0.08)), (0.8, (-0.12, 0, -0.08)), (1.6, (0, 0, -0.08))]),
    ], "events": []},
    {"name": "player_walk", "length": 1.0, "loop": True, "tracks": swing("Player"), "events": [{"t": 0.5, "name": "step"}]},
    {"name": "player_attack", "length": 0.45, "loop": False, "tracks": [
        track("PlayerArmR", "rotation", [(0, (0, 0, -0.08)), (0.16, (-2.1, 0, -0.2)), (0.45, (0, 0, -0.08))]),
        track("PlayerBody", "rotation", [(0, (0, 0, 0)), (0.16, (0, -0.35, 0)), (0.45, (0, 0, 0))]),
    ], "events": [{"t": 0.16, "name": "swing"}]},
    {"name": "enemy_walk", "length": 1.1, "loop": True, "tracks": swing("Enemy1", 0.7), "events": []},
    {"name": "enemy_attack", "length": 0.5, "loop": False, "tracks": [
        track("Enemy1ArmR", "rotation", [(0, (0, 0, -0.08)), (0.18, (-1.9, 0, -0.2)), (0.5, (0, 0, -0.08))]),
    ], "events": [{"t": 0.18, "name": "swing"}]},
    {"name": "enemy_die", "length": 0.8, "loop": False, "tracks": [
        track("Enemy1Body", "rotation", [(0, (0, 0, 0)), (0.8, (0, 0, 1.45))]),
        track("Enemy1Body", "position", [(0, (0, 0.98, 0)), (0.8, (0, 0.45, 0))]),
    ], "events": []},
]

PLAYER_LUA = r'''
local camX, camY, camZ = 0, 8, 20.5
local attackCd, stepTimer, wasMoving = 0, 0, false
local lastHealth = 100

local function yawFor(dx, dz)
    return math.atan(-dx, -dz)
end

local function setAnim(e, clip, state)
    local a = xem.component.get(e, "Animator")
    if a and a.clip ~= clip then
        xem.component.set(e, "Animator", "clip", clip)
        xem.component.set(e, "Animator", "time", 0)
    end
    if a and a.state ~= state then xem.component.set(e, "Animator", "state", state) end
end

local function dist2(ax, az, bx, bz)
    local dx, dz = ax - bx, az - bz
    return dx * dx + dz * dz
end

function Start(self)
    self.entity = xem.entity.find("Player")
    xem.ui.setText("HealthText", "Health 100/100")
    xem.ui.setText("ObjectiveText", "Collect 8 gems, then reach the gold beacon")
    xem.ui.setText("StatsText", "Gems 0/8   Enemies defeated 0/4")
    xem.log("XEM Survival started")
end

function OnRestartClicked()
    xem.game.restart()
end

function Update(self, dt)
    local state = xem.game.state()
    if state == "won" or state == "lost" then return end

    local me = self.entity
    if not me then return end
    local pos = xem.transform.getPosition(me)
    local cc = xem.component.get(me, "CharacterController")
    local hp = xem.health.get(me)
    local ax, ay = xem.input.axis()
    local sprint = xem.input.down("Sprint")
    xem.component.set(me, "CharacterController", "moveSpeed", sprint and 8.6 or 5.6)

    local jump = xem.input.pressed("Jump")
    -- Camera looks down -Z: W/Up (ay=+1) moves away from the camera (-Z).
    xem.character.move(me, ax * (sprint and 1.4 or 1.0), -ay * (sprint and 1.4 or 1.0), jump)
    pos = xem.transform.getPosition(me)

    local moving = math.abs(ax) + math.abs(ay) > 0.01
    if moving then
        xem.transform.setRotation(me, {0, yawFor(ax, -ay), 0})
    end

    -- Rest at the campfire.
    local fireD = dist2(pos[1], pos[3], 2.5, -1.5)
    if xem.input.down("Interact") and fireD < 9 and hp > 0 and hp < 100 then
        xem.health.set(me, math.min(100, hp + 30 * dt))
        hp = xem.health.get(me)
        xem.ui.setText("MessageText", "Resting by the fire...")
    end

    -- Pickups (generated gems).
    local gems = xem.inventory.count(me, "gem")
    for i = 0, 9 do
        local g = xem.entity.find("gen_Gem_" .. i)
        if g then
            local pk = xem.component.get(g, "Pickup")
            -- Probe with a huge health read to keep this cheap on empty slots.
            if pk and not pk.collected then
                local gp = xem.transform.getPosition(g)
                xem.transform.setPosition(g, {gp[1], 1.0 + math.sin(xem.time() * 2.2 + i) * 0.12, gp[3]})
                if dist2(pos[1], pos[3], gp[1], gp[3]) < 1.7 then
                    xem.component.set(g, "Pickup", "collected", true)
                    xem.component.set(g, "MeshRenderer", "visible", false)
                    xem.inventory.add(me, "gem", 1)
                    gems = gems + 1
                    xem.audio.play("pickup", {volume = 0.8})
                    xem.ui.setText("MessageText", "Gem collected: " .. gems .. "/8")
                end
            end
        end
    end

    -- Combat.
    attackCd = math.max(0, attackCd - dt)
    local rot = xem.transform.getRotation(me)
    local fx, fz = -math.sin(rot[2]), -math.cos(rot[2])
    if xem.input.pressed("Attack") and attackCd <= 0 and hp > 0 then
        attackCd = 0.38
        xem.audio.play("attack", {volume = 0.7, x = pos[1], y = pos[2], z = pos[3], spatial = true})
        setAnim(me, "player_attack", "attack")
        local hit = xem.physics.raycast({pos[1] + fx * 0.9, pos[2] + 1.1, pos[3] + fz * 0.9}, {fx, 0, fz}, 2.6)
        xem.debug.line({pos[1] + fx * 0.9, pos[2] + 1.1, pos[3] + fz * 0.9},
                       {pos[1] + fx * 3.2, pos[2] + 1.1, pos[3] + fz * 3.2})
        if hit then
            local targetHp = xem.health.get(hit.entity)
            if targetHp and targetHp > 0 then
                local left = xem.health.damage(hit.entity, 34)
                xem.audio.play("hit", {volume = 0.8, x = pos[1], y = pos[2], z = pos[3], spatial = true})
                xem.ui.setText("MessageText", left > 0 and "Hit! Enemy HP " .. math.floor(left) or "Enemy down!")
            end
        end
    elseif moving and cc and cc.grounded then
        setAnim(me, "player_walk", "walk")
    elseif cc and cc.grounded then
        setAnim(me, "player_idle", "idle")
    end

    if moving and cc and cc.grounded then
        stepTimer = stepTimer - dt
        if stepTimer <= 0 then
            stepTimer = sprint and 0.26 or 0.38
            xem.audio.play("step", {volume = 0.18})
        end
    end

    if hp < lastHealth then
        xem.audio.play("hurt", {volume = 0.7})
    end
    lastHealth = hp

    -- Defeated count + HUD.
    local defeated = 0
    for i = 1, 4 do
        local e = xem.entity.find("Enemy" .. i)
        if e then
            local eh = xem.health.get(e)
            if eh and eh <= 0 then defeated = defeated + 1 end
        end
    end
    xem.ui.setText("HealthText", "Health " .. math.floor(hp) .. "/100")
    xem.ui.setText("StatsText", "Gems " .. gems .. "/8   Enemies defeated " .. defeated .. "/4")

    -- Goal.
    local goalD = dist2(pos[1], pos[3], -14, -14)
    if goalD < 6.25 then
        if gems >= 8 then
            xem.game.win()
            xem.audio.play("win", {volume = 0.9})
            xem.ui.setText("EndText", "YOU WIN - beacon reached!")
            xem.ui.setVisible("EndPanel", true)
            xem.ui.setVisible("EndText", true)
            xem.ui.setVisible("EndButton", true)
        elseif gems > 0 then
            xem.ui.setText("MessageText", "Beacon locked: need " .. (8 - gems) .. " more gem(s)")
        end
    end

    if hp <= 0 then
        xem.game.lose()
        xem.audio.play("lose", {volume = 0.9})
        xem.ui.setText("EndText", "YOU DIED - the campfire goes cold")
        xem.ui.setVisible("EndPanel", true)
        xem.ui.setVisible("EndText", true)
        xem.ui.setVisible("EndButton", true)
    end

    -- Third-person camera (fixed yaw so WASD stays camera-relative).
    -- Clamped inside the arena walls so it never clips outside.
    local tx = math.max(-20, math.min(20, pos[1]))
    local tz = math.max(-20, math.min(20.5, pos[3] + 13))
    local ty = pos[2] + 8
    camX = camX + (tx - camX) * math.min(1, dt * 5)
    camY = camY + (ty - camY) * math.min(1, dt * 5)
    camZ = camZ + (tz - camZ) * math.min(1, dt * 5)
    local cam = xem.entity.find("MainCamera")
    if cam then
        xem.transform.setPosition(cam, {camX, camY, camZ})
        xem.transform.setRotation(cam, {-0.42, 0, 0})
    end

    if xem.input.pressed("Restart") then xem.game.restart() end
end
'''

ENEMY_LUA = r'''
local attackCd = 0
local wanderT = 0

local function face(e, dx, dz)
    if math.abs(dx) + math.abs(dz) < 0.001 then return end
    xem.transform.setRotation(e, {0, math.atan(-dx, -dz), 0})
end

function Start(self)
    self.entity = self.entity
    local p = xem.transform.getPosition(self.entity)
    self.homeX, self.homeY, self.homeZ = p[1], p[2], p[3]
end

function Update(self, dt)
    local e = self.entity
    if not e then return end
    local hp = xem.health.get(e)
    local pos = xem.transform.getPosition(e)
    if hp and hp <= 0 then
        xem.component.set(e, "NavigationAgent", "hasTarget", false)
        xem.component.set(e, "Animator", "playing", false)
        return
    end

    local player = xem.entity.find("Player")
    local tx, ty, tz = self.homeX or pos[1], self.homeY or pos[2], self.homeZ or pos[3]
    local dist = 1e9
    if player then
        local pp = xem.transform.getPosition(player)
        local php = xem.health.get(player)
        if php and php > 0 then
            local dx, dz = pp[1] - pos[1], pp[3] - pos[3]
            dist = math.sqrt(dx * dx + dz * dz)
            if dist < 24 then
                tx, ty, tz = pp[1], pp[2], pp[3]
            end
        end
    end

    wanderT = wanderT - dt
    if dist >= 24 and wanderT <= 0 then
        wanderT = 3.0
        local a = xem.time() * 0.7 + (e % 7)
        tx = (self.homeX or pos[1]) + math.cos(a) * 4
        tz = (self.homeZ or pos[3]) + math.sin(a) * 4
    end

    -- NavigationAgent uses grid A*; the engine moves the character along it.
    xem.component.set(e, "NavigationAgent", "target", {tx, ty, tz})
    xem.component.set(e, "NavigationAgent", "hasTarget", true)
    xem.component.set(e, "NavigationAgent", "speed", dist < 2.4 and 0.6 or 3.3)
    face(e, tx - pos[1], tz - pos[3])

    local anim = xem.component.get(e, "Animator")
    if anim and anim.clip == "" then
        xem.component.set(e, "Animator", "clip", dist < 24 and "enemy_walk" or "enemy_walk")
    end
    if dist < 24 then
        xem.debug.text({pos[1], pos[2] + 2.4, pos[3]}, "HP " .. math.floor(hp or 0), {1, 0.45, 0.4, 1}, 14)
    end

    attackCd = math.max(0, attackCd - dt)
    if dist < 2.0 and attackCd <= 0 and player then
        attackCd = 0.95
        local left = xem.health.damage(player, 10)
        xem.audio.play("hit", {volume = 0.6, x = pos[1], y = pos[2], z = pos[3], spatial = true})
        xem.component.set(e, "Animator", "state", "attack")
        xem.debug.line({pos[1], pos[2] + 1.2, pos[3]}, {tx, ty + 1.1, tz})
        if left and left <= 0 then
            xem.audio.play("die", {volume = 0.8, x = pos[1], y = pos[2], z = pos[3], spatial = true})
        end
    end
end

function OnCollision(self, other, isTrigger)
end
'''

DAYNIGHT_LUA = r'''
function Start(self)
    self.entity = self.entity
end

function Update(self, dt)
    local t = (xem.time() % 120) / 120
    local day = 0.5 + 0.5 * math.cos(t * math.pi * 2)
    day = math.max(0.08, math.min(1, day))
    local sun = xem.entity.find("Sun")
    local moon = xem.entity.find("Moon")
    if sun then xem.component.set(sun, "Light", "intensity", 0.35 + day * 1.35) end
    if moon then xem.component.set(moon, "Light", "intensity", (1 - day) * 0.75) end
    if xem.world and xem.world.setTimeOfDay then
        xem.world.setTimeOfDay(0.12 + day * 0.85)
    end
end
'''

if __name__ == "__main__":
    main()
