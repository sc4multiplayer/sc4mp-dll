--#-package:5cbef76b# -- package signature, which makes the game run this script after its own advice scripts

-----------------------------------------------------------------------------------------
-- Advice for SC4MP: an advisor tells the player when a neighbouring mayor has connected a network to their city, or made or cancelled a
-- deal with it, while it's open or since it was last saved.
-- The DLL sets the globals below, then pushes the event for the advisor, with the connection's location as the event's subject.
-- Each advisor has its own networks, since the game may fill in the text of all three after the DLL has pushed them.
--
--    sc4mp_neighbor_mayor                    -- eg. "Ann"
--    sc4mp_neighbor_city                     -- eg. "Alpha"
--    sc4mp_neighbor_transportation_networks  -- eg. "a road", or "2 roads and an avenue"
--    sc4mp_neighbor_power_networks           -- eg. "a power line"
--    sc4mp_neighbor_water_networks           -- eg. "a water pipe"
--    sc4mp_neighbor_deals_added              -- eg. "sell us power", from the neighbour's side
--    sc4mp_neighbor_deals_removed            -- eg. "buy power from them", from the city's side
--    sc4mp_meltdown_mayor                    -- the mayor whose nuclear power plant exploded, eg. "Ann"
--    sc4mp_meltdown_city                     -- their city, eg. "Alpha"
--
-- The DLL also adds game.sc4mp_decline_deals(), which cancels the deals the last new deal advice was about,
-- game.sc4mp_nuclear_free_zone(), which enacts the Nuclear Free Zone ordinance, and game.sc4mp_report_meltdown(), which tells the
-- launcher a nuclear power plant exploded in the city.
--
-- The event IDs must match the DLL's (GuardDialog.cpp). The texts are also in the game's text database (as `text@<id>`), which
-- `tools/make-ui-dat.py` writes from this file, since the game shows an error for text that isn't in it.

sc4mp_neighbor_mayor = ""
sc4mp_neighbor_city = ""
sc4mp_neighbor_transportation_networks = ""
sc4mp_neighbor_power_networks = ""
sc4mp_neighbor_water_networks = ""
sc4mp_neighbor_deals_added = ""
sc4mp_neighbor_deals_removed = ""
sc4mp_meltdown_mayor = ""
sc4mp_meltdown_city = ""

sc4mp_events = {}
   sc4mp_events.NEIGHBOR_CONNECTION_TRANSPORTATION = hex2dec('b65dd15d')
   sc4mp_events.NEIGHBOR_CONNECTION_POWER = hex2dec('517687c4')
   sc4mp_events.NEIGHBOR_CONNECTION_WATER = hex2dec('5057eb73')
   sc4mp_events.NEIGHBOR_DEAL_ADDED = hex2dec('d3890566')
   sc4mp_events.NEIGHBOR_DEAL_REMOVED = hex2dec('53882d46')
   sc4mp_events.NEIGHBOR_MELTDOWN = hex2dec('66c28069')

------------ Advice record ----
-- A neighbour connected a road, rail, highway, etc. to the city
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
a.trigger = "not game.ordinance_is_on(ordinance_ids.ORDINANCE_NUKEFREE)"	-- otherwise the one below
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@7bcbb8ab Nuclear Apocalypse in #s@sc4mp_meltdown_city#]]
a.message = [[text@756b5d16 <img src="sc4://image/46a006b0/37a814c6_Meltdown.png" align="left">Mayor, this is a catastrophe! Mayor #s@sc4mp_meltdown_mayor#'s nuclear power plant in #s@sc4mp_meltdown_city# has blown sky high, and the fallout is drifting our way as we speak. Our air, our water, our children! I beg you, declare #city# a <a href="#link_id#game.sc4mp_nuclear_free_zone();game.retire_advice()">Nuclear Free Zone</a> today, before we're next to glow in the dark.]]
a.priority = tuning_constants.ADVICE_PRIORITY_URGENT	-- it pops up on every difficulty
a.mood = advice_moods.ALARM

------------ Advice record ----
-- The same, in a city that's already a Nuclear Free Zone
a = advices : create_advice(hex2dec('0b7f5490'), nil)
a.type = advice_types.ENVIRONMENT
a.event = sc4mp_events.NEIGHBOR_MELTDOWN
a.trigger = "game.ordinance_is_on(ordinance_ids.ORDINANCE_NUKEFREE)"
a.timeout = tuning_constants.ADVICE_TIMEOUT_SHORT
a.frequency = 1
a.title = [[text@3ca6f379 Nuclear Apocalypse in #s@sc4mp_meltdown_city#]]
a.message = [[text@b3600675 <img src="sc4://image/46a006b0/37a814c6_Meltdown.png" align="left">Mayor, this is a catastrophe! Mayor #s@sc4mp_meltdown_mayor#'s nuclear power plant in #s@sc4mp_meltdown_city# has blown sky high, and the fallout is drifting our way as we speak. Thank goodness #city# is a Nuclear Free Zone, so at least we'll never be the ones glowing in the dark. Keep the windows shut and the kids indoors until the wind changes!]]
a.priority = tuning_constants.ADVICE_PRIORITY_URGENT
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
