workspace "DualSenseAudioRouter"
    configurations { "Debug", "Release" }
    startproject "DualSenseAudioRouter"
    location "build/premake"
    flags { "MultiProcessorCompile" }

project "DualSenseAudioRouter"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    targetdir "bin/%{cfg.system}/%{cfg.buildcfg}"
    objdir "build/obj/%{cfg.system}/%{cfg.buildcfg}"
    debugdir "."
    includedirs { "src/common" }

    files {
        "src/common/**.h",
        "src/common/**.cpp"
    }

    filter "system:windows"
        architecture "x86_64"
        systemversion "latest"
        files { "src/platform/windows/**.cpp" }
        defines { "NOMINMAX", "WIN32_LEAN_AND_MEAN" }
        links { "ole32", "xaudio2", "setupapi", "hid" }

    filter "system:macosx"
        systemversion "13.0"
        files { "src/platform/macos/**.cpp" }
        links {
            "CoreAudio.framework",
            "AudioToolbox.framework",
            "AudioUnit.framework",
            "CoreFoundation.framework",
            "IOKit.framework"
        }

    filter "configurations:Debug"
        defines { "DEBUG" }
        symbols "On"

    filter "configurations:Release"
        defines { "NDEBUG" }
        optimize "Speed"

    filter "action:vs*"
        warnings "Extra"

    filter {}
