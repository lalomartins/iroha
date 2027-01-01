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
    if token.text == "module" or token.text == "trait" or token.text == "import"
        or token.text == "payload" or token.text == "component" or token.text == "implement"
        or token.text == "require" or token.text == "own" or token.text == "transient"
        or token.text == "persistent" or token.text == "true" or token.text == "false" then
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

local function resolve_type(syntax, root, imported, record_module)
    if syntax.kind == "array" then
        return {kind = "array", element = resolve_type(syntax.element, root, imported, record_module),
            location = syntax.location}
    elseif syntax.kind == "optional" then
        return {kind = "optional", value = resolve_type(syntax.value, root, imported, record_module),
            location = syntax.location}
    elseif syntax.kind == "reference" then
        return {kind = "reference", value = resolve_type(syntax.value, root, imported, record_module),
            location = syntax.location}
    end
    local result = qualified_name(syntax.parts)
    result.kind = "named"
    if syntax.root_relative or (#result.parts > 1 and not imported[result.parts[1]]) then
        table.insert(result.parts, 1, root.text)
        result.locations = table.join({root}, result.locations)
    end
    result.absolute = #result.parts > 1
    record_module(result.parts)
    result.arguments = {}
    for _, argument in ipairs(syntax.arguments) do
        result.arguments[#result.arguments + 1] = resolve_type(argument, root, imported, record_module)
    end
    return result
end

local inferred_types = {boolean = "Bool", string = "String", integer = "Int", real = "Double"}
local builtin_types = {
    Bool = true, String = true, Int = true, Long = true, Float = true, Double = true,
    Text = true, Entity = true, WorldTime = true, WorldTimestamp = true,
    TickerId = true, ObserverId = true, Duration = true, Timestamp = true, Index = true,
    Pair = true, Map = true, MultiMap = true
}
local iroha_builtin_types = {
    Text = true, Entity = true, WorldTime = true, WorldTimestamp = true,
    TickerId = true, ObserverId = true
}
local function is_builtin(type_ref)
    if type_ref.kind ~= "named" or #type_ref.arguments > 0 then return false end
    if not type_ref.absolute then return builtin_types[type_ref.parts[1]] == true end
    return #type_ref.parts == 2 and type_ref.parts[1] == "iroha"
        and iroha_builtin_types[type_ref.parts[2]] == true
end

local function default_value(literal)
    if not literal then return nil end
    local value = literal.value
    if literal.kind == "boolean" then value = literal.text == "true" end
    if literal.kind == "integer" or literal.kind == "real" then value = literal.text end
    return {kind = literal.kind, value = value, location = literal}
end

local function type_key(type_ref, namespace)
    if type_ref.kind == "array" then return type_key(type_ref.element, namespace) .. "[]" end
    if type_ref.kind == "optional" then return type_key(type_ref.value, namespace) .. "?" end
    if type_ref.kind == "reference" then return type_key(type_ref.value, namespace) .. "&" end
    local name = table.concat(type_ref.parts, "::")
    if not type_ref.absolute then name = namespace .. "::" .. name end
    if #type_ref.arguments == 0 then return name end
    local arguments = {}
    for _, argument in ipairs(type_ref.arguments) do arguments[#arguments + 1] = type_key(argument, namespace) end
    return name .. "<" .. table.concat(arguments, ",") .. ">"
end

function main(syntax, modules)
    local model = {namespace = qualified_name(syntax.module), imports = {}, sibling_imports = {}, declarations = {}}
    local root = syntax.module[1]
    local imported = {}
    local emitted_imports = {}
    local function import_module(token)
        local name = identifier(token)
        imported[name] = true
        if emitted_imports[name] then return end
        emitted_imports[name] = true
        -- A partition cannot import its own primary module.
        if #syntax.module ~= 1 or name ~= root.text then
            model.imports[#model.imports + 1] = token
        end
    end
    import_module({text = "iroha", file = root.file, line = root.line, column = root.column})
    imported[root.text] = true
    if not modules or modules[root.text] then import_module(root) end
    for _, token in ipairs(syntax.imports) do import_module(token) end

    local declarations = {}
    local namespace = table.concat(model.namespace.parts, "::")
    local current_module = table.concat(model.namespace.parts, ".")
    local sibling_imports = {}
    local function record_module(parts)
        if parts[1] ~= root.text then return end
        -- Nested C++ namespaces and types need not have modules of their own.
        for length = #parts - 1, 2, -1 do
            local name = table.concat(parts, ".", 1, length)
            if name == current_module then return end
            if modules and modules[name] then
                sibling_imports[name] = true
                return
            end
        end
    end
    for _, declaration in ipairs(syntax.declarations) do
        local name = identifier(declaration.name)
        local qualified = namespace .. "::" .. name
        local kinds = declarations[qualified]
        if kinds and (kinds[declaration.kind] or kinds.payload or declaration.kind == "payload") then
            fail(declaration.name, "duplicate declaration '" .. name .. "'")
        end
        kinds = kinds or {}
        kinds[declaration.kind] = true
        declarations[qualified] = kinds
    end
    local function resolve(syntax_type)
        return resolve_type(syntax_type, root, imported, record_module)
    end
    local function reject_references(type_ref)
        if type_ref.kind == "reference" then
            fail(type_ref.location, "reference types are only allowed as behavior arguments")
        elseif type_ref.kind == "array" then
            reject_references(type_ref.element)
        elseif type_ref.kind == "optional" then
            reject_references(type_ref.value)
        else
            for _, argument in ipairs(type_ref.arguments) do reject_references(argument) end
        end
    end
    local function validate_signature(type_ref)
        if type_ref.kind == "array" then
            validate_signature(type_ref.element)
            return
        elseif type_ref.kind == "optional" then
            validate_signature(type_ref.value)
            return
        elseif type_ref.kind == "reference" then
            fail(type_ref.location, "reference types are only allowed as behavior arguments")
        end
        local name = table.concat(type_ref.parts, "::")
        if not type_ref.absolute then name = namespace .. "::" .. name end
        local kinds = declarations[name]
        local owner = declarations[name:match("^(.*)::Component$") or ""]
        if name == "iroha::Component" or (kinds and kinds.component and not kinds.trait)
            or (owner and owner.trait and owner.component) then
            fail(type_ref.locations[#type_ref.locations], "Component types cannot appear in Aleph signatures")
        end
        for _, argument in ipairs(type_ref.arguments) do validate_signature(argument) end
    end
    local function validate_payload_reference(type_ref)
        local target = type_ref.value
        if target.kind ~= "named" or #target.arguments > 0 then
            fail(type_ref.location, "reference types must name a Payload")
        end
        if is_builtin(target) then fail(type_ref.location, "reference types must name a Payload") end
        local name = table.concat(target.parts, "::")
        if not target.absolute then name = namespace .. "::" .. name end
        local kinds = declarations[name]
        if kinds and not kinds.payload then
            fail(type_ref.location, "reference types must name a Payload")
        end
        validate_signature(target)
    end
    local function signature_type(syntax_type)
        local type_ref = resolve(syntax_type)
        validate_signature(type_ref)
        return type_ref
    end
    local function argument_type(syntax_type)
        local type_ref = resolve(syntax_type)
        if type_ref.kind == "reference" then
            validate_payload_reference(type_ref)
        else
            validate_signature(type_ref)
        end
        return type_ref
    end
    for _, declaration in ipairs(syntax.declarations) do
        local kinds = declarations[namespace .. "::" .. declaration.name.text]
        local entry = {
            kind = declaration.kind, name = declaration.name.text, location = declaration.name,
            world_scoped = declaration.world_scoped,
            paired = kinds.trait and kinds.component or false,
            members = {}, implements = {}, requirements = {}
        }
        local members, implementations = {}, {}
        local requirements = {require = {}, own = {}}
        for _, member in ipairs(declaration.members) do
            if member.kind == "implement" or member.kind == "require" or member.kind == "own" then
                reject_references(member.type)
                local type_ref = resolve(member.type)
                local key = type_key(type_ref, namespace)
                local known = declarations[key]
                local location = member.type.location or member.type.parts[1]
                if member.kind == "implement" then
                    if type_ref.kind ~= "named" or (known and not known.trait) then
                        fail(location, "implement requires a Trait type")
                    end
                    if implementations[key] then fail(location, "duplicate Trait implementation '" .. key .. "'") end
                    implementations[key] = true
                    entry.implements[#entry.implements + 1] = {type = type_ref, location = location}
                else
                    if type_ref.kind ~= "named" or (known and not known.payload) then
                        fail(location, "require and own expect a Payload type")
                    end
                    local same_storage = requirements[member.kind]
                    if same_storage[key] then fail(location, "duplicate Payload requirement '" .. key .. "'") end
                    same_storage[key] = true
                    entry.requirements[#entry.requirements + 1] = {
                        type = type_ref, owned = member.kind == "own", transient = member.transient, location = location
                    }
                end
            else
                declare(members, member.name, "member")
                local contract = {kind = member.kind, name = identifier(member.name), location = member.name}
                if member.kind == "property" then
                    contract.type = signature_type(member.type)
                    contract.readonly = member.readonly
                elseif member.kind == "factory" then
                    contract.parameters = {}
                    local parameters = {}
                    for _, parameter in ipairs(member.parameters) do
                        declare(parameters, parameter.name, "parameter")
                        contract.parameters[#contract.parameters + 1] = {
                            name = identifier(parameter.name), type = argument_type(parameter.type),
                            location = parameter.name
                        }
                    end
                elseif member.kind == "field" then
                    contract.default = default_value(member.default)
                    if member.type then
                        reject_references(member.type)
                        contract.type = resolve(member.type)
                    else
                        contract.type = {
                            kind = "named", parts = {inferred_types[member.default.kind]},
                            locations = {member.default}, arguments = {}
                        }
                    end
                else
                    contract.result = member.result and signature_type(member.result)
                    contract.parameters = {}
                    local parameters = {}
                    for _, parameter in ipairs(member.parameters) do
                        declare(parameters, parameter.name, "parameter")
                        contract.parameters[#contract.parameters + 1] = {
                            name = identifier(parameter.name), type = argument_type(parameter.type), location = parameter.name
                        }
                    end
                end
                entry.members[#entry.members + 1] = contract
            end
        end
        model.declarations[#model.declarations + 1] = entry
    end
    model.sibling_imports = table.keys(sibling_imports)
    table.sort(model.sibling_imports)
    return model
end
