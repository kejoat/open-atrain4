-- Monthly subsidy (sample Lua mod, docs/modding/example-monthly-subsidy.md): on the 1st of every month, if the
-- company's cash is below the "threshold" setting, the state pays the "amount" setting and a message box says so.
local settings = oa4.mod.settings

-- New game: start counting. oa4.storage is saved with the game.
oa4.on("game.init", function(ctx)
  oa4.storage.payments = 0
  oa4.storage.paid = 0
end)

-- Saves of version 1.0.0 counted only the payments; 1.1.0 also keeps the total paid.
oa4.on("game.migrate", function(ctx, from_version, storage)
  if from_version == "1.0.0" then
    storage.paid = (storage.payments or 0) * settings.amount
  end
  return storage
end)

-- time.month runs on the 1st of a month at 0:00; the cash is in units of 10 DM.
oa4.on("time.month", function(ev)
  if oa4.cash() >= settings.threshold then
    return
  end
  oa4.economy.book("subsidiaries", "income", settings.amount)
  oa4.storage.payments = oa4.storage.payments + 1
  oa4.storage.paid = oa4.storage.paid + settings.amount
  oa4.messages.show("paid", settings.amount * 10)
  oa4.log.info("subsidy", oa4.storage.payments, "paid on", ev.year, ev.month)
end)
