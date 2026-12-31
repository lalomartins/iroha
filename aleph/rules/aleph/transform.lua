import("lexer")
import("parser")
import("semantic")
import("cpp")

function main(input, output)
    assert(input and output, "usage: xmake lua transform.lua input.aleph output.cppm")
    local source = assert(io.readfile(input), "cannot read Aleph input: " .. input)
    local model = semantic(parser(lexer(source, input)))
    local code = cpp(model)
    if not os.isfile(output) or io.readfile(output) ~= code then
        os.mkdir(path.directory(output))
        io.writefile(output, code)
    end
end
