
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
