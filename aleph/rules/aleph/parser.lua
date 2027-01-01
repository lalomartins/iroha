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
        local reference = accept("&")
        local root_relative = accept("::") ~= nil
        local parts = qualified_name()
        local arguments = {}
        if accept("<") then
            repeat
                arguments[#arguments + 1] = type_reference()
            until not accept(",")
            expect(">")
        end
        local type_ref = {kind = "named", parts = parts, root_relative = root_relative, arguments = arguments}
        while true do
            local array = accept("[")
            if array then
                expect("]")
                type_ref = {kind = "array", element = type_ref, location = parts[1]}
            else
                local question = accept("?")
                if not question then break end
                type_ref = {kind = "optional", value = type_ref, location = question}
            end
        end
        if reference then
            type_ref = {kind = "reference", value = type_ref, location = reference}
        end
        return type_ref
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

    local function method(name)
        expect("(")
        local params = parameters()
        local result
        if accept(":") then result = type_reference() end
        return {kind = "method", name = name, parameters = params, result = result}
    end

    local function trait_member(name)
        if accept(":") then
            local type_name = type_reference()
            return {kind = "property", name = name, type = type_name, readonly = accept("!") ~= nil}
        end
        return method(name)
    end

    local function literal()
        local value = accept("string") or accept("integer") or accept("real")
        if value then return value end
        local boolean = accept("identifier", "true") or accept("identifier", "false")
        if boolean then
            boolean.kind = "boolean"
            return boolean
        end
        local found = tokens[index]
        raise("%s:%d:%d: expected a string, number, or Bool literal", found.file, found.line, found.column)
    end

    local function payload_field(name)
        local type_name
        if accept(":") then type_name = type_reference() end
        local default
        if accept("=") then default = literal()
        elseif not type_name then expect("=") end
        return {kind = "field", name = name, type = type_name, default = default}
    end

    local function component_member(name)
        if name.text == "implement" then
            return {kind = "implement", type = type_reference()}
        end
        if name.text == "require" or name.text == "own" then
            local transient = accept("identifier", "transient") ~= nil
            if not transient then accept("identifier", "persistent") end
            return {kind = name.text, type = type_reference(), transient = transient}
        end
        if name.text == "factory" and tokens[index].kind == "identifier" then
            local factory_name = expect("identifier")
            expect("(")
            local params = parameters()
            return {kind = "factory", name = factory_name, parameters = params}
        end
        return method(name)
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
    local declarations = {}
    local members_for = {trait = trait_member, payload = payload_field, component = component_member}
    while not accept("eof") do
        local world_scoped = accept("identifier", "world") ~= nil
        local kind = world_scoped and expect("identifier", "trait") or expect("identifier")
        local parse_member = members_for[kind.text]
        if not parse_member then
            raise("%s:%d:%d: expected trait, payload, or component", kind.file, kind.line, kind.column)
        end
        local name = expect("identifier")
        reject_qualification(kind.text .. " definitions must use an unqualified name")
        expect("{")
        local members = {}
        while not accept("}") do
            if tokens[index].kind == "eof" then expect("}") end
            members[#members + 1] = parse_member(expect("identifier"))
            accept(";")
        end
        declarations[#declarations + 1] = {
            kind = kind.text, name = name, members = members, world_scoped = world_scoped
        }
        accept(";")
    end
    return {module = module, imports = imports, declarations = declarations}
end
