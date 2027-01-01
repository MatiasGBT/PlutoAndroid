
-- Size of each part of what is shown while playing, chosen in the display settings of the port.
-- tools/assets/wide.py adds this file to the scripts of the game.
--
-- The functions that draw a part say which one it is, and those that place, scale and write things
-- on the screen enlarge what belongs to it. Each part grows from the edge it is next to.
-- The sizes come in an option that only the editor of the game had: three bits for each part,
-- and one over them that says the runtime wrote it.
local PARTS = { "Health", "Call", "Cast", "Money", "Abilities", "Objectives", "Boss" }
local STEP = 0.25
local WRITTEN = 2 ^ 21

local packed = 0
local sizes = {}
local partOf = {}                                  -- by the id of the thing
local drawing = setmetatable( {}, { __mode = "k" } )  -- the part each thread is drawing

local function ReadSizes()
	local value = GetConfigOptionValue({ Name = "EditorGridSize" }) or 0
	value = value >= WRITTEN and value - WRITTEN or 0
	local changed = value ~= packed
	packed = value
	for i, part in ipairs( PARTS ) do
		sizes[part] = 1 + STEP * ( value % 8 )
		value = math.floor( value / 8 )
	end
	return changed
end

-- Where a point of a part goes. The bars at the bottom left push each other.
local function Place( part, x, y )
	local size = sizes[part]
	local fromX, fromY, moveX, moveY = 0, 0, 0, 0
	if part == "Call" then
		fromX, fromY = 10, ScreenHeight
	elseif part == "Health" then
		fromX, fromY = 10, ScreenHeight - 35
		moveY = -35 * ( sizes.Call - 1 )
	elseif part == "Cast" then
		fromX, fromY = 490, ScreenHeight - 35
		moveX, moveY = 480 * ( sizes.Health - 1 ), -35 * ( sizes.Call - 1 )
	elseif part == "Money" then
		fromX, fromY = ScreenWidth, ScreenHeight
	elseif part == "Abilities" then
		fromX, fromY = CombatUI.TraitUIStart - 50, ScreenCenterY - 40
	elseif part == "Objectives" then
		fromX = CombatUI.TraitUIStart - 50
		-- Once any of the two grows, they no longer fit one over the other.
		if size ~= 1 or sizes.Abilities ~= 1 then
			moveX = 180 * sizes.Abilities - 30 * size
		end
	elseif part == "Boss" then
		fromX = ScreenCenterX
	end
	return x and fromX + ( x - fromX ) * size + moveX, y and fromY + ( y - fromY ) * size + moveY
end

local function Copy( args )
	local copy = {}
	for key, value in pairs( args ) do
		copy[key] = value
	end
	return copy
end

local function Enlarged( args, size, names )
	local copy = Copy( args )
	for i, name in ipairs( names ) do
		if type( copy[name] ) == "number" then
			copy[name] = copy[name] * size
		end
	end
	return copy
end

local function SizeOf( args )
	local part = args ~= nil and args.Id ~= nil and partOf[args.Id]
	return part and sizes[part] or 1
end

local function Draws( part, names )
	for i, name in ipairs( names ) do
		local original = _G[name]
		_G[name] = function( ... )
			local thread = coroutine.running() or PARTS
			local before = drawing[thread]
			drawing[thread] = part
			local result = original( ... )
			drawing[thread] = before
			return result
		end
	end
end
Draws( "Health", { "ShowHealthUI", "RecreateLifePips", "AddLastStand" } )
Draws( "Call", { "ShowSuperMeter" } )
Draws( "Cast", { "ShowAmmoUI", "ShowGunUI", "StartAmmoReloadPresentation", "EndAmmoReloadPresentation",
	"ReloadPresentationStart" } )
Draws( "Money", { "ShowMoneyUI", "ShowRerollUI", "ShowResourceUI", "MoneyGainPresentation" } )
Draws( "Abilities", { "ShowTraitUI", "TraitUICreateComponent", "UpdateAdditionalTraitHint",
	"SortPriorityTraits" } )
Draws( "Objectives", { "CreateObjectiveUI" } )
Draws( "Boss", { "CreateBossHealthBar", "CreateBossRageMeter" } )

local setScale = SetScale
-- These take one thing or several, which may be of different parts.
local function Scales( name )
	local original = _G[name]
	_G[name] = function( args )
		if args.Ids == nil then
			return original( Enlarged( args, SizeOf( args ), { "Fraction" } ) )
		end
		for i, id in pairs( args.Ids ) do
			local one = Copy( args )
			one.Ids, one.Id = nil, id
			original( Enlarged( one, SizeOf( one ), { "Fraction" } ) )
		end
	end
end
Scales( "SetScale" )  -- not those of one axis, which multiply it

-- These images ignore the size of the thing they are on, and have the one written here.
local OWN_SIZE = { AmmoIndicatorIcon = 0.5, GunAmmoIndicatorIcon = 0.5, GunLaserIndicatorIcon = 0.5,
	SelfStoredAmmoIcon = 1, AmmoEmbeddedInEnemyIcon = 1, AmmoReloadFinishedFlare = 1,
	ResourceGainedHighlight = 1, NewObjectiveFlare = 1 }
for i, name in ipairs({ "SetAnimation", "CreateAnimation" }) do
	local original = _G[name]
	_G[name] = function( args )
		local size = OWN_SIZE[args.Name] and SizeOf({ Id = args.DestinationId }) or 1
		if size ~= 1 then
			args = Copy( args )
			args.Scale = ( args.Scale or OWN_SIZE[args.Name] ) * size
			if args.Scale == 1 then
				args.Scale = 1.01  -- 1 counts as not given
			end
		end
		return original( args )
	end
end

local function Belongs( id, part )
	partOf[id] = part
	if sizes[part] ~= 1 then
		setScale({ Id = id, Fraction = sizes[part], Duration = 0 })
	end
end

local spawnObstacle = SpawnObstacle
function SpawnObstacle( args )
	local part = drawing[coroutine.running() or PARTS]
	if part == nil or args.DestinationId ~= nil then
		return spawnObstacle( args )
	end
	args = Copy( args )
	args.OffsetX, args.OffsetY = Place( part, args.OffsetX, args.OffsetY )
	local id = spawnObstacle( args )
	Belongs( id, part )
	return id
end

-- The casts kept over the health bar say so, although the game does not use it.
local createScreenObstacle = CreateScreenObstacle
function CreateScreenObstacle( params )
	if params.DestinationId == nil or params.DestinationId ~= ScreenAnchors.HealthBack then
		return createScreenObstacle( params )
	end
	local thread = coroutine.running() or PARTS
	local before = drawing[thread]
	drawing[thread] = "Health"
	local id = createScreenObstacle( params )
	drawing[thread] = before
	return id
end

local attach = Attach
function Attach( args )
	local part = partOf[args.DestinationId]
	if part == nil then
		return attach( args )
	end
	if args.Id ~= nil and partOf[args.Id] == nil then
		Belongs( args.Id, part )
	end
	return attach( Enlarged( args, sizes[part], { "OffsetX", "OffsetY" } ) )
end

local teleport = Teleport
function Teleport( args )
	local part = args.Id ~= nil and partOf[args.Id]
	if part and args.DestinationId == nil and not args.UseCurrentLocation then
		args = Copy( args )
		args.OffsetX, args.OffsetY = Place( part, args.OffsetX, args.OffsetY )
	end
	return teleport( args )
end

local fadeObstacleIn = FadeObstacleIn
function FadeObstacleIn( args )
	return fadeObstacleIn( Enlarged( args, SizeOf( args ), { "Distance" } ) )
end

local TEXT = { "FontSize", "OffsetX", "OffsetY", "Width", "ShadowOffsetX", "ShadowOffsetY", "OutlineThickness" }  -- the images in it follow
for i, name in ipairs({ "CreateTextBox", "ModifyTextBox" }) do
	local original = _G[name]
	_G[name] = function( args )
		local size = SizeOf( args )
		if size ~= 1 then
			args = Enlarged( args, size, TEXT )
		end
		return original( args )
	end
end

local destroy = Destroy
function Destroy( args )
	if args.Id ~= nil then
		partOf[args.Id] = nil
	end
	for i, id in pairs( args.Ids or {} ) do
		partOf[id] = nil
	end
	return destroy( args )
end

-- A change is seen as soon as the menu closes, except for what is drawn once: objectives and bosses.
local function Redraw()
	if not ShowingCombatUI then
		return
	end
	-- DestroyCombatUI forgets these, but leaves them on the screen.
	local left = { ScreenAnchors.HealthRally, ScreenAnchors.BadgeId, ScreenAnchors.Shadow }
	for i, id in pairs( ScreenAnchors.SelfStoredAmmo or {} ) do
		table.insert( left, id )
	end
	DestroyCombatUI( nil, { IgnoreFlag = true } )
	Destroy({ Ids = left })
	ScreenAnchors.Shadow = nil
	ScreenAnchors.SelfStoredAmmo = nil
	ScreenAnchors.AmmoIndicatorUIReloads = nil
	ScreenAnchors.ResourceDeltaIds = {}
	ShowCombatUI()
end

-- The list of abilities draws them again, in their usual place and size: they are left like that
-- while it is open.
local listOpen = false
local function DrawAbilities( size )
	sizes.Abilities = size
	if ScreenAnchors.TraitBacking ~= nil then
		DestroyTraitUI()
		ShowTraitUI()
	end
end

local chosenSize = 1
local showAdvancedTooltipScreen = ShowAdvancedTooltipScreen
function ShowAdvancedTooltipScreen( args )
	if sizes.Abilities ~= 1 then
		listOpen, chosenSize = true, sizes.Abilities
		DrawAbilities( 1 )
	end
	return showAdvancedTooltipScreen( args )
end

local closeAdvancedTooltipScreen = CloseAdvancedTooltipScreen
function CloseAdvancedTooltipScreen()
	closeAdvancedTooltipScreen()
	if listOpen and ScreenAnchors.TraitTrayScreen == nil then
		listOpen = false
		DrawAbilities( chosenSize )
	end
end

local watch = 0
local function Watch()
	watch = watch + 1
	local mine = watch
	while mine == watch do
		if not listOpen and ReadSizes() then
			Redraw()
		end
		wait( 0.2, RoomThreadName )
	end
end

OnPreThingCreation
{
	function( triggerArgs )
		partOf, listOpen = {}, false
		ReadSizes()
	end
}

OnAnyLoad
{
	function( triggerArgs )
		thread( Watch )
	end
}
