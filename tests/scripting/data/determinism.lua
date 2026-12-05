-- Determinism reference script (tests/scripting/determinism_test.cpp). Its output is recorded in
-- determinism.expected and must be byte-identical on every platform CI builds (Windows MSVC, Linux GCC/Clang).
-- Each block covers one source of platform or run-to-run differences.

local function emit(label, ...)
  local parts = {}
  for i = 1, select('#', ...) do parts[i] = tostring((select(i, ...))) end
  print(label .. ': ' .. table.concat(parts, ' '))
end

-- Pseudo-random numbers from integer arithmetic only (wraps the same everywhere).
local seed = 20261205
local function rand(n)
  seed = (seed * 6364136223846793005 + 1442695040888963407)
  return ((seed >> 33) % n) + 1
end

-- 1. pairs() order over string keys depends on the string hash seed (fixed in our Lua build).
local t = {}
for i = 1, 40 do t['key' .. i] = i end
t.alpha, t.beta, t.gamma = 1, 2, 3
for i = 1, 40, 3 do t['key' .. i] = nil end
t.delta = 4
local keys = {}
for k in pairs(t) do keys[#keys + 1] = k end
emit('pairs', table.concat(keys, ','))

local mixed = {[1] = 'a', [2] = 'b', [2.5] = 'c', [100] = 'd', [-3] = 'e', [true] = 'f', x = 'g', [2^53] = 'h'}
local order = {}
for k in pairs(mixed) do order[#order + 1] = tostring(k) end
emit('pairs-mixed', table.concat(order, ','))

-- 2. table.sort with ties on more than 100 elements: upstream randomises the pivot with clock()/time().
local items = {}
for i = 1, 300 do items[i] = {key = rand(7), id = i} end
table.sort(items, function(a, b) return a.key < b.key end)
local ids = {}
for i = 1, #items do ids[i] = items[i].id end
emit('sort-ties', table.concat(ids, ','))

local words = {}
for i = 1, 150 do words[i] = string.char(96 + rand(26), 96 + rand(26), 96 + rand(26)) end
table.sort(words)
emit('sort-strings', table.concat(words, ' ', 1, 30))

-- 3. Float arithmetic and float-to-text conversion.
local z = 0
emit('float', 0.1 + 0.2, 1 / 3, 1e15 / 7, 2^53 + 1, -0.0, 1e308 * 10, -1e308 * 10, z / z, 5e-324, 1e100)
emit('float-ops', 7 // 2, -7 // 2, 7 % -3, -7.5 % 2, 7.5 // 2, math.fmod(-7, 3), math.fmod(7.5, -2))
emit('float-int', math.tointeger(3.0), math.tointeger(3.5), 3 == 3.0, math.maxinteger + 1 == math.mininteger,
     math.maxinteger + 0.0, 2^63, math.ult(1, -1), 1 < 1.5, math.type(2^31))
emit('sqrt', math.sqrt(2), math.sqrt(1e-300), math.sqrt(12345678987654321), math.floor(-2.5), math.ceil(-2.5))
emit('pow', 2^10, 2^-3, 1.5^7, (-2)^63, 10^-5, 0.1^20, 3^40)
local ok, message = pcall(function(base) return base^0.5 end, 2)
emit('pow-root', ok, message)

-- 4. string.format and number parsing.
emit('format', string.format('%5.2f|%-5d|%x|%X|%o|%e|%g|%.17g', 3.14159, 42, 255, 3054, 8, 12345.678, 1e-5, 0.1))
emit('format-hex', string.format('%a %A %q %q %q', 0.1, -2.5, 1 / 3, math.mininteger, 'a\0b\n"'))
emit('format-misc', string.format('%10s|%-10s|%.3s|%c%c|%i', 'right', 'left', 'truncate', 72, 105, -7))
emit('tonumber', tonumber('0x10'), tonumber('1e2'), tonumber('  12  '), tonumber('0x1p4'), tonumber('1e400'),
     tonumber('nan'), tonumber('inf'), tonumber('z', 36), tonumber('7fffffffffffffff', 16), tonumber('.5'))
emit('tostring', 1e15, 1e16, 123456789012345678, -0.5, 100 / 2, 2^24, 0.1 * 3, 1e-7)

-- 5. Strings, patterns, utf8, pack.
emit('string', ('Hello'):rep(3, '-'), ('abc'):upper(), ('  trim me  '):match('^%s*(.-)%s*$'), ('x'):byte())
local replaced, count = ('the quick brown fox'):gsub('%w+', function(w) return w:sub(1, 1):upper() .. w:sub(2) end)
emit('gsub', replaced, count)
local found = {}
for k, v in ('a=1, b=22, c=333'):gmatch('(%w+)=(%w+)') do found[#found + 1] = k .. ':' .. v end
emit('gmatch', table.concat(found, ';'), ('hello world'):find('o w'), ('[x]'):find('[', 1, true))
emit('utf8', utf8.char(228, 8364, 128512), utf8.len('äöü€'), utf8.codepoint('€'), #utf8.char(128512))
local packed = string.pack('<i4dz', -2, 0.5, 'ok')
emit('pack', #packed, packed:byte(1, 4), string.unpack('<i4dz', packed))
emit('compare', 'a' < 'b', 'Z' < 'a', 'abc' < 'abd', '' < 'a', '10' < '9')

-- 6. Coroutines.
local gen = coroutine.wrap(function()
  for i = 1, 5 do coroutine.yield(i * i) end
end)
emit('coroutine', gen(), gen(), gen(), gen(), gen())
local co = coroutine.create(function(a) local b = coroutine.yield(a + 1) return b * 2 end)
emit('resume', coroutine.resume(co, 1))
emit('resume', coroutine.resume(co, 21))
emit('resume', coroutine.resume(co))

-- 7. Error messages (text and positions).
emit('error', pcall(function() local x = nil; return x.y end))
emit('error', pcall(function() return 1 + {} end))
emit('error', pcall(function() return #5 end))
emit('error', pcall(error, 'plain', 0))
emit('error', pcall(error, setmetatable({}, {__tostring = function() return 'custom' end})))
emit('error', select(2, pcall(string.rep)))
emit('error', select(2, pcall(math.floor, 'x')))

-- 8. A small mixed integer/float "economy" over many steps.
local cash, debt, rate = 50000000, 0, 0.0125
for month = 1, 600 do
  local income = rand(100000) - 30000
  cash = cash + income
  if cash < 0 then debt = debt + (-cash) cash = 0 end
  debt = math.floor(debt * (1 + rate / 12) + 0.5)
  if month % 12 == 0 then
    local repay = math.min(debt, cash // 4)
    debt, cash = debt - repay, cash - repay
  end
end
emit('economy', cash, debt, math.type(cash), math.type(debt))
local acc = 1.0
for i = 1, 1000 do acc = acc * 1.0001 + i / 3 - math.sqrt(i) end
emit('accumulate', acc, string.format('%.10g', acc))

-- 9. The host stub.
emit('host', oa4.api_version, oa4.get('cash'), oa4.get('missing'))
oa4.effect('cash', cash % 1000000)
