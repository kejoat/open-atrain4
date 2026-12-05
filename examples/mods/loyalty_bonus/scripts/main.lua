-- Loyalty bonus (sample Lua mod, examples/mods/loyalty_bonus): every "interval" months the state pays the "bonus"
-- setting and a message box says so. Cash and the setting are in units of 10 DM.
local settings = oa4.mod.settings

-- oa4.storage is the only state that survives a save; plain Lua variables are lost on load.
oa4.on("game.init", function(ctx)
  oa4.storage.months = 0 -- months seen so far
  oa4.storage.paid = 0 -- total paid, in units of 10 DM
end)

-- Version 1.0.0 stored only "count" (the number of payments). Convert it so old saves keep their history. Return a
-- new table: whatever is returned becomes the storage.
oa4.on("game.migrate", function(ctx, from_version, storage)
  if from_version == "1.0.0" then
    local count = storage.count or 0
    return { months = count * settings.interval, paid = count * settings.bonus }
  end
  return storage
end)

-- time.month runs on the 1st of a month. The effects below are applied together after the handler returns, so an
-- error in this function books and shows nothing.
oa4.on("time.month", function(ev)
  oa4.storage.months = oa4.storage.months + 1
  if oa4.storage.months % settings.interval ~= 0 then
    return
  end
  oa4.economy.book("subsidiaries", "income", settings.bonus)
  oa4.storage.paid = oa4.storage.paid + settings.bonus
  -- Message arguments are integers; the texts show them in DM, so multiply the unit of 10 DM back.
  oa4.messages.show("bonus", settings.bonus * 10, oa4.storage.paid * 10)
  oa4.log.info("bonus paid", ev.year, ev.month, oa4.storage.paid)
end)