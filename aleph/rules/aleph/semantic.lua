local function fail(token, message)
    raise("%s:%d:%d: %s", token.file, token.line, token.column, message)
end

local function declare(names, token, kind)
    if names[token.text] then
        fail(token, "duplicate " .. kind .. " '" .. token.text .. "'")
    end
    names[token.text] = true
end

local function identifier(token)
    if token.text == "module" or token.text == "trait" or token.text == "import" then
        fail(token, "reserved identifier '" .. token.text .. "'")
    end
    return token.text
end

local function qualified_name(tokens)
    local result = {parts = {}, locations = tokens}
    for _, part in ipairs(tokens) do
        result.parts[#result.parts + 1] = identifier(part)
    end
    return result
end

local function resolve_type(syntax, root, imported)
    local result = qualified_name(syntax.parts)
    if syntax.root_relative or (#result.parts > 1 and not imported[result.parts[1]]) then
        table.insert(result.parts, 1, root.text)
        result.locations = table.join({root}, result.locations)
    end
    result.absolute = #result.parts > 1
    result.arguments = {}
    for _, argument in ipairs(syntax.arguments) do
        result.arguments[#result.arguments + 1] = resolve_type(argument, root, imported)
    end
    return result
end

function main(syntax)
    local model = {namespace = qualified_name(syntax.module), imports = {}, traits = {}}
    local root = syntax.module[1]
    local imported = {}
    local function import_module(token)
        local name = identifier(token)
        if imported[name] then return end
        imported[name] = true
        -- A partition cannot import its own primary module.
        if #syntax.module ~= 1 or name ~= root.text then
            model.imports[#model.imports + 1] = token
        end
    end
    import_module({text = "iroha", file = root.file, line = root.line, column = root.column})
    import_module(root)
    for _, token in ipairs(syntax.imports) do import_module(token) end

    local declarations = {}
    for _, declaration in ipairs(syntax.traits) do
        declare(declarations, declaration.name, "trait")
        local trait = {name = identifier(declaration.name), location = declaration.name, members = {}}
        local members = {}
        for _, member in ipairs(declaration.members) do
            declare(members, member.name, "member")
            local contract = {kind = member.kind, name = identifier(member.name), location = member.name}
            if member.kind == "property" then
                contract.type = resolve_type(member.type, root, imported)
                contract.readonly = member.readonly
            else
                contract.result = member.result and resolve_type(member.result, root, imported)
                contract.parameters = {}
                local parameters = {}
                for _, parameter in ipairs(member.parameters) do
                    declare(parameters, parameter.name, "parameter")
                    contract.parameters[#contract.parameters + 1] = {
                        name = identifier(parameter.name),
                        type = resolve_type(parameter.type, root, imported),
                        location = parameter.name
                    }
                end
            end
            trait.members[#trait.members + 1] = contract
        end
        model.traits[#model.traits + 1] = trait
    end
    return model
end
