--#-package:5cbef76b# -- package signature, which makes the game run this script after its own advice scripts

-----------------------------------------------------------------------------------------
-- Advice for SC4MP: an advisor tells the player when a neighbouring mayor has connected a network to their city while it's open.
-- The DLL sets the globals below, then pushes the event for the advisor, with the connection's location as the event's subject.
-- Each advisor has its own networks, since the game may fill in the text of all three after the DLL has pushed them.
--
--    sc4mp_neighbor_mayor                    -- eg. "Ann"
--    sc4mp_neighbor_city                     -- eg. "Alpha"
--    sc4mp_neighbor_transportation_networks  -- eg. "a road", or "2 roads and an avenue"
--    sc4mp_neighbor_power_networks           -- eg. "a power line"
--    sc4mp_neighbor_water_networks           -- eg. "a water pipe"
--
-- The event IDs must match the DLL's (GuardDialog.cpp). The texts are also in the game's text database (as `text@<id>`), which
-- `tools/make-ui-dat.py` writes from this file, since the game shows an error for text that isn't in it.

sc4mp_neighbor_mayor = ""
sc4mp_neighbor_city = ""
sc4mp_neighbor_transportation_networks = ""
sc4mp_neighbor_power_networks = ""
sc4mp_neighbor_water_networks = ""

sc4mp_events = {}
   sc4mp_events.NEIGHBOR_CONNECTION_TRANSPORTATION = hex2dec('b65dd15d')
   sc4mp_events.NEIGHBOR_CONNECTION_POWER = hex2dec('517687c4')
   sc4mp_events.NEIGHBOR_CONNECTION_WATER = hex2dec('5057eb73')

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
