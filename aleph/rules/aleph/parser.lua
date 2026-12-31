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

    local function qualified_name()
        local parts = {expect("identifier")}
        while accept("::") do parts[#parts + 1] = expect("identifier") end
        return parts
    end

    local function reject_qualification(message)
        local token = tokens[index]
        if token.kind == "::" then
            raise("%s:%d:%d: %s", token.file, token.line, token.column, message)
        end
    end

    local function type_reference()
        local root_relative = accept("::") ~= nil
        local parts = qualified_name()
        local arguments = {}
        if accept("<") then
            repeat
                arguments[#arguments + 1] = type_reference()
            until not accept(",")
            expect(">")
        end
        return {parts = parts, root_relative = root_relative, arguments = arguments}
    end

    local function parameters()
        local result = {}
        if accept(")") then return result end
        repeat
            local name = expect("identifier")
            expect(":")
            result[#result + 1] = {name = name, type = type_reference()}
        until not accept(",")
        expect(")")
        return result
    end

    local function member()
        local name = expect("identifier")
        if accept(":") then
            local type_name = type_reference()
            return {kind = "property", name = name, type = type_name, readonly = accept("!") ~= nil}
        end
        expect("(")
        local params = parameters()
        local result
        if accept(":") then result = type_reference() end
        return {kind = "method", name = name, parameters = params, result = result}
    end

    expect("identifier", "module")
    local module = qualified_name()
    accept(";")
    local imports = {}
    while accept("identifier", "import") do
        imports[#imports + 1] = expect("identifier")
        reject_qualification("imports must name a top-level module")
        accept(";")
    end
    local traits = {}
    while not accept("eof") do
        expect("identifier", "trait")
        local name = expect("identifier")
        reject_qualification("trait definitions must use an unqualified name")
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
    return {module = module, imports = imports, traits = traits}
end
