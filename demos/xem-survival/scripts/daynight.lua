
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
