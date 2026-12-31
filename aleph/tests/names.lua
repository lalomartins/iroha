import("lib.lua.pcall")

function main()
    local compiler = path.join(os.scriptdir(), "..", "rules", "aleph")
    local lexer = import("lexer", {rootdir = compiler})
    local parser = import("parser", {rootdir = compiler})
    local semantic = import("semantic", {rootdir = compiler})
    local cpp = import("cpp", {rootdir = compiler})
    local function compile(source)
        return cpp(semantic(parser(lexer(source, "names.aleph"))))
    end

    local output = compile([[
module isekai::journal
import clockwork
import iroha
import clockwork
trait Entry {
    ordinary: objects::Name!
    relative: ::objects::Name!
    rooted: isekai::objects::Name!
    mixed: Pair<objects::Name, clockwork::ui::Button>!
    sibling: ::clockwork::ui::Button!
}
]])
    for _, name in ipairs({"iroha", "isekai", "clockwork"}) do
        local _, count = output:gsub("import " .. name .. ";", "")
        assert(count == 1, "expected one C++ import of " .. name)
    end
    for _, getter in ipairs({"ordinary", "relative", "rooted"}) do
        assert(output:find("::isekai::objects::Name get_" .. getter .. "()", 1, true))
    end
    assert(output:find("::std::pair<::isekai::objects::Name, ::clockwork::ui::Button> get_mixed()", 1, true))
    assert(output:find("::isekai::clockwork::ui::Button get_sibling()", 1, true))

    local standalone = compile("module example\ntrait Sample { value: iroha::Children! }")
    assert(standalone:find("import iroha;", 1, true))
    assert(not standalone:find("import example;", 1, true))
    assert(standalone:find("::iroha::Children get_value()", 1, true))

    local scoped = compile("module example\nworld trait Journal { world: Entity! }")
    assert(scoped:find("::iroha::WorldTrait<::example::Journal>", 1, true))
    assert(scoped:find("::iroha::Entity get_world()", 1, true))

    local function rejects(source, diagnostic)
        local ok, message = pcall(compile, source)
        assert(not ok and tostring(message):find(diagnostic, 1, true), tostring(message))
    end
    rejects("module example\ntrait notes::Entry {}", "names.aleph:2:12: trait definitions must use an unqualified name")
    rejects("module example\nimport clockwork::ui", "names.aleph:2:17: imports must name a top-level module")
    rejects("module example\nworld payload Journal {}", "names.aleph:2:7: expected trait")
    print("Aleph name resolution tests passed")
end
