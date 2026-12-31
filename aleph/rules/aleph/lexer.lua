function main(source, file)
    source = source:gsub("^\239\187\191", ""):gsub("\r\n", "\n"):gsub("\r", "\n")
    local offset, line, column = 1, 1, 1
    local tokens = {}
    local function advance()
        if source:sub(offset, offset) == "\n" then
            line, column = line + 1, 1
        else
            column = column + 1
        end
        offset = offset + 1
    end

    local function token(kind, text)
        return {kind = kind, text = text, file = file, line = line, column = column}
    end

    while offset <= #source do
        local char = source:sub(offset, offset)
        local pair = source:sub(offset, offset + 1)
        if char:match("%s") then
            advance()
        elseif pair == "//" then
            while offset <= #source and source:sub(offset, offset) ~= "\n" do advance() end
        elseif pair == "/*" then
            local start = token("comment", pair)
            advance()
            advance()
            while offset <= #source and source:sub(offset, offset + 1) ~= "*/" do advance() end
            if offset > #source then
                raise("%s:%d:%d: unterminated block comment", start.file, start.line, start.column)
            end
            advance()
            advance()
        elseif char:match("[A-Za-z_]") then
            local text = source:match("^[A-Za-z_][A-Za-z_0-9]*", offset)
            tokens[#tokens + 1] = token("identifier", text)
            offset, column = offset + #text, column + #text
        elseif pair == "::" then
            tokens[#tokens + 1] = token(pair, pair)
            advance()
            advance()
        elseif char:match("[{}():!,;<>]") then
            tokens[#tokens + 1] = token(char, char)
            advance()
        else
            raise("%s:%d:%d: unexpected character %q", file, line, column, char)
        end
    end
    tokens[#tokens + 1] = token("eof", "<end of file>")
    return tokens
end
