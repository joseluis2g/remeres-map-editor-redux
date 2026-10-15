-- @Title: Emulator example
-- @Author: RME Redux
-- @Version: 1.0.0
-- @Description: Small Canary-style server script exercised by the in-game emulator.
--
-- Loaded by the preview "Emulate" session from the sibling server-scripts/
-- directory. It only uses the emulator API subset: Action, TalkAction,
-- GlobalEvent, Game and Creature. Keep server scripts out of scripts/ so the
-- editor's Lua subsystem never lists them.

-- Using a pick (item id 2554) spawns a monster next to the player.
local pick = Action()
function pick.onUse(player, itemId, fromPosition, targetId, toPosition)
	Game.broadcastMessage("You used item " .. tostring(itemId) .. ".")
	local position = player:getPosition()
	Game.createMonster("Rat", Position(position.x + 1, position.y, position.z))
	return true
end
pick:id(2554)
pick:register()

-- Say "!where" to print your position in the console.
local where = TalkAction("!where")
function where.onSay(player, words, param)
	player:say("I am at " .. tostring(player:getPosition()))
	return true
end
where:register()

-- Every ten seconds, report the world time.
local heartbeat = GlobalEvent("heartbeat")
heartbeat:type("interval")
heartbeat:interval(10000)
function heartbeat.onThink()
	Game.broadcastMessage("Server tick " .. tostring(Game.getWorldTime()))
	return true
end
heartbeat:register()
