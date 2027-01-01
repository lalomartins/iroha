import("lexer")
import("parser")
import("semantic")
import("cpp")

local function parse(input)
    local source = assert(io.readfile(input), "cannot read Aleph input: " .. input)
    return parser(lexer(source, input))
end

function analyze(input, modules)
    return semantic(parse(input), modules)
end

function generate(input, modules)
    return cpp(analyze(input, modules))
end

local interface_extensions = {
    [".cppm"] = true, [".ixx"] = true, [".mpp"] = true, [".mxx"] = true,
    [".ccm"] = true, [".cxxm"] = true, [".c++m"] = true
}

function module_index(files)
    local modules = {}
    for _, file in ipairs(files) do
        local extension = path.extension(file)
        if extension == ".aleph" then
            local parts = {}
            for _, part in ipairs(parse(file).module) do parts[#parts + 1] = part.text end
            modules[table.concat(parts, ".")] = true
        elseif interface_extensions[extension] and os.isfile(file) then
            -- Discover the primary interface name. Xmake still scans the actual C++ dependencies.
            local source = io.readfile(file):gsub("/%*.-%*/", " "):gsub("//[^\r\n]*", "")
            local name = source:match("%f[%w_]export%s+module%s+([%w_.%s]-)%s*;")
            if name then
                name = name:gsub("%s+", "")
                if name ~= "app.generated" then modules[name] = true end
            end
        end
    end
    return modules
end

function write_output(output, code)
    if not os.isfile(output) or io.readfile(output) ~= code then
        os.mkdir(path.directory(output))
        io.writefile(output, code)
    end
end

function main(input, output, ...)
    assert(input and output, "usage: xmake lua transform.lua input.aleph output.cppm [module-source ...]")
    local files = table.join(os.files(path.join(path.directory(input), "*")), {...})
    write_output(output, generate(input, module_index(files)))
end
