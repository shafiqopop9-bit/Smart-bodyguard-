-- SmartBodyguard — GLUE 5 / 5★ Port native Luau mod
-- Auto-spawns 2 bodyguards, infinite health/ammo, attacks hostile enemies,
-- follows player on foot and rides as passenger in player's car.

local MAX_GUARDS = 2
local MODEL_NAME = "s_m_y_blackops_01"
local MODEL_HASH = joaat(MODEL_NAME)
local RIFLE = joaat("WEAPON_CARBINE_RIFLE")
local PISTOL = joaat("WEAPON_PISTOL")

local guards = {}
local autoRespawn = true
local carPassenger = true
local guardsInvincible = true

local function dist3(a, b)
    local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function isGuard(p)
    for _, g in ipairs(guards) do
        if g == p then return true end
    end
    return false
end

-- Request model once
streaming.requestModel(MODEL_HASH)
local tries = 0
while not streaming.hasModelLoaded(MODEL_HASH) and tries < 100 do
    wait(10)
    tries += 1
end

local function spawnGuard(slot)
    local me = player.playerPedId()
    if not me then return nil end

    local pos = entity.getEntityCoords(me, true)
    local heading = entity.getEntityHeading(me)
    local ox = slot == 0 and 1.5 or -1.5
    local spawnPos = entity.getOffsetFromEntityInWorldCoords(me, ox, -1.5, 0.0)

    local guard = ped.createPed(
        4, MODEL_HASH,
        spawnPos.x, spawnPos.y, spawnPos.z,
        heading, false, true
    )
    if not guard then return nil end

    ped.setPedMaxHealth(guard, 10000)
    entity.setEntityHealth(guard, 10000)
    ped.setPedArmour(guard, 500)

    if guardsInvincible then
        entity.setEntityInvincible(guard, true)
        entity.setEntityProofs(guard, true, true, true, false, true, true, true, true)
    end

    ped.setCanAttackFriendly(guard, false, false)
    local rel = ped.getPedRelationshipGroupHash(me)
    if rel ~= 0 then
        ped.setPedRelationshipGroupHash(guard, rel)
    end

    local group = player.getPlayerGroup(player.playerId())
    ped.setPedAsGroupMember(guard, group)
    ped.setPedNeverLeavesGroup(guard, true)
    ped.setGroupSeparationRange(group, 500.0)

    ped.setPedCombatAttributes(guard, 46, true) -- AlwaysFight
    ped.setPedCombatAttributes(guard, 5, true)  -- Armed when unarmed
    ped.setPedCombatAttributes(guard, 1, true)  -- CanUseVehicles
    ped.setPedCombatAttributes(guard, 2, true)  -- Drive-by
    ped.setPedCombatAbility(guard, 2)
    ped.setPedCombatMovement(guard, 2)
    ped.setPedCombatRange(guard, 2)
    ped.setPedSeeingRange(guard, 100.0)
    ped.setPedHearingRange(guard, 100.0)
    ped.setPedAccuracy(guard, 100)
    ped.setPedFleeAttributes(guard, 0, false)
    ped.setPedSuffersCriticalHits(guard, false)
    ped.setPedDiesWhenInjured(guard, false)
    ped.setPedStayInVehicleWhenJacked(guard, true)
    ped.setPedCanBeDraggedOut(guard, false)
    ped.setBlockingOfNonTemporaryEvents(guard, false)

    ped.giveWeaponToPed(guard, RIFLE, 9999, false, true)
    ped.giveWeaponToPed(guard, PISTOL, 9999, false, false)
    ped.setPedInfiniteAmmoClip(guard, true)
    ped.setPedInfiniteAmmo(guard, true, RIFLE)
    ped.setPedInfiniteAmmo(guard, true, PISTOL)
    ped.setCurrentPedWeapon(guard, RIFLE, true)

    return guard
end

-- Menu
local menu = ui.menu("Smart Bodyguard", "Guards that follow, fight and ride with you")

menu:button("Spawn Bodyguards", { action = "Spawn" }, function()
    for i = 1, MAX_GUARDS do
        local g = guards[i]
        if not g or not entity.doesEntityExist(g) or ped.isPedDeadOrDying(g, true) then
            guards[i] = spawnGuard(i - 1)
        end
    end
end)

menu:button("Clear Bodyguards", { action = "Clear" }, function()
    for i, g in ipairs(guards) do
        if g and entity.doesEntityExist(g) then
            entity.setEntityAsMissionEntity(g, true, true)
            ped.deletePed(g)
        end
        guards[i] = nil
    end
    autoRespawn = false
end)

menu:toggle("Auto-Respawn", true, function(on)
    autoRespawn = on
end)

menu:toggle("Car Passenger", true, function(on)
    carPassenger = on
end)

menu:toggle("Invincible Guards", true, function(on)
    guardsInvincible = on
    for _, g in ipairs(guards) do
        if g and entity.doesEntityExist(g) then
            entity.setEntityInvincible(g, on)
        end
    end
end)

-- Initial spawn
guards[1] = spawnGuard(0)
guards[2] = spawnGuard(1)

-- Main loop
while true do
    wait(250)

    local me = player.playerPedId()
    if not me then
        continue
    end

    local playerPos = entity.getEntityCoords(me, true)
    local playerInVeh = ped.isPedInAnyVehicle(me, false)
    local playerVehicle = playerInVeh and vehicle.getVehiclePedIsIn(me, false) or nil
    local group = player.getPlayerGroup(player.playerId())

    for i = 1, MAX_GUARDS do
        local guard = guards[i]

        if not guard or not entity.doesEntityExist(guard) or ped.isPedDeadOrDying(guard, true) then
            if autoRespawn then
                guards[i] = spawnGuard(i - 1)
            end
        else
            if guardsInvincible then
                entity.setEntityHealth(guard, 10000)
                entity.setEntityInvincible(guard, true)
            end

            ped.setPedAsGroupMember(guard, group)

            local guardPos = entity.getEntityCoords(guard, true)
            local dPlayer = dist3(guardPos, playerPos)

            -- Car riding
            if carPassenger and playerInVeh and playerVehicle then
                local guardInVeh = ped.isPedInAnyVehicle(guard, false)
                if not guardInVeh then
                    if dPlayer <= 25.0 then
                        ped.taskEnterVehicle(guard, playerVehicle, -1, -2, 2.0, 1, 0)
                    elseif dPlayer < 100.0 then
                        for seat = 0, 2 do
                            if vehicle.isVehicleSeatFree(playerVehicle, seat, false) then
                                ped.setPedIntoVehicle(guard, playerVehicle, seat)
                                break
                            end
                        end
                    end
                end
            else
                local guardInVeh = ped.isPedInAnyVehicle(guard, false)
                if guardInVeh and dPlayer > 25.0 then
                    local gVeh = vehicle.getVehiclePedIsIn(guard, false)
                    if gVeh then
                        ped.taskLeaveVehicle(guard, gVeh, 0)
                    end
                end
            end

            -- Attack hostile enemies only
            local nearby = world.peds({ near = playerPos, radius = 60, max = 16 })
            for _, p in ipairs(nearby) do
                if p ~= me and p ~= guard and not isGuard(p) and not ped.isPedDeadOrDying(p, true) then
                    local pPos = entity.getEntityCoords(p, true)
                    local d = dist3(pPos, playerPos)
                    if d <= 60.0 then
                        local rel = ped.getRelationshipBetweenPeds(p, me)
                        local hostile =
                            rel >= 4
                            or ped.isPedInCombat(p, me)
                            or ped.isPedInCombat(p, guard)
                            or (ped.isPedShooting(p) and d < 40.0)
                            or entity.hasEntityBeenDamagedByEntity(me, p, true)

                        if hostile and not ped.isPedInCombat(guard, p) then
                            ped.taskCombatPed(guard, p, 0, 16)
                        end
                    end
                end
            end
        end
    end
end
