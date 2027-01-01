import("lib.lua.pcall")

function main()
    local compiler = path.join(os.scriptdir(), "..", "rules", "aleph")
    local lexer = import("lexer", {rootdir = compiler})
    local parser = import("parser", {rootdir = compiler})
    local semantic = import("semantic", {rootdir = compiler})
    local cpp = import("cpp", {rootdir = compiler})
    local function compile(source, modules)
        return cpp(semantic(parser(lexer(source, "names.aleph")), modules))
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

    local siblings = compile([[
module isekai::combat
import encounters
trait Combat {
    sibling: reports::DefeatReport!
    relative: ::reports::DefeatReport!
    rooted: isekai::reports::DefeatReport!
    external: encounters::DefeatReport!
    forced: ::encounters::DefeatReport!
    nested: Pair<String, reports::detail::Stats?>!
    local_type: isekai::combat::Combat!
    root_type: isekai::aliases::Code!
}
]], {isekai = true, ["isekai.combat"] = true, ["isekai.reports"] = true, ["isekai.encounters"] = true})
    for _, getter in ipairs({"sibling", "relative", "rooted"}) do
        assert(siblings:find("::isekai::reports::DefeatReport get_" .. getter, 1, true))
    end
    local _, copies = siblings:gsub("import isekai%.reports;", "")
    assert(copies == 1)
    assert(siblings:find("import isekai.encounters;", 1, true))
    assert(siblings:find("::encounters::DefeatReport get_external()", 1, true))
    assert(siblings:find("::isekai::encounters::DefeatReport get_forced()", 1, true))
    assert(siblings:find("import isekai;", 1, true))
    assert(not siblings:find("import isekai.combat;", 1, true))
    assert(not siblings:find("import isekai.aliases;", 1, true))
    assert(not siblings:find("import isekai.reports.detail;", 1, true))

    local no_root = compile("module isekai::combat\ncomponent Combat { require reports::DefeatReport }",
        {["isekai.reports"] = true})
    assert(no_root:find("import isekai.reports;", 1, true))
    assert(not no_root:find("import isekai;", 1, true))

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
