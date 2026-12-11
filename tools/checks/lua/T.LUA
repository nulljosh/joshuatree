-- arm64-lua-check.py's script: Lua 5.4.7 on user/libc, each line a part of the C library it leans on.
local ok, all = 0, 0
local function t(name, cond) all = all + 1 if cond then ok = ok + 1 else print("lua: FAILED " .. name) end end
-- exact float text both ways (printf.c, fmt.c)
print(string.format("fmt %.14g %.14g %.17g %g %.3f %e", 0.1, 1/3, 0.1, 1e300, 2.0005, 5e-324))
t("tostring", tostring(1e15) == "1e+15" and tostring(-0.0) == "-0.0" and tostring(2^63) == "9.2233720368548e+18")
t("tonumber", tonumber("0x1p-1074") == 5e-324 and tonumber("2.2250738585072011e-308") == 2.2250738585072011e-308 * 1)
t("round trip", tonumber(string.format("%.17g", math.pi)) == math.pi)
t("hex float", string.format("%a", 1.0) == "0x1p+0" and tonumber("0x10") == 16 and tonumber("  12  ") == 12)
-- maths (musl)
print(string.format("math %.14g %.14g %.14g %.14g %.14g", math.sin(1), math.exp(1), math.log(10), math.atan(1, 2), 2^0.5))
t("floor", math.floor(-2.5) == -3 and math.ceil(2.1) == 3 and math.fmod(7, 3) == 1 and math.sqrt(2) ^ 2 - 2 < 1e-15)
t("int", math.maxinteger + 1 == math.mininteger and 7 // 2 == 3 and 2^53 == 9007199254740992)
-- errors unwind through setjmp/longjmp
local okp, msg = pcall(function() error({code = 42}) end)
t("pcall", not okp and msg.code == 42)
t("error text", select(2, pcall(function() return nil + 1 end)):find("arithmetic") ~= nil)
-- strings, tables, sort (qsort is Lua's own), coroutines
t("gsub", ("hello world"):gsub("o", "0") == "hell0 w0rld" and ("%d"):format(12) == "12" and ("x"):rep(3, ",") == "x,x,x")
local a = {} for i = 1, 2000 do a[i] = (i * 7919) % 2003 end
table.sort(a) local sorted = true for i = 2, #a do if a[i - 1] > a[i] then sorted = false end end
t("sort", sorted)
local co = coroutine.wrap(function(x) local y = coroutine.yield(x + 1) return y * 2 end)
t("coroutine", co(1) == 2 and co(10) == 20)
t("utf8", utf8.char(0x6C34) == "\xE6\xB0\xB4" and utf8.len("\xE6\xB0\xB4a") == 2)
t("pack", string.unpack("<i4", string.pack("<i4", -2)) == -2)
-- the allocator: a megabyte string, many small tables, then the collector gives it back
local big = string.rep("ab", 512 * 1024)
t("big", #big == 1048576)
local keep = {} for i = 1, 20000 do keep[i] = {i} end
big, keep = nil, nil
collectgarbage() collectgarbage()
t("gc", collectgarbage("count") < 400)
-- files through stdio (open, write, read back, seek, remove)
local f = assert(io.open("O.TXT", "w")) f:write("line one\n", 42, "\n", 1.5, "\n") f:close()
f = assert(io.open("O.TXT", "r"))
t("read", f:read("l") == "line one" and f:read("n") == 42 and f:read("n") == 1.5)
f:seek("set", 5) t("seek", f:read(3) == "one") f:close()
t("remove", os.remove("O.TXT") and io.open("O.TXT") == nil)
t("time", os.time() >= 0 and os.date("!%Y-%m-%d %H:%M", 86400 * 365) == "1971-01-01 00:00" and os.clock() >= 0)
t("mktime", os.time{year = 2026, month = 12, day = 10, hour = 12} == 1796904000)
print("lua: " .. ok .. " of " .. all .. " passed")
