-- The base game's bikes and tracks. The base game is a mod like any other.
--
-- PLACEHOLDERS: every number here is made up, so that there is something to ride. The real bikes
-- and tracks will be read from the player's own ROM.

content.addBike("base:starter", { name_key = "base.bike.starter", top_speed = 55, acceleration = 10 })
content.addBike("base:racer", { name_key = "base.bike.racer", top_speed = 70, acceleration = 12 })
content.addBike("base:cruiser", { name_key = "base.bike.cruiser", top_speed = 60, acceleration = 15 })

content.addTrack("base:track_1", { name_key = "base.track.1", length = 4000 })
content.addTrack("base:track_2", { name_key = "base.track.2", length = 5000 })
content.addTrack("base:track_3", { name_key = "base.track.3", length = 6000 })
