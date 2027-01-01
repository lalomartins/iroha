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
    groups: MultiMap<String, Int>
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
    assert(payload.members[5].type.parts[1] == "MultiMap" and #payload.members[5].type.arguments == 2)
    assert(not component.requirements[1].transient and not component.requirements[1].owned)
    assert(component.requirements[2].transient and component.requirements[2].owned)
    assert(not component.requirements[3].transient and not component.requirements[3].owned)
    assert(component.implements[1].type.parts[1] == "Entry")
    assert(component.members[1].result.parts[1] == "Float")
    local output = cpp(model)
    assert(output:find("::std::vector<::std::string> path{};", 1, true))
    assert(output:find("::std::multimap<::std::string, ::std::int32_t> groups{};", 1, true))
    assert(output:find("::std::span<const ::std::string> get_path()", 1, true))
    assert(output:find(".owned = {::iroha::require_payload<Content>()}", 1, true))

    local paired = analyze([[
module example
component Entry { implement example::Entry }
trait Entry { next(): Entry }
]])
    assert(paired.declarations[1].paired and paired.declarations[2].paired)
    local paired_output = cpp(paired)
    assert(paired_output:find("struct Component;", 1, true))
    assert(paired_output:find("struct Entry::Component {", 1, true))
    assert(paired_output:find("ComponentDefinition<::example::Entry::Component>", 1, true))
    local imported = cpp(analyze([[
module example
import objects
trait Entry { get(): objects::Catalog }
]]))
    assert(imported:find("typename T::aleph_component_contract", 1, true))
    assert(imported:find("operator()<::objects::Catalog>()", 1, true))

    local optional = analyze([[
module example
trait Entry {
    foo: Int?!
    bar: iroha::Text[]?!
    qux: iroha::Text?[]!
}
payload Content {
    foo: Int?
    bar: iroha::Text[]?
    qux: iroha::Text?[]
    defaulted: Int? = 5
    text: Text? = "Note"
}
]])
    local optional_trait, optional_payload = optional.declarations[1], optional.declarations[2]
    assert(optional_trait.members[1].type.kind == "optional")
    assert(optional_trait.members[2].type.kind == "optional"
        and optional_trait.members[2].type.value.kind == "array")
    assert(optional_trait.members[3].type.kind == "array"
        and optional_trait.members[3].type.element.kind == "optional")
    local optional_output = cpp(optional)
    assert(optional_output:find("#include <optional>", 1, true))
    assert(optional_output:find("::std::optional<::std::int32_t> get_foo()", 1, true))
    assert(optional_output:find("::std::optional<::std::span<const ::iroha::Text>> get_bar()", 1, true))
    assert(optional_output:find("::std::span<const ::std::optional<::iroha::Text>> get_qux()", 1, true))
    assert(optional_payload.kind == "payload")
    assert(optional_output:find("::std::optional<::std::int32_t> foo{};", 1, true))
    assert(optional_output:find("::std::optional<::std::vector<::iroha::Text>> bar{};", 1, true))
    assert(optional_output:find("::std::vector<::std::optional<::iroha::Text>> qux{};", 1, true))
    assert(optional_output:find("::std::optional<::std::int32_t> defaulted{5};", 1, true))
    assert(optional_output:find(
        "::std::optional<::iroha::Text> text{::iroha::Text{::iroha::TextLiteral{::std::string{\"Note\", 4}}}};",
        1, true))

    local primitives = analyze([[
module example
trait Clock {
    elapsed: Duration!
    moment: Timestamp!
    cursor: Index!
    world_elapsed: WorldTime
    world_moment: WorldTimestamp!
    ticker: TickerId!
    observer: ObserverId!
    schedule(delay: Duration, at: Timestamp): TickerId
}
payload Sample {
    elapsed: Duration
    moment: Timestamp
    cursor: Index
    world_elapsed: WorldTime
    world_moment: WorldTimestamp
    ticker: TickerId
    observer: ObserverId
    timeout: Duration = 5
    offset: Duration? = 1.5
    count: Index = 2
}
]])
    local primitives_output = cpp(primitives)
    assert(primitives_output:find("#include <chrono>", 1, true))
    assert(primitives_output:find("#include <cstddef>", 1, true))
    local duration = "::std::chrono::duration<double, ::std::milli>"
    local timestamp = "::std::chrono::sys_time<" .. duration .. ">"
    assert(primitives_output:find(duration .. " get_elapsed()", 1, true))
    assert(primitives_output:find(timestamp .. " get_moment()", 1, true))
    assert(primitives_output:find("::std::size_t get_cursor()", 1, true))
    assert(primitives_output:find("::iroha::WorldTime get_world_elapsed()", 1, true))
    assert(primitives_output:find("::iroha::WorldTimestamp get_world_moment()", 1, true))
    assert(primitives_output:find("::iroha::TickerId get_ticker()", 1, true))
    assert(primitives_output:find("::iroha::ObserverId get_observer()", 1, true))
    assert(primitives_output:find(
        "::iroha::TickerId schedule(" .. duration .. " delay, " .. timestamp .. " at) const;",
        1, true))
    assert(primitives_output:find(duration .. " elapsed{};", 1, true))
    assert(primitives_output:find(timestamp .. " moment{};", 1, true))
    assert(primitives_output:find("::std::size_t cursor{};", 1, true))
    assert(primitives_output:find("::iroha::WorldTime world_elapsed{};", 1, true))
    assert(primitives_output:find("::iroha::WorldTimestamp world_moment{};", 1, true))
    assert(primitives_output:find("::iroha::TickerId ticker{};", 1, true))
    assert(primitives_output:find("::iroha::ObserverId observer{};", 1, true))
    assert(primitives_output:find(duration .. " timeout{5};", 1, true))
    assert(primitives_output:find("::std::optional<" .. duration .. "> offset{1.5};", 1, true))
    assert(primitives_output:find("::std::size_t count{2};", 1, true))

    local factories = analyze([[
module example
payload Content { unlocked = false }
trait Entry { unlocked: Bool! }
component Entry {
    implement Entry
    own Content
    factory create(parent: Entity, name: String, content: &Content)
    factory make_empty()
    consume(content: &Content): Bool
}
component Standalone {
    factory build(value: Int)
}
]])
    local paired_component = factories.declarations[3]
    local factory_member = paired_component.members[1]
    assert(factory_member.kind == "factory" and factory_member.name == "create")
    assert(factory_member.parameters[3].type.kind == "reference")
    assert(factory_member.parameters[3].type.value.parts[1] == "Content")
    local factory_output = cpp(factories)
    assert(factory_output:find(
        "static ::iroha::Factory<::iroha::Entity, ::std::string, Content> create;",
        1, true))
    assert(factory_output:find("static ::iroha::Factory<> make_empty;", 1, true))
    assert(factory_output:find("static ::iroha::Factory<::std::int32_t> build;", 1, true))
    assert(factory_output:find(
        "::iroha::Behavior<void(::iroha::Entity, ::iroha::Entity, ::std::string, ::example::Content)> create;",
        1, true))
    assert(factory_output:find(
        "::iroha::Behavior<bool(const ::iroha::Component&, ::example::Content)> consume;",
        1, true))
    assert(factory_output:find("} factories;", 1, true))
    assert(factory_output:find("::iroha::Component::Lifecycle on;", 1, true))
    assert(factory_output:find(".on = ::std::move(input.on),", 1, true))
    assert(factory_output:find(
        "inline ::iroha::Factory<::iroha::Entity, ::std::string, ::example::Content> Entry::create;",
        1, true))
    assert(factory_output:find("Entry::create.build = ::std::move(input.factories.create);", 1, true))
    assert(factory_output:find("::example::Standalone::build.build = ::std::move(input.factories.build);", 1, true))

    local function rejects(source, diagnostic)
        local ok, message = pcall(function () return cpp(analyze("module example\n" .. source)) end)
        assert(not ok and tostring(message):find(diagnostic, 1, true), tostring(message))
    end
    rejects("payload P { value: Int = 2147483648 }", "integer default is out of range for Int")
    rejects("payload P { value: Bool = 12 }", "literal default does not match the field type")
    rejects("payload P { value: Map<Int> }", "type 'Map' expects 2 type arguments")
    rejects("payload P { value: MultiMap<Int> }", "type 'MultiMap' expects 2 type arguments")
    rejects("payload P { value: MultiMap<String, Int> = \"no\" }", "literal default does not match the field type")
    rejects("payload P { value: P }", "cyclic by-value Payload reference")
    rejects("payload P { value: P? }", "cyclic by-value Payload reference")
    rejects("payload P { value: Int? = \"nope\" }", "literal default does not match the field type")
    rejects("payload P { value: Duration = \"nope\" }", "literal default does not match the field type")
    rejects("payload P { value: Index = 1.5 }", "literal default does not match the field type")
    rejects("payload P { value: Index = -1 }", "integer default is out of range for Index")
    rejects("payload P { value: Timestamp = 1 }", "literal default does not match the field type")
    rejects("payload P {} trait T { consume(value: &WorldTime) }", "reference types must name a Payload")
    rejects("payload P {} trait T { consume(value: &iroha::WorldTime) }",
        "reference types must name a Payload")
    rejects("component C {} trait T { value: C? }", "Component types cannot appear")
    rejects("component C { factory make() factory make() }", "duplicate member 'make'")
    rejects("component C { make() factory make() }", "duplicate member 'make'")
    rejects("trait Entry { create() } component Entry { factory create() }",
        "C++ Trait member name collision for 'create'")
    rejects("component C {} component D { factory make(value: C) }", "Component types cannot appear")
    rejects("payload P { value: &P }", "reference types are only allowed as behavior arguments")
    rejects("payload P {} trait T { value: &P! }",
        "reference types are only allowed as behavior arguments")
    rejects("payload P {} trait T { consume(value: &P): &P }",
        "reference types are only allowed as behavior arguments")
    rejects("payload P {} trait T { consume(value: &String) }", "reference types must name a Payload")
    rejects("payload P {} component C { consume(value: &P[]) }", "reference types must name a Payload")
    rejects("payload P {} component C { consume(value: Map<String, &P>) }",
        "reference types are only allowed as behavior arguments")
    rejects("trait T {} payload P {} component C { consume(value: &T) }",
        "reference types must name a Payload")
    rejects("component C {} component D { consume(value: &C) }",
        "reference types must name a Payload")
    rejects("payload P {} component C { require &P }", "reference types are only allowed as behavior arguments")
    rejects("payload P {} component C { factory make(value: &String) }", "reference types must name a Payload")
    rejects("payload P {} component C { require P? }", "require and own expect a Payload type")
    rejects("payload P {} component C { implement P }", "implement requires a Trait type")
    rejects("component C { own T own transient T }", "duplicate Payload requirement")
    rejects("trait Entry {} trait Entry {}", "duplicate declaration 'Entry'")
    rejects("component Entry {} component Entry {}", "duplicate declaration 'Entry'")
    rejects("component Entry {} payload Entry {}", "duplicate declaration 'Entry'")
    rejects("payload Entry {} trait Entry {}", "duplicate declaration 'Entry'")
    rejects("component C {} trait T { value: C! }", "payloads.aleph:2:33: Component types cannot appear")
    rejects("component C {} trait T { put(value: Map<String, example::C[]>) }", "Component types cannot appear")
    rejects("component C {} component D { get(): C }", "Component types cannot appear")
    rejects("trait Entry {} component Entry {} trait Other { get(): Entry::Component }",
        "Component types cannot appear")
    rejects("trait Entry { Component: Bool } component Entry {}", "C++ Trait member name collision for 'Component'")
    print("Aleph declaration tests passed")
end
