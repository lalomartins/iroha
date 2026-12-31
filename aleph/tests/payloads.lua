import("lib.lua.pcall")

function main()
    local compiler = path.join(os.scriptdir(), "..", "rules", "aleph")
    local lexer = import("lexer", {rootdir = compiler})
    local parser = import("parser", {rootdir = compiler})
    local semantic = import("semantic", {rootdir = compiler})
    local cpp = import("cpp", {rootdir = compiler})
    local function analyze(source)
        return semantic(parser(lexer(source, "payloads.aleph")))
    end

    local model = analyze([[
module example
trait Entry { path: String[]! }
payload Content {
    path: String[]
    locked = false
    name = "Entry\nTitle"
    counts: Map<String, Int>
}
component Provider {
    implement Entry
    require Content
    own transient Content
    require persistent iroha::Children
    additional(): Float
}
]])
    local payload, component = model.declarations[2], model.declarations[3]
    assert(payload.kind == "payload" and payload.members[1].name == "path")
    assert(payload.members[1].type.kind == "array" and payload.members[1].type.element.parts[1] == "String")
    assert(payload.members[2].type.parts[1] == "Bool" and payload.members[2].default.value == false)
    assert(payload.members[3].default.value == "Entry\nTitle")
    assert(payload.members[4].type.parts[1] == "Map" and #payload.members[4].type.arguments == 2)
    assert(not component.requirements[1].transient and not component.requirements[1].owned)
    assert(component.requirements[2].transient and component.requirements[2].owned)
    assert(not component.requirements[3].transient and not component.requirements[3].owned)
    assert(component.implements[1].type.parts[1] == "Entry")
    assert(component.members[1].result.parts[1] == "Float")
    local output = cpp(model)
    assert(output:find("::std::vector<::std::string> path{};", 1, true))
    assert(output:find("::std::span<const ::std::string> get_path()", 1, true))
    assert(output:find(".owned = {::iroha::require_payload<Content>()}", 1, true))

    local function rejects(source, diagnostic)
        local ok, message = pcall(function () return cpp(analyze("module example\n" .. source)) end)
        assert(not ok and tostring(message):find(diagnostic, 1, true), tostring(message))
    end
    rejects("payload P { value: Int = 2147483648 }", "integer default is out of range for Int")
    rejects("payload P { value: Bool = 12 }", "literal default does not match the field type")
    rejects("payload P { value: Map<Int> }", "type 'Map' expects 2 type arguments")
    rejects("payload P { value: P }", "cyclic by-value Payload reference")
    rejects("payload P {} component C { implement P }", "implement requires a Trait type")
    rejects("component C { own T own transient T }", "duplicate Payload requirement")
    print("Aleph declaration tests passed")
end
