-- Test fixture for `mod check` (own content): deterministic, but with patterns the lint warns about.
oa4.on("game.init", function(ctx)
  oa4.storage.total = 0
end)

oa4.on("time.month", function(ev)
  local half = oa4.cash() / 2
  for key, value in pairs(oa4.storage) do
    oa4.log.debug(key, value)
  end
  oa4.storage.total = oa4.storage.total + math.floor(half) // 1000000
end)
