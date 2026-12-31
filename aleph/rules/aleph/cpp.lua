local builtin_types = {
    Bool = "bool",
    String = "::std::string",
    Int = "::std::int32_t",
    Long = "::std::int64_t",
    Float = "float",
    Double = "double",
    Text = "::iroha::Text",
    Entity = "::iroha::Entity",
    Pair = "::std::pair"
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

local function cpp_type(type_ref)
    if not type_ref then return "void" end
    local name = type_ref.parts[1]
    local builtin = not type_ref.absolute and builtin_types[name]
    local count = #type_ref.arguments
    if builtin then
        local arity = name == "Pair" and 2 or 0
        if count ~= arity then
            fail(type_ref.locations[1], "type '" .. name .. "' expects " .. arity .. " type arguments")
        end
    end
    local result = builtin or cpp_name(type_ref)
    if count == 0 then return result end
    local arguments = {}
    for _, argument in ipairs(type_ref.arguments) do
        arguments[#arguments + 1] = cpp_type(argument)
    end
    return result .. "<" .. table.concat(arguments, ", ") .. ">"
end

local function validate_members(trait, owner)
    local taken = {call = true, entity = true, is_alive = true, [owner] = true}
    local function reserve(name, location)
        cpp_identifier(name, location)
        if taken[name] then fail(location, "C++ Trait member name collision for '" .. name .. "'") end
        taken[name] = true
    end
    for _, member in ipairs(trait.members) do reserve(member.name, member.location) end
    for _, member in ipairs(trait.members) do
        if member.kind == "property" then
            reserve("get_" .. member.name, member.location)
            if not member.readonly then reserve("set_" .. member.name, member.location) end
        end
    end
end

function main(model)
    local namespace = cpp_name(model.namespace)
    local module = table.concat(model.namespace.parts, ".")
    local out = {"module;", ""}
    local function line(text) out[#out + 1] = text or "" end
    if #model.traits > 0 then
        line("#include <cstdint>")
        line("#include <string>")
        line("#include <utility>")
        line()
    end
    line("export module " .. module .. ":types;")
    line()
    for _, imported in ipairs(model.imports) do
        line("import " .. cpp_identifier(imported.text, imported) .. ";")
    end
    line()
    if #model.traits == 0 then
        line("export namespace " .. namespace .. " {}")
        return table.concat(out, "\n") .. "\n"
    end

    line("export namespace " .. namespace .. " {")
    for _, trait in ipairs(model.traits) do
        line("struct " .. cpp_identifier(trait.name, trait.location) .. ";")
    end
    line()

    local definitions = {}
    for _, trait in ipairs(model.traits) do
        local name = trait.name
        local owner = "::" .. namespace .. "::" .. name
        validate_members(trait, name)
        line("struct " .. name .. " : ::iroha::Trait<" .. owner .. "> {")

        local function behavior(result, method, parameters)
            local signature, arguments = {}, {}
            for _, parameter in ipairs(parameters) do
                signature[#signature + 1] = cpp_type(parameter.type) .. " " ..
                    cpp_identifier(parameter.name, parameter.location)
                arguments[#arguments + 1] = "::std::move(" .. parameter.name .. ")"
            end
            local args = "(" .. table.concat(signature, ", ") .. ") const"
            line("    " .. result .. " " .. method .. args .. ";")
            definitions[#definitions + 1] = "inline auto " .. name .. "::" .. method .. args .. " -> " .. result ..
                " {\n    " .. (result == "void" and "" or "return ") .. "this->call<&" ..
                owner .. "::" .. method .. ">(" .. table.concat(arguments, ", ") .. ");\n}"
        end

        for _, member in ipairs(trait.members) do
            if member.kind == "method" then
                behavior(cpp_type(member.result), member.name, member.parameters)
            else
                local getter = "get_" .. member.name
                local value = cpp_type(member.type)
                behavior(value, getter, {})
                local binding = value .. ", &" .. owner .. "::" .. getter
                if not member.readonly then
                    local setter = "set_" .. member.name
                    behavior("void", setter, {{name = "value", type = member.type, location = member.location}})
                    binding = binding .. ", &" .. owner .. "::" .. setter
                end
                line("    ::iroha::Property<" .. binding .. "> " .. member.name .. "{*this};")
            end
        end
        line("};")
        line()
    end
    for _, definition in ipairs(definitions) do
        line(definition)
        line()
    end
    line("}")
    return table.concat(out, "\n") .. "\n"
end
