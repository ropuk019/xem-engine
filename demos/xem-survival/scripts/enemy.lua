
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
