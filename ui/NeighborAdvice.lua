--#-package:5cbef76b# -- package signature, which makes the game run this script after its own advice scripts

-----------------------------------------------------------------------------------------
-- Advice for SC4MP: an advisor tells the player when a neighbouring mayor has connected a network to their city, or made or cancelled a
-- deal with it, while it's open or since it was last saved.
-- The DLL sets the globals below, then pushes the event for the advisor, with the connection's location as the event's subject.
-- Each advisor has its own networks, since the game may fill in the text of all three after the DLL has pushed them.
--
--    sc4mp_neighbor_mayor                    -- eg. "Ann"
--    sc4mp_neighbor_city                     -- eg. "Alpha"
--    sc4mp_neighbor_transportation_networks  -- eg. "a road", or "2 roads and a rail" (from launchers that don't tell them apart)
--    sc4mp_neighbor_road_networks            -- eg. "a road", or "2 roads and an avenue"
--    sc4mp_neighbor_highway_networks         -- eg. "a highway"
--    sc4mp_neighbor_rail_networks            -- eg. "a rail", or "a light rail"
--    sc4mp_neighbor_subway_networks          -- eg. "a subway"
--    sc4mp_neighbor_monorail_networks        -- eg. "a monorail"
--    sc4mp_neighbor_power_networks           -- eg. "a power line"
--    sc4mp_neighbor_water_networks           -- eg. "a water pipe"
--    sc4mp_neighbor_deals_added              -- eg. "sell us power", from the neighbour's side
--    sc4mp_neighbor_deals_removed            -- eg. "buy power from them", from the city's side
--    sc4mp_meltdown_mayor                    -- the mayor whose nuclear power plant exploded, eg. "Ann"
--    sc4mp_meltdown_city                     -- their city, eg. "Alpha"
--    sc4mp_disaster_mayor                    -- the mayor whose city a disaster started in, eg. "Ann"
--    sc4mp_disaster_city                     -- their city, eg. "Alpha"
--    sc4mp_disaster_text                     -- the disaster, eg. "a tornado"
--
-- The DLL also adds game.sc4mp_decline_deals(), which cancels the deals the last new deal advice was about,
-- game.sc4mp_nuclear_free_zone(), which enacts the Nuclear Free Zone ordinance, and game.sc4mp_report_meltdown(), which tells the
-- launcher a nuclear power plant exploded in the city, and game.sc4mp_report_<disaster>() (eg. game.sc4mp_report_tornado()), which tells it
-- a disaster started in the city.
--
-- The event IDs must match the DLL's (GuardDialog.cpp). The texts are also in the game's text database (as `text@<id>`), which
-- `tools/make-ui-dat.py` writes from this file, since the game shows an error for text that isn't in it.

sc4mp_neighbor_mayor = ""
sc4mp_neighbor_city = ""
sc4mp_neighbor_transportation_networks = ""
sc4mp_neighbor_road_networks = ""
sc4mp_neighbor_highway_networks = ""
sc4mp_neighbor_rail_networks = ""
sc4mp_neighbor_subway_networks = ""
sc4mp_neighbor_monorail_networks = ""
sc4mp_neighbor_power_networks = ""
sc4mp_neighbor_water_networks = ""
sc4mp_neighbor_deals_added = ""
sc4mp_neighbor_deals_removed = ""
sc4mp_meltdown_mayor = ""
sc4mp_meltdown_city = ""
sc4mp_disaster_mayor = ""
sc4mp_disaster_city = ""
sc4mp_disaster_text = ""

sc4mp_events = {}
   sc4mp_events.NEIGHBOR_CONNECTION_TRANSPORTATION = hex2dec('b65dd15d')
   sc4mp_events.NEIGHBOR_CONNECTION_ROAD = hex2dec('6142670a')
   sc4mp_events.NEIGHBOR_CONNECTION_HIGHWAY = hex2dec('d9c12530')
   sc4mp_events.NEIGHBOR_CONNECTION_RAIL = hex2dec('8bc0e620')
   sc4mp_events.NEIGHBOR_CONNECTION_SUBWAY = hex2dec('f391c64b')
   sc4mp_events.NEIGHBOR_CONNECTION_MONORAIL = hex2dec('d829a607')
   sc4mp_events.NEIGHBOR_CONNECTION_POWER = hex2dec('517687c4')
   sc4mp_events.NEIGHBOR_CONNECTION_WATER = hex2dec('5057eb73')
   sc4mp_events.NEIGHBOR_DEAL_ADDED = hex2dec('d3890566')
   sc4mp_events.NEIGHBOR_DEAL_REMOVED = hex2dec('53882d46')
   sc4mp_events.NEIGHBOR_MELTDOWN = hex2dec('66c28069')
   sc4mp_events.NEIGHBOR_DISASTER = hex2dec('36b25683')

------------ Advice record ----
-- A neighbour connected a road, rail, highway, etc. to the city (from launchers that don't tell them apart)
a = advices : create_advice(hex2dec('f8ad9416'), nil)
a.type = advice_types.TRANSPORTATION
a.event = sc4mp_events.NEIGHBOR_CONNECTION_TRANSPORTATION
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@00cd9044 All Roads Lead to #city#]]
a.message = [[text@82026bd0 Mayor #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has just built #s@sc4mp_neighbor_transportation_networks# right up to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our city limits</a>, and I've had our crews finish the job on our side. More ways in and out of #city# means more commuters, more customers and more trucks full of goods, so keep an eye on the traffic it brings! Now that we're connected, it might be worth seeing what kind of <a href="#link_id#game.window_budget(budget_window_types.NEIGHBOR1)">neighbor deals</a> they'll make with us.]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour connected a road or avenue to the city
a = advices : create_advice(hex2dec('1fdb531d'), nil)
a.type = advice_types.TRANSPORTATION
a.event = sc4mp_events.NEIGHBOR_CONNECTION_ROAD
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@f55415d1 Road Trip to #s@sc4mp_neighbor_city#]]
a.message = [[text@0e0bed27 Mayor #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has just built #s@sc4mp_neighbor_road_networks# right up to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our city limits</a>, and I've had our crews pave our side. More ways in and out of #city# means more commuters, more customers and more trucks full of goods, so keep an eye on the traffic it brings! Now that we're connected, it might be worth seeing what kind of <a href="#link_id#game.window_budget(budget_window_types.NEIGHBOR1)">neighbor deals</a> they'll make with us.]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour connected a highway to the city
a = advices : create_advice(hex2dec('ba15c7e3'), nil)
a.type = advice_types.TRANSPORTATION
a.event = sc4mp_events.NEIGHBOR_CONNECTION_HIGHWAY
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@02b81af4 #city# Merges onto the Highway]]
a.message = [[text@f66e46db Mayor #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has run #s@sc4mp_neighbor_highway_networks# right up to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our city limits</a>, and our crews have finished the lanes on our side. Fast trips to the region's jobs and shops will bring plenty of commuters our way, so make sure our on-ramps can handle the rush!]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour connected a rail line to the city
a = advices : create_advice(hex2dec('c816a684'), nil)
a.type = advice_types.TRANSPORTATION
a.event = sc4mp_events.NEIGHBOR_CONNECTION_RAIL
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@4d4b0ee5 All Aboard for #s@sc4mp_neighbor_city#]]
a.message = [[text@26f45f17 Mayor #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has laid #s@sc4mp_neighbor_rail_networks# right up to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our city limits</a>, and I've had our crews lay the track on our side. Trains can now carry freight and passengers between our cities, so a station or two near the border would put it to good use!]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour connected a subway line to the city
a = advices : create_advice(hex2dec('b3dadb6a'), nil)
a.type = advice_types.TRANSPORTATION
a.event = sc4mp_events.NEIGHBOR_CONNECTION_SUBWAY
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@cc8c317b Going Underground with #s@sc4mp_neighbor_city#]]
a.message = [[text@b350586b Mayor #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has dug #s@sc4mp_neighbor_subway_networks# right up to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our city limits</a>, and our crews have finished the tunnel on our side. Commuters can now ride between our cities without ever seeing daylight, as long as we give them some subway stations to use it!]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour connected a monorail line to the city
a = advices : create_advice(hex2dec('e6e56094'), nil)
a.type = advice_types.TRANSPORTATION
a.event = sc4mp_events.NEIGHBOR_CONNECTION_MONORAIL
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@ff0e1283 #city# Rides the Monorail]]
a.message = [[text@f8c3da56 Mayor #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has built #s@sc4mp_neighbor_monorail_networks# right up to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our city limits</a>, and I've had our crews extend it on our side. Sleek, quick and high above the traffic! A monorail station near the border will get our commuters riding.]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour connected a power line to the city
a = advices : create_advice(hex2dec('75a4822b'), nil)
a.type = advice_types.UTILITIES
a.event = sc4mp_events.NEIGHBOR_CONNECTION_POWER
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@93224c3f #city# Gets Plugged In]]
a.message = [[text@f8e63de8 Good news, Mayor! #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has strung #s@sc4mp_neighbor_power_networks# all the way to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our border</a>, and I've hooked it up on our end. That means we can <a href="#link_id#game.window_budget(budget_window_types.NEIGHBOR1)">buy or sell power</a> with our neighbor, a mighty handy safety net if our own plants ever fall short.]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour connected a water pipe to the city
a = advices : create_advice(hex2dec('7a71116e'), nil)
a.type = advice_types.UTILITIES
a.event = sc4mp_events.NEIGHBOR_CONNECTION_WATER
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@46915970 #city# Taps Into Its Neighbor]]
a.message = [[text@438dfd5f Mayor, #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has laid #s@sc4mp_neighbor_water_networks# right up to <a href="#link_id#game.camera_jump_and_zoom(game.event_subject(),camera_zooms.MAX_IN)">our border</a>, and I've connected it to our pipes. Now we can <a href="#link_id#game.window_budget(budget_window_types.NEIGHBOR1)">buy or sell water</a> with our neighbor. Let's just hope they keep their pumps clean!]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour made a deal with the city
a = advices : create_advice(hex2dec('1c75104d'), nil)
a.type = advice_types.UTILITIES
a.event = sc4mp_events.NEIGHBOR_DEAL_ADDED
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@82057dc4 #s@sc4mp_neighbor_city# Strikes a Deal with #city#]]
a.message = [[text@9f64844f Mayor, #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has signed on to #s@sc4mp_neighbor_deals_added#. A friendly handshake goes a long way! The terms are in the <a href="#link_id#game.window_budget(budget_window_types.NEIGHBOR1)">neighbor deals</a>. Shall we accept?<p>

<a href="#link_id#game.retire_advice()">Accept</a>   &nbsp;&nbsp;&nbsp;&nbsp;     <a href="#link_id#game.sc4mp_decline_deals();game.retire_advice()">Decline</a>]]	-- laid out like the game's reward offers
a.priority = tuning_constants.ADVICE_PRIORITY_URGENT	-- it asks the player to accept or decline, so it pops up on every difficulty
a.mood = advice_moods.GREAT_JOB

------------ Advice record ----
-- A neighbour cancelled a deal with the city
a = advices : create_advice(hex2dec('25af037f'), nil)
a.type = advice_types.UTILITIES
a.event = sc4mp_events.NEIGHBOR_DEAL_REMOVED
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@71639c73 #s@sc4mp_neighbor_city# Backs Out of the Deal]]
a.message = [[text@df8162af Bad news, Mayor. #s@sc4mp_neighbor_mayor# of #s@sc4mp_neighbor_city# has called off our deal to #s@sc4mp_neighbor_deals_removed#. Let's make sure we can cover the difference on our own, or look for a better offer in the <a href="#link_id#game.window_budget(budget_window_types.NEIGHBOR1)">neighbor deals</a>.]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.BAD_JOB

------------ Advice record ----
-- A nuclear power plant exploded in another mayor's city
a = advices : create_advice(hex2dec('e638b12f'), nil)
a.type = advice_types.ENVIRONMENT
a.event = sc4mp_events.NEIGHBOR_MELTDOWN
a.trigger = "not game.ordinance_is_on(ordinance_ids.ORDINANCE_NUKEFREE)"	-- not in a city that already is one
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@7bcbb8ab Nuclear Apocalypse in #s@sc4mp_meltdown_city#]]
a.message = [[text@756b5d16 Mayor, this is a catastrophe! Mayor #s@sc4mp_meltdown_mayor#'s nuclear power plant in #s@sc4mp_meltdown_city# has blown sky high, and the fallout is drifting our way as we speak. Our air, our water, our children! I beg you, declare #city# a <a href="#link_id#game.sc4mp_nuclear_free_zone();game.retire_advice()">Nuclear Free Zone</a> today, before we're next to glow in the dark.]]
a.priority = tuning_constants.ADVICE_PRIORITY_URGENT	-- it pops up on every difficulty
a.mood = advice_moods.ALARM

------------ Advice record ----
-- Never shown: its trigger tells the DLL when a nuclear power plant explodes in the city (the game's own advice for it still comes), so
-- the other mayors hear about it. game.sc4mp_report_meltdown() returns nothing, so the trigger is false.
a = advices : create_advice(hex2dec('a90d56a8'), nil)
a.type = advice_types.ENVIRONMENT
a.event = game_events.NUKE_EXPLOSION
a.trigger = "game.sc4mp_report_meltdown()"
a.title = [[text@5c3e9a17 Nuclear Meltdown]]
a.message = [[text@5c3e9a18 A nuclear power plant exploded.]]
a.priority = tuning_constants.ADVICE_PRIORITY_LOW
a.mood = advice_moods.ALARM

------------ Advice record ----
-- A disaster started in another mayor's city in the region
a = advices : create_advice(hex2dec('0fed75bc'), nil)
a.type = advice_types.SAFETY
a.event = sc4mp_events.NEIGHBOR_DISASTER
a.trigger = "1"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@912764f7 Disaster Strikes #s@sc4mp_disaster_city#]]
a.message = [[text@06e5c938 Mayor, we've just had word that #s@sc4mp_disaster_city# has been hit by #s@sc4mp_disaster_text#! Mayor #s@sc4mp_disaster_mayor# has their hands full over there. It's a good reminder that it could happen to us next, so let's make sure our police, fire and hospital coverage is up to the job.]]
a.priority = tuning_constants.ADVICE_PRIORITY_HIGH
a.mood = advice_moods.ALARM

------------ Advice records ----
-- Never shown: their triggers tell the DLL when a disaster starts in the city, natural or started by the player (the game's own advice
-- for it still comes), so the other mayors in the region hear about it. game.sc4mp_report_<disaster>() returns nothing, so the trigger
-- is false.
sc4mp_disasters = {
   -- the disaster, its ID, and the IDs of the advice for it natural and started by the player
   { "fire", '621cda33', 'bfaf40da', 'c4949c3e' },
   { "tornado", '02963821', '192c297d', '894214db' },
   { "earthquake", '42963812', 'ef4fcf2f', 'a76102b7' },
   { "volcano", 'c4c90997', '61470d39', '702a7d84' },
   { "meteor", '6a6d0ee7', 'e5f1fb42', '678341ac' },
   { "ufo", 'e2963828', '5fe8cf60', '2bbd6c1a' },
   { "robot", 'ca9c3da7', '4f3d3ac0', '8acc63c9' },
   { "riot", 'ca380b06', 'fb97ed9b', '551db941' },
}
local i = 1
while sc4mp_disasters[i] do
   local disaster = sc4mp_disasters[i]
   local events = { _combine_guids(_mtdps_id, hex2dec(disaster[2])), _combine_guids(_userdisaster_id, hex2dec(disaster[2])) }
   for j = 1, 2 do
      a = advices : create_advice(hex2dec(disaster[j + 2]), nil)
      a.type = advice_types.SAFETY
      a.event = events[j]
      a.trigger = "game.sc4mp_report_" .. disaster[1] .. "()"
      a.title = [[text@d893aeed Disaster]]
      a.message = [[text@f83e0ec7 A disaster started.]]
      a.priority = tuning_constants.ADVICE_PRIORITY_LOW
      a.mood = advice_moods.ALARM
   end
   i = i + 1
end
