-- 配置 spdlog 依赖（优先使用系统安装版本）
add_requires("spdlog", {system = true})
add_requires("cli11", {system = true})

add_rules("mode.debug", "mode.release")

-- xmake 的模式名区分大小写，这里统一按小写判断，兼容 "Debug" / "debug"
local IS_DEBUG = tostring(get_config("mode") or ""):lower() == "debug"

-- ===== Skia 静态库：xmake 驱动 GN/Ninja 构建 =====
local SKIA_ROOT   = "/home/yanjiangha/mirrors/sda1_doc/temp_storage/skia"
local SKIA_PARENT = path.directory(SKIA_ROOT)
-- debug/release 用不同输出目录，保证 SK_DEBUG/NDEBUG 与主程序一致
local SKIA_MODE   = IS_DEBUG and "Debug" or "Release"
local SKIA_OUT    = SKIA_ROOT .. "/out/Static" .. SKIA_MODE

local SKIA_GN_ARGS = table.concat({
    "is_debug=" .. tostring(IS_DEBUG),
    "is_component_build=false",
    "skia_use_gl=true",
    "skia_use_vulkan=true",
    "skia_enable_ganesh=true",
    "skia_enable_graphite=true",
}, " ")

-- compile toolchain
set_toolchains("gcc")
set_languages("c99", "c++20")
-- disable rtti
add_cxxflags("-fno-rtti", {tools = "gcc"})
-- for backtrace
add_cxxflags("-rdynamic",  {tools = "gcc"})

add_defines("INIT_WHITEBACKGROUND")
add_defines("PRINT_BACKTRACE")

if IS_DEBUG then
    set_symbols("debug")
    set_optimize("none")
    set_strip("none")
    add_cxxflags("-g3", {tools = "gcc"})
end

-- 定义目标类型为可执行程序
target("main")
    set_kind("binary")

    -- 添加源文件
    add_files("main.cpp")
    add_files("examples/Paint_setStrokeCap_b/Paint_setStrokeCap_b.cpp")
    add_files("GpuBackend.cpp")
    add_files("GpuBackendGL.cpp")
    add_files("GpuBackendVulkan.cpp")
    add_files("GpuBackendGraphiteVulkan.cpp")
    add_files("GaneshBackendBase.cpp")
    add_files("VulkanPlatform.cpp")

    -- 配置头文件搜索路径（使用绝对路径更可靠）
    add_includedirs(SKIA_PARENT, SKIA_ROOT)
    add_includedirs("../common/")

    -- 静态链接 Skia：libskia.a 由 before_build 中的 GN/Ninja 产出
    add_linkdirs(SKIA_OUT)
    add_links("skia", "glfw", "GL", "glad", "vulkan")
    -- freetype 由 vcpkg 提供静态库，需一并链接它的 png/zlib/brotli/bz2 依赖
    add_syslinks("freetype", "png16", "brotlidec", "brotlicommon", "bz2", "z",
                 "dl", "pthread", "m")

    -- 构建前保证 Skia 静态库是最新的
    -- 注意：GN/Ninja 必须在钩子函数体内调用。xmake.lua 顶层闭包捕获的是配置期的
    -- os 表，其中没有 execv 等进程接口，放在外面调用会报 nil。
    before_build(function (target)
        local function run(program, argv)
            local ok, errors = os.execv(program, argv)
            if ok ~= 0 then
                raise(string.format("%s failed (%s): %s", program, tostring(ok), tostring(errors)))
            end
        end

        -- gn gen：首次生成，或 GN 参数变化时重新生成
        local stamp = SKIA_OUT .. "/xmake_gn_args.txt"
        if not os.isfile(stamp) or io.readfile(stamp) ~= SKIA_GN_ARGS then
            run(SKIA_ROOT .. "/bin/gn",
                {"gen", SKIA_OUT, "--root=" .. SKIA_ROOT, "--args=" .. SKIA_GN_ARGS})
            io.writefile(stamp, SKIA_GN_ARGS)
        end
        -- ninja 增量编译，只构建 skia 目标
        run("ninja", {"-C", SKIA_OUT, "skia"})
    end)

    add_packages("spdlog")
    add_packages("cli11")

    -- 生成 compile_commands.json（需要先安装插件）
    add_rules("plugin.compile_commands.autoupdate")

    -- xmake run 的执行环境目录，默认是二进制文件的目录
    set_rundir("$(projectdir)/")
