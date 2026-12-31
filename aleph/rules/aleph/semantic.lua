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
    if token.text == "module" or token.text == "trait" then
        fail(token, "reserved identifier '" .. token.text .. "'")
    end
    return token.text
end

local function qualified_name(syntax)
    local result = {parts = {}, locations = syntax.parts, absolute = syntax.absolute}
    for _, part in ipairs(syntax.parts) do
        result.parts[#result.parts + 1] = identifier(part)
    end
    return result
end

function main(syntax)
    local model = {namespace = qualified_name(syntax.module), traits = {}}
    local declarations = {}
    for _, declaration in ipairs(syntax.traits) do
        local name = qualified_name(declaration.name)
        local scope = declarations
        for index, part in ipairs(name.parts) do
            local token = declaration.name.parts[index]
            local existing = scope[part]
            if index == #name.parts then
                if existing == true then fail(token, "duplicate trait '" .. table.concat(name.parts, "::") .. "'") end
                if existing then fail(token, "'" .. part .. "' already names a namespace") end
                scope[part] = true
            else
                if existing == true then fail(token, "'" .. part .. "' already names a trait") end
                scope[part] = existing or {}
                scope = scope[part]
            end
        end

        local trait = {name = name, members = {}}
        local members = {}
        for _, member in ipairs(declaration.members) do
            declare(members, member.name, "member")
            local contract = {kind = member.kind, name = identifier(member.name), location = member.name}
            if member.kind == "property" then
                contract.type = qualified_name(member.type)
                contract.readonly = member.readonly
            else
                contract.result = member.result and qualified_name(member.result)
                contract.parameters = {}
                local parameters = {}
                for _, parameter in ipairs(member.parameters) do
                    declare(parameters, parameter.name, "parameter")
                    contract.parameters[#contract.parameters + 1] = {
                        name = identifier(parameter.name),
                        type = qualified_name(parameter.type),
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
