import("core.project.depend")
import("transform")

local function generated_file(target, sourcefile)
    return target:autogenfile(sourcefile, {
        rootdir = path.join(target:autogendir(), "rules", "aleph"),
        filename = path.filename(sourcefile) .. ".cppm"
    })
end

function load(target)
    for _, sourcefile in ipairs(target:sourcefiles()) do
        if path.extension(sourcefile) == ".aleph" then
            local config = target:fileconfig(sourcefile) or {}
            -- Register the partition even when the first prepare pass has yet to generate it.
            target:add("files", generated_file(target, sourcefile), {
                always_added = true,
                public = config.public
            })
        end
    end
end

function prepare(target, sourcebatch)
    local compiler_files = os.files(path.join(os.scriptdir(), "*.lua"))
    table.sort(compiler_files)
    for _, sourcefile in ipairs(sourcebatch.sourcefiles) do
        local output = generated_file(target, sourcefile)
        depend.on_changed(function ()
            cprint("${color.build.object}generating.aleph %s", sourcefile)
            transform(sourcefile, output)
        end, {
            changed = not os.isfile(output),
            -- The C++ module scanner has its own dependency stamp for the partition.
            dependfile = target:dependfile(output .. ".aleph-generate"),
            files = table.join({sourcefile}, compiler_files)
        })
    end
end
