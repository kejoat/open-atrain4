-- Test fixture for `mod check` (own content): counts days in a local, which a save/load resets.
local days = 0

oa4.on("game.init", function(ctx)
  oa4.storage.days = 0
end)

oa4.on("time.day", function(ev)
  days = days + 1
  oa4.storage.days = days
end)
