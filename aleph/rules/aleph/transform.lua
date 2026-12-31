function main(input, output)
    assert(input and output, "usage: xmake lua transform.lua input.aleph output.cppm")
    local source = assert(io.readfile(input), "cannot read Aleph input: " .. input)
    source = source:gsub("^\239\187\191", "")
    local identifier = "[A-Za-z_][A-Za-z_0-9]*"
    local module = source:match("^%s*module%s+([A-Za-z_0-9:]+)%s*$")
    local invalid = input .. ": expected only a module declaration, e.g. 'module example::journal'"
    assert(module, invalid)
    local parts = module:split("::", {plain = true, strict = true})
    for _, part in ipairs(parts) do
        assert(part:match("^" .. identifier .. "$"), invalid)
    end

    local code = string.format([[module;

export module %s:types;

import iroha;

export namespace %s {}
]], table.concat(parts, "."), module)
    if not os.isfile(output) or io.readfile(output) ~= code then
        os.mkdir(path.directory(output))
        io.writefile(output, code)
    end
end
