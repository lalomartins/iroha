function main(tokens)
    local index = 1
    local function accept(kind, text)
        local token = tokens[index]
        if token.kind == kind and (not text or token.text == text) then
            index = index + 1
            return token
        end
    end

    local function expect(kind, text)
        local result = accept(kind, text)
        if result then return result end
        local found = tokens[index]
        local expected = text or (kind == "identifier" and kind or "'" .. kind .. "'")
        raise("%s:%d:%d: expected %s, found %q", found.file, found.line, found.column, expected, found.text)
    end

    local function qualified_name(allow_absolute)
        local absolute = allow_absolute and accept("::") ~= nil
        local parts = {expect("identifier")}
        while accept("::") do parts[#parts + 1] = expect("identifier") end
        return {parts = parts, absolute = absolute}
    end

    local function parameters()
        local result = {}
        if accept(")") then return result end
        repeat
            local name = expect("identifier")
            expect(":")
            result[#result + 1] = {name = name, type = qualified_name(true)}
        until not accept(",")
        expect(")")
        return result
    end

    local function member()
        local name = expect("identifier")
        if accept(":") then
            local type_name = qualified_name(true)
            return {kind = "property", name = name, type = type_name, readonly = accept("!") ~= nil}
        end
        expect("(")
        local params = parameters()
        local result
        if accept(":") then result = qualified_name(true) end
        return {kind = "method", name = name, parameters = params, result = result}
    end

    expect("identifier", "module")
    local module = qualified_name(false)
    accept(";")
    local traits = {}
    while not accept("eof") do
        expect("identifier", "trait")
        local name = qualified_name(false)
        expect("{")
        local members = {}
        while not accept("}") do
            if tokens[index].kind == "eof" then expect("}") end
            members[#members + 1] = member()
            accept(";")
        end
        traits[#traits + 1] = {name = name, members = members}
        accept(";")
    end
    return {module = module, traits = traits}
end
