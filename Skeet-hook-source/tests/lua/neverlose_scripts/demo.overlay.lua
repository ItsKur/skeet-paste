assert(type(globals.realtime) == "number")
assert(type(ui.create) == "function")
assert(type(new_class) == "function")
assert(common.get_game_directory():gsub("[\\/]+$", "") == "C:/Example/CSGO")
return function()
    local library = require("neverlose/demo")
    assert(require("neverlose.demo") == library)
    return library
end
