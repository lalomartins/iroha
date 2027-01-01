local duration_type = "::std::chrono::duration<double, ::std::milli>"
local builtin_types = {
    Bool = "bool",
    String = "::std::string",
    Int = "::std::int32_t",
    Long = "::std::int64_t",
    Float = "float",
    Double = "double",
    Text = "::iroha::Text",
    Entity = "::iroha::Entity",
    WorldTime = "::iroha::WorldTime",
    WorldTimestamp = "::iroha::WorldTimestamp",
    TickerId = "::iroha::TickerId",
    ObserverId = "::iroha::ObserverId",
    Duration = duration_type,
    Timestamp = "::std::chrono::sys_time<" .. duration_type .. ">",
    Index = "::std::size_t",
    Pair = "::std::pair",
    Map = "::std::map",
    MultiMap = "::std::multimap"
}

local reserved = {}
for keyword in ([[
alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t char16_t char32_t
class compl concept const const_cast consteval constexpr constinit continue co_await co_return co_yield
decltype default delete do double dynamic_cast else enum explicit export extern false float for friend goto if
import inline int long mutable namespace new noexcept not not_eq nullptr operator or or_eq private protected
public register reinterpret_cast requires return short signed sizeof static static_assert static_cast struct
switch template this thread_local throw true try typedef typeid typename union unsigned using virtual void
volatile wchar_t while xor xor_eq
]]):gmatch("%S+") do
    reserved[keyword] = true
end

local function fail(location, message)
    raise("%s:%d:%d: %s", location.file, location.line, location.column, message)
end

local function cpp_identifier(name, location)
    if reserved[name] then fail(location, "C++ keyword '" .. name .. "' cannot be emitted as an identifier") end
    return name
end

local function cpp_name(name)
    for index, part in ipairs(name.parts) do cpp_identifier(part, name.locations[index]) end
    return (name.absolute and "::" or "") .. table.concat(name.parts, "::")
end

local function cpp_type(type_ref, payload, local_types)
    if not type_ref then return "void" end
    if type_ref.kind == "array" then
        local element = cpp_type(type_ref.element, payload, local_types)
        return payload and "::std::vector<" .. element .. ">" or "::std::span<const " .. element .. ">"
    elseif type_ref.kind == "optional" then
        return "::std::optional<" .. cpp_type(type_ref.value, payload, local_types) .. ">"
    elseif type_ref.kind == "reference" then
        return cpp_type(type_ref.value, payload, local_types)
    end
    local name = type_ref.parts[1]
    local builtin = not type_ref.absolute and builtin_types[name]
    local count = #type_ref.arguments
    if builtin then
        local arity = (name == "Pair" or name == "Map" or name == "MultiMap") and 2 or 0
        if count ~= arity then
            fail(type_ref.locations[1], "type '" .. name .. "' expects " .. arity .. " type arguments")
        end
    end
    local result = builtin or (not type_ref.absolute and local_types and local_types[name]) or cpp_name(type_ref)
    if count == 0 then return result end
    local arguments = {}
    for _, argument in ipairs(type_ref.arguments) do
        arguments[#arguments + 1] = cpp_type(argument, payload, local_types)
    end
    return result .. "<" .. table.concat(arguments, ", ") .. ">"
end

local function validate_members(trait, owner, factories)
    local taken = {
        call = true, entity = true, is_alive = true, AlephBehaviors = true, AlephImplementation = true,
        aleph_implementation = true, aleph_unpack = true,
        [owner] = true
    }
    if trait.paired then taken.Component = true end
    local function reserve(name, location)
        cpp_identifier(name, location)
        if taken[name] then fail(location, "C++ Trait member name collision for '" .. name .. "'") end
        taken[name] = true
    end
    for _, member in ipairs(trait.members) do reserve(member.name, member.location) end
    for _, factory in ipairs(factories or {}) do reserve(factory.name, factory.location) end
    for _, member in ipairs(trait.members) do
        if member.kind == "property" then
            reserve("get_" .. member.name, member.location)
            if not member.readonly then reserve("set_" .. member.name, member.location) end
        end
    end
end

local function string_literal(value)
    return '"' .. value:gsub('[%c"\\]', function (char)
        if char == '"' or char == "\\" then return "\\" .. char end
        return string.format("\\%03o", char:byte())
    end) .. '"'
end

local function cpp_default(field)
    local literal = field.default
    if not literal then return "{}" end
    local wrappers = {}
    local ref = field.type
    while ref.kind == "optional" do
        wrappers[#wrappers + 1] = ref
        ref = ref.value
    end
    local name = ref.kind == "named" and not ref.absolute and ref.parts[1]
    local type_name = cpp_type(ref, true)
    local text = type_name == "::iroha::Text"
    local id = name == "Index" or name == "TickerId" or name == "ObserverId"
    local duration = name == "Duration" or name == "WorldTime"
    local scalar = name == "Bool" or name == "String" or name == "Int" or name == "Long"
        or name == "Float" or name == "Double" or id or duration or text
    local matches = (literal.kind == "string" and (name == "String" or text))
        or (literal.kind == "boolean" and name == "Bool")
        or ((literal.kind == "integer" or literal.kind == "real") and (name == "Float" or name == "Double"))
        or (literal.kind == "integer" and (name == "Int" or name == "Long" or id))
        or ((literal.kind == "integer" or literal.kind == "real") and duration)
    if (scalar and not matches) or ref.kind == "array" or name == "Map" or name == "MultiMap"
        or name == "Pair" or name == "Timestamp" or name == "WorldTimestamp" then
        fail(literal.location, "literal default does not match the field type")
    end
    local expression, braced
    if literal.kind == "string" then
        local value = string_literal(literal.value)
        if text then
            local literal_expression = "::iroha::TextLiteral{::std::string{" .. value .. ", " .. #literal.value .. "}}"
            expression = "::iroha::Text{" .. literal_expression .. "}"
            braced = "{" .. literal_expression .. "}"
        elseif name == "String" then
            expression = "::std::string{" .. value .. ", " .. #literal.value .. "}"
            braced = "{" .. value .. ", " .. #literal.value .. "}"
        else
            expression = value
            braced = "{" .. value .. "}"
        end
    elseif literal.kind == "boolean" then
        expression = literal.value and "true" or "false"
        braced = "{" .. expression .. "}"
    else
        local sign, digits, suffix = literal.value:match("^([+-]?)(%d+)(.*)$")
        digits = digits:gsub("^0+", "")
        if digits == "" then digits = "0" end
        local number = (sign == "-" and "-" or "") .. digits .. suffix
        if name == "Int" or name == "Long" then
            local limit = name == "Int" and "2147483647" or "9223372036854775807"
            if sign == "-" then limit = name == "Int" and "2147483648" or "9223372036854775808" end
            if #digits > #limit or (#digits == #limit and digits > limit) then
                fail(literal.location, "integer default is out of range for " .. name)
            end
            if number == "-9223372036854775808" then number = "-9223372036854775807LL - 1" end
            if name == "Long" and number ~= "-9223372036854775807LL - 1" then number = number .. "LL" end
        elseif name == "Float" or name == "Double" then
            if suffix == "" then number = number .. ".0" end
            if name == "Float" then number = number .. "f" end
        elseif sign == "-" and (name == "Index" or name == "TickerId" or name == "ObserverId") then
            fail(literal.location, "integer default is out of range for " .. name)
        end
        expression = number
        braced = "{" .. number .. "}"
    end
    if #wrappers == 0 then return braced end
    for index = #wrappers, 2, -1 do
        expression = cpp_type(wrappers[index], true) .. "{" .. expression .. "}"
    end
    return "{" .. expression .. "}"
end

local function behavior_field(result, name, parameters, local_types)
    local signature = {"const ::iroha::Component&"}
    for _, parameter in ipairs(parameters) do
        signature[#signature + 1] = cpp_type(parameter.type, false, local_types)
    end
    return "::iroha::Behavior<" .. result .. "(" .. table.concat(signature, ", ") .. ")> " .. name .. ";"
end

local function factory_type(factory, local_types)
    local arguments = {}
    for _, parameter in ipairs(factory.parameters) do
        arguments[#arguments + 1] = cpp_type(parameter.type, false, local_types)
    end
    return "::iroha::Factory<" .. table.concat(arguments, ", ") .. ">"
end

local function factory_behavior(factory, local_types)
    local signature = {"::iroha::Entity"}
    for _, parameter in ipairs(factory.parameters) do
        signature[#signature + 1] = cpp_type(parameter.type, false, local_types)
    end
    return "::iroha::Behavior<void(" .. table.concat(signature, ", ") .. ")>"
end

local function payload_order(payloads, namespace)
    local named, active, done, ordered = {}, {}, {}, {}
    for _, payload in ipairs(payloads) do
        named[payload.name] = payload
        named["::" .. namespace .. "::" .. payload.name] = payload
    end
    local visit
    local function dependency(type_ref)
        -- A vector can hold a forward-declared element, including a recursive Payload.
        if type_ref.kind == "array" then return end
        if type_ref.kind == "optional" then
            dependency(type_ref.value)
            return
        end
        if type_ref.kind == "reference" then return end
        local payload = named[cpp_name(type_ref)]
        if payload and (type_ref.absolute or not builtin_types[type_ref.parts[1]]) then
            visit(payload, type_ref.locations[1])
        end
        for _, argument in ipairs(type_ref.arguments) do dependency(argument) end
    end
    visit = function (payload, location)
        if done[payload] then return end
        if active[payload] then fail(location, "cyclic by-value Payload reference to '" .. payload.name .. "'") end
        active[payload] = true
        for _, field in ipairs(payload.members) do dependency(field.type) end
        active[payload] = nil
        done[payload] = true
        ordered[#ordered + 1] = payload
    end
    for _, payload in ipairs(payloads) do visit(payload, payload.location) end
    return ordered
end

function main(model)
    local namespace = cpp_name(model.namespace)
    local module = table.concat(model.namespace.parts, ".")
    local out = {"module;", ""}
    local function line(text) out[#out + 1] = text or "" end
    if #model.declarations > 0 then
        line("#include <chrono>")
        line("#include <concepts>")
        line("#include <cstddef>")
        line("#include <cstdint>")
        line("#include <map>")
        line("#include <optional>")
        line("#include <span>")
        line("#include <string>")
        line("#include <utility>")
        line("#include <vector>")
        line()
    end
    line("export module " .. module .. ":types;")
    line()
    for _, imported in ipairs(model.imports) do
        line("import " .. cpp_identifier(imported.text, imported) .. ";")
    end
    for _, sibling in ipairs(model.sibling_imports) do line("import " .. sibling .. ";") end
    line()
    if #model.declarations == 0 then
        line("export namespace " .. namespace .. " {}")
        return table.concat(out, "\n") .. "\n"
    end

    line("export namespace " .. namespace .. " {")
    local payloads, traits, components, local_traits, local_types = {}, {}, {}, {}, {}
    local component_by_name = {}
    local sections = {payload = payloads, trait = traits, component = components}
    for _, declaration in ipairs(model.declarations) do
        cpp_identifier(declaration.name, declaration.location)
        if not (declaration.paired and declaration.kind == "component") then
            line("struct " .. declaration.name .. ";")
        end
        local section = sections[declaration.kind]
        section[#section + 1] = declaration
        if declaration.kind == "trait" then local_traits[declaration.name] = true end
        if declaration.kind == "component" then component_by_name[declaration.name] = declaration end
        if declaration.kind ~= "component" then
            local_types[declaration.name] = "::" .. namespace .. "::" .. declaration.name
        end
    end
    line()

    for _, payload in ipairs(payload_order(payloads, namespace)) do
        local owner = "::" .. namespace .. "::" .. payload.name
        line("struct " .. payload.name .. " {")
        local fields, comparisons = {}, {}
        for _, field in ipairs(payload.members) do
            cpp_identifier(field.name, field.location)
            if field.name == payload.name then fail(field.location, "field matches its Payload name") end
            line("    " .. cpp_type(field.type, true) .. " " .. field.name .. cpp_default(field) .. ";")
            fields[#fields + 1] = "decltype(" .. field.name .. ")"
            comparisons[#comparisons + 1] = "static_cast<bool>(left." .. field.name ..
                " == right." .. field.name .. ")"
        end
        line()
        line("    friend auto aleph_equality_fields(" .. payload.name .. "*) ->")
        line("        ::iroha::detail::AlephEqualityFields<" .. table.concat(fields, ", ") .. ">;")
        line()
        line("    template <typename AlephSelf>")
        line("        requires ::std::same_as<AlephSelf, " .. owner ..
            "> && (::iroha::detail::aleph_payload_comparable<AlephSelf>())")
        if #fields == 0 then
            line("    friend constexpr bool operator==(const AlephSelf&, const " .. owner .. "&) { return true; }")
        else
            line("    friend constexpr bool operator==(const AlephSelf& left, const " .. owner .. "& right) {")
            line("        return " .. table.concat(comparisons, "\n            && ") .. ";")
            line("    }")
        end
        line("};")
        line()
    end

    local definitions = {}
    for _, trait in ipairs(traits) do
        local name = trait.name
        local owner = "::" .. namespace .. "::" .. name
        local paired_factories = {}
        if trait.paired then
            local component = component_by_name[name]
            if component then
                for _, member in ipairs(component.members) do
                    if member.kind == "factory" then paired_factories[#paired_factories + 1] = member end
                end
            end
        end
        validate_members(trait, name, paired_factories)
        local base = trait.world_scoped and "WorldTrait" or "Trait"
        line("struct " .. name .. " : ::iroha::" .. base .. "<" .. owner .. "> {")
        if trait.paired then
            if name == "Component" then fail(trait.location, "paired Trait cannot be named 'Component' in C++") end
            line("    struct Component;")
        end
        local fields, bindings = {}, {}
        local groups = {behaviors = {}, get = {}, set = {}}
        local assignments = {}

        local function behavior(result, method, parameters, group, slot)
            local signature, arguments = {}, {}
            for _, parameter in ipairs(parameters) do
                signature[#signature + 1] = cpp_type(parameter.type) .. " " ..
                    cpp_identifier(parameter.name, parameter.location)
                arguments[#arguments + 1] = "::std::move(" .. parameter.name .. ")"
            end
            local args = "(" .. table.concat(signature, ", ") .. ") const"
            line("    " .. result .. " " .. method .. args .. ";")
            fields[#fields + 1] = behavior_field(result, method, parameters)
            local group_fields = groups[group]
            group_fields[#group_fields + 1] = behavior_field(result, slot, parameters)
            assignments[#assignments + 1] = "            ." .. method .. " = ::std::move(input." .. group .. "." .. slot .. "),"
            bindings[#bindings + 1] = "            .template bind<&" .. owner .. "::" .. method ..
                ", Group, &AlephBehaviors::" .. method .. ">()"
            definitions[#definitions + 1] = "inline auto " .. name .. "::" .. method .. args .. " -> " .. result ..
                " {\n    " .. (result == "void" and "" or "return ") .. "this->call<&" ..
                owner .. "::" .. method .. ">(" .. table.concat(arguments, ", ") .. ");\n}"
        end

        for _, member in ipairs(trait.members) do
            if member.kind == "method" then
                behavior(cpp_type(member.result), member.name, member.parameters, "behaviors", member.name)
            else
                local getter = "get_" .. member.name
                local value = cpp_type(member.type)
                behavior(value, getter, {}, "get", member.name)
                local binding = value .. ", &" .. owner .. "::" .. getter
                if not member.readonly then
                    local setter = "set_" .. member.name
                    behavior("void", setter, {{name = "value", type = member.type, location = member.location}},
                        "set", member.name)
                    binding = binding .. ", &" .. owner .. "::" .. setter
                end
                line("    ::iroha::Property<" .. binding .. "> " .. member.name .. "{*this};")
            end
        end
        for _, factory in ipairs(paired_factories) do
            line("    static " .. factory_type(factory) .. " " .. factory.name .. ";")
        end
        line()
        line("    struct AlephBehaviors {")
        for _, field in ipairs(fields) do line("        " .. field) end
        line("    };")
        line()
        line("    struct AlephImplementation {")
        for _, group in ipairs({"behaviors", "get", "set"}) do
            if #groups[group] > 0 then
                line("        struct {")
                for _, field in ipairs(groups[group]) do line("            " .. field) end
                line("        } " .. group .. ";")
            end
        end
        line("    };")
        line()
        line("    static AlephBehaviors aleph_unpack(AlephImplementation " ..
            (#assignments > 0 and "input" or "") .. ") {")
        line("        return {")
        for _, assignment in ipairs(assignments) do line(assignment) end
        line("        };")
        line("    }")
        line()
        line("    template <auto Group>")
        line("    static ::iroha::TraitImplementation aleph_implementation() {")
        line("        return ::iroha::implement<" .. owner .. ">()" ..
            (#bindings == 0 and ";" or "\n" .. table.concat(bindings, "\n") .. ";"))
        line("    }")
        line("};")
        line()
    end

    for _, component in ipairs(components) do
        local name = component.paired and component.name .. "::Component" or component.name
        local class_name = component.paired and "Component" or component.name
        local owner = "::" .. namespace .. "::" .. name
        local scope_types = component.paired and local_types or nil
        local occupied = {
            Implementation = true, aleph_install = true, aleph_component_contract = true, [class_name] = true
        }
        local implementation_names = {behaviors = true, factories = true, on = true}
        local implementations = {}
        local groups, assignments = {}, {}
        local function field_name(field, location)
            cpp_identifier(field, location)
            if occupied[field] then fail(location, "C++ Component member name collision for '" .. field .. "'") end
            occupied[field] = true
            return field
        end
        local methods, factories = {}, {}
        for _, member in ipairs(component.members) do
            if member.kind == "factory" then
                factories[#factories + 1] = member
            else
                methods[#methods + 1] = member
            end
        end
        for _, method in ipairs(methods) do field_name(method.name, method.location) end
        if not component.paired then
            for _, factory in ipairs(factories) do field_name(factory.name, factory.location) end
        end
        line("struct " .. name .. " {")
        line("    using aleph_component_contract = void;")
        for _, implementation in ipairs(component.implements) do
            local trait = cpp_type(implementation.type)
            if not implementation.type.absolute and local_traits[implementation.type.parts[1]] then
                trait = "::" .. namespace .. "::" .. trait
            end
            local base = implementation.type.parts[#implementation.type.parts]
            local group, suffix = base, 2
            while occupied[group] or implementation_names[group] do
                group = base .. "_" .. suffix
                suffix = suffix + 1
            end
            occupied[group] = true
            line("    " .. trait .. "::AlephBehaviors " .. group .. ";")
            groups[#groups + 1] = "        " .. trait .. "::AlephImplementation " .. group .. ";"
            assignments[#assignments + 1] = "            ." .. group .. " = " .. trait ..
                "::aleph_unpack(::std::move(input." .. group .. ")),"
            implementations[#implementations + 1] = trait .. "::aleph_implementation<&" .. owner .. "::" .. group .. ">()"
        end
        if not component.paired then
            for _, factory in ipairs(factories) do
                line("    static " .. factory_type(factory, scope_types) .. " " .. factory.name .. ";")
            end
        end
        local extra = {}
        for _, method in ipairs(methods) do
            local field = behavior_field(cpp_type(method.result, false, scope_types), method.name, method.parameters,
                scope_types)
            line("    " .. field)
            extra[#extra + 1] = "            " .. field
            assignments[#assignments + 1] = "            ." .. method.name ..
                " = ::std::move(input.behaviors." .. method.name .. "),"
        end
        line()
        line("    struct Implementation {")
        for _, group in ipairs(groups) do line(group) end
        if #extra > 0 then
            line("        struct {")
            for _, field in ipairs(extra) do line(field) end
            line("        } behaviors;")
        end
        if #factories > 0 then
            line("        struct {")
            for _, factory in ipairs(factories) do
                line("            " .. factory_behavior(factory, scope_types) .. " " .. factory.name .. ";")
            end
            line("        } factories;")
        end
        line("        ::iroha::Component::Lifecycle on;")
        line("    };")
        line()
        line("    static void aleph_install(Implementation input);")
        line("};")
        line()
        local shared, owned = {}, {}
        for _, requirement in ipairs(component.requirements) do
            local group = requirement.owned and owned or shared
            group[#group + 1] = "::iroha::require_payload<" .. cpp_type(requirement.type, true, scope_types) .. ">()"
        end
        for _, factory in ipairs(factories) do
            definitions[#definitions + 1] = "inline " .. factory_type(factory, scope_types) .. " " ..
                component.name .. "::" .. factory.name .. ";"
        end
        local install = {
            "inline void " .. name .. "::aleph_install(Implementation input) {",
            "    ::iroha::define(::iroha::ComponentDefinition<" .. owner .. ">{",
            "        .behaviors = {\n" .. table.concat(assignments, "\n") .. "\n        },",
            "        .shared = {" .. table.concat(shared, ", ") .. "},",
            "        .owned = {" .. table.concat(owned, ", ") .. "},",
            "        .on = ::std::move(input.on),",
            "        .implements = {" .. table.concat(implementations, ", ") .. "},",
            "    });",
        }
        for _, factory in ipairs(factories) do
            install[#install + 1] = "    ::" .. namespace .. "::" .. component.name .. "::" .. factory.name ..
                ".build = ::std::move(input.factories." .. factory.name .. ");"
        end
        install[#install + 1] = "}"
        definitions[#definitions + 1] = table.concat(install, "\n")
    end
    for _, definition in ipairs(definitions) do
        line(definition)
        line()
    end

    -- Imported declarations resolve in C++; check their Component marker after types are complete.
    local checked = {}
    local function check_signature(type_ref)
        if not type_ref then return end
        if type_ref.kind == "array" then
            check_signature(type_ref.element)
            return
        elseif type_ref.kind == "optional" then
            check_signature(type_ref.value)
            return
        elseif type_ref.kind == "reference" then
            check_signature(type_ref.value)
            return
        end
        for _, argument in ipairs(type_ref.arguments) do check_signature(argument) end
        if not type_ref.absolute and builtin_types[type_ref.parts[1]] then return end
        local name = cpp_type(type_ref)
        if checked[name] then return end
        checked[name] = true
        local location = type_ref.locations[#type_ref.locations]
        local diagnostic = string.format("%s:%d:%d: Component types cannot appear in Aleph signatures",
            location.file, location.line, location.column)
        line("static_assert(![]<typename T> { return requires { typename T::aleph_component_contract; }; }")
        line("    .template operator()<" .. name .. ">(), " .. string_literal(diagnostic) .. ");")
    end
    for _, declarations in ipairs({traits, components}) do
        for _, declaration in ipairs(declarations) do
            for _, member in ipairs(declaration.members) do
                check_signature(member.type or member.result)
                for _, parameter in ipairs(member.parameters or {}) do check_signature(parameter.type) end
            end
        end
    end

    -- Payload registration precedes installation of working Component definitions.
    line("inline void aleph_register_types() {")
    for _, payload in ipairs(payloads) do
        line("    ::iroha::register_payload<" .. payload.name .. ">();")
    end
    line("}")
    if #components > 0 then line("void implement_module();") end
    line("}")
    return table.concat(out, "\n") .. "\n"
end
