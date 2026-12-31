import("lexer")
import("parser")
import("semantic")
import("cpp")

function analyze(input)
    local source = assert(io.readfile(input), "cannot read Aleph input: " .. input)
    return semantic(parser(lexer(source, input)))
end

function write_output(output, code)
    if not os.isfile(output) or io.readfile(output) ~= code then
        os.mkdir(path.directory(output))
        io.writefile(output, code)
    end
end

function main(input, output)
    assert(input and output, "usage: xmake lua transform.lua input.aleph output.cppm")
    write_output(output, cpp(analyze(input)))
end
