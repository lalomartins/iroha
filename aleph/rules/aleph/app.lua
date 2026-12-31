import("core.project.depend")
import("transform")

local function output_file(target)
    return path.join(target:autogendir(), "rules", "aleph", "app.generated.cppm")
end

function load(target)
    target:add("files", output_file(target), {always_added = true})
end

local function input_files(target)
    local files = {}
    for _, project_target in ipairs(table.join({target}, target:orderdeps())) do
        for _, file in ipairs(project_target:sourcefiles()) do
            if path.extension(file) == ".aleph" then files[#files + 1] = file end
        end
    end
    files = table.unique(files)
    table.sort(files)
    return files
end

local function collect_models(sources, application)
    local roots = {[application] = {modules = {}, dependencies = {}}}
    local inputs = {iroha = true}
    for _, source in ipairs(sources) do
        local model = transform.analyze(source)
        local parts = model.namespace.parts
        local name, root = table.concat(parts, "."), parts[1]
        assert(root ~= "iroha" and name ~= "app.generated", "reserved Aleph application module " .. name)
        assert(not inputs[name], "multiple Aleph sources for module " .. name)
        inputs[name] = true
        local group = roots[root] or {modules = {}, dependencies = {}}
        roots[root] = group
        local install = false
        for _, declaration in ipairs(model.declarations) do
            install = install or declaration.kind == "component"
        end
        group.modules[#group.modules + 1] = {
            name = name, namespace = table.concat(parts, "::"),
            register = #model.declarations > 0, install = install
        }
        for _, imported in ipairs(model.imports) do
            if imported.text ~= root and imported.text ~= "iroha" then
                group.dependencies[imported.text] = true
            end
        end
    end
    return roots, inputs
end

local function sorted_keys(values)
    local keys = table.keys(values)
    table.sort(keys)
    return keys
end

local function initialization_order(roots, inputs, application)
    local order, visited, active, stack = {}, {}, {}, {}
    local function visit(name)
        if visited[name] then return end
        if active[name] then
            raise("cyclic Aleph initialization dependencies: %s -> %s", table.concat(stack, " -> "), name)
        end
        active[name] = true
        stack[#stack + 1] = name
        if roots[name] then
            for _, dependency in ipairs(sorted_keys(roots[name].dependencies)) do visit(dependency) end
        else
            inputs[name] = true
        end
        stack[#stack] = nil
        active[name] = nil
        visited[name] = true
        order[#order + 1] = name
    end
    for _, root in ipairs(sorted_keys(roots)) do
        if root ~= application then visit(root) end
    end
    visit(application)
    return order
end

local function generate(sources, application)
    local roots, inputs = collect_models(sources, application)
    local order = initialization_order(roots, inputs, application)
    local lines = {"export module app.generated;"}
    local function line(text) lines[#lines + 1] = text end
    for _, name in ipairs(sorted_keys(inputs)) do line("import " .. name .. ";") end
    for _, root in ipairs(sorted_keys(roots)) do
        local group = roots[root]
        table.sort(group.modules, function (left, right) return left.name < right.name end)
        line("")
        line("export namespace " .. root .. " {")
        line("void init_module() {")
        line("    ::iroha::initialize_module<[] {")
        for _, module in ipairs(group.modules) do
            if module.register then line("        ::" .. module.namespace .. "::aleph_register_types();") end
        end
        for _, module in ipairs(group.modules) do
            if module.install then line("        ::" .. module.namespace .. "::implement_module();") end
        end
        line("    }>();")
        line("}")
        line("}")
    end
    line("")
    line("export namespace " .. application .. " {")
    line("void init_iroha() {")
    line("    ::iroha::initialize_module<[] {")
    line("        ::iroha::init_module();")
    for _, root in ipairs(order) do
        if roots[root] then
            line("        ::" .. root .. "::init_module();")
        else
            line("        ::iroha::initialize_module<&::" .. root .. "::init_module>();")
        end
    end
    -- Future application-wide runtime setup follows module registration.
    line("    }>();")
    line("}")
    line("}")
    line("")
    line("export void init_iroha() { ::" .. application .. "::init_iroha(); }")
    return table.concat(lines, "\n") .. "\n"
end

function prepare(target)
    local application = target:extraconf("rules", "aleph.app", "namespace")
    assert(application and application:match("^[A-Za-z_][A-Za-z_0-9]*$") and application ~= "iroha",
        "aleph.app requires an application namespace, e.g. {namespace = 'isekai'}")
    local sources = input_files(target)
    local compiler_files = os.files(path.join(os.scriptdir(), "*.lua"))
    table.sort(compiler_files)
    local output = output_file(target)
    depend.on_changed(function ()
        print("generating.aleph %s", output)
        transform.write_output(output, generate(sources, application))
    end, {
        changed = not os.isfile(output),
        dependfile = target:dependfile(output .. ".aleph-generate"),
        files = table.join(sources, compiler_files),
        values = {application}
    })
end
