# Native fullscreen hosts share one public API, with no desktop GLFW linkage.
set(NOCTURNE_GAME "${CMAKE_CURRENT_SOURCE_DIR}/examples/19_touch.c" CACHE FILEPATH
    "Game source implementing int main(void)")
set(NC_GLUE "${CMAKE_ANDROID_NDK}/sources/android/native_app_glue")

add_library(nocturne STATIC ${NC_SOURCES} platform/native.c third_party/miniaudio/miniaudio.c)
target_compile_definitions(nocturne PRIVATE NC_NATIVE)
if(NC_DEVICE)
    nc_enable_device()
else()
    target_compile_definitions(nocturne PRIVATE NC_GLES3)
endif()
target_include_directories(nocturne PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE src platform third_party/glfw/include third_party/stb third_party/miniaudio)
set_target_properties(nocturne PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(ANDROID)
    target_sources(nocturne PRIVATE platform/egl_host.c)
    target_link_libraries(nocturne PUBLIC android log EGL GLESv3 OpenSLES dl m)
    add_library(nocturne_game SHARED "${NOCTURNE_GAME}" platform/android/activity.c
        "${NC_GLUE}/android_native_app_glue.c")
    target_include_directories(nocturne_game PRIVATE "${NC_GLUE}")
    target_link_options(nocturne_game PRIVATE "-Wl,--no-undefined" "-Wl,-z,max-page-size=16384")
elseif(IOS)
    enable_language(OBJC)
    add_executable(nocturne_game MACOSX_BUNDLE "${NOCTURNE_GAME}" platform/ios/host.m)
    set_source_files_properties(platform/ios/host.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_target_properties(nocturne_game PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER com.fadeddream.nocturne
        MACOSX_BUNDLE_BUNDLE_VERSION 1
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${NOCTURNE_VERSION}"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_INFOPLIST_KEY_UILaunchScreen_Generation YES)
    target_link_libraries(nocturne PUBLIC "-framework UIKit" "-framework Foundation"
        "-framework QuartzCore" "-framework AVFoundation" "-framework AudioToolbox"
        "-framework CoreAudio" "-framework CoreFoundation")
    set(NOCTURNE_ANGLE_ROOT "" CACHE PATH "Optional iOS ANGLE prefix with include/ and lib/")
    if(NC_DEVICE)
        target_compile_definitions(nocturne_game PRIVATE NC_GPU)
    elseif(NOCTURNE_ANGLE_ROOT)
        enable_language(CXX)
        set_target_properties(nocturne_game PROPERTIES LINKER_LANGUAGE CXX)
        target_sources(nocturne PRIVATE platform/egl_host.c)
        target_include_directories(nocturne PUBLIC "${NOCTURNE_ANGLE_ROOT}/include")
        target_compile_definitions(nocturne PUBLIC NC_ANGLE_METAL)
        target_link_directories(nocturne PUBLIC "${NOCTURNE_ANGLE_ROOT}/lib")
        target_link_libraries(nocturne PUBLIC EGL GLESv2 "-framework Metal"
            "-framework IOSurface" "-framework CoreGraphics")
    else()
        target_link_libraries(nocturne PUBLIC "-framework OpenGLES")
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(KMS REQUIRED IMPORTED_TARGET libdrm gbm egl)
    find_package(Threads REQUIRED)
    target_sources(nocturne PRIVATE platform/egl_host.c platform/kms/display.c)
    target_compile_definitions(nocturne PUBLIC NC_PLATFORM_KMS PRIVATE __GBM__)
    target_link_libraries(nocturne PUBLIC PkgConfig::KMS Threads::Threads ${CMAKE_DL_LIBS} m)
    add_executable(nocturne_game "${NOCTURNE_GAME}")
endif()
if(ANDROID OR IOS)
    set_source_files_properties("${NOCTURNE_GAME}" PROPERTIES COMPILE_DEFINITIONS "main=nc_game_main")
endif()
target_link_libraries(nocturne_game PRIVATE nocturne)
target_include_directories(nocturne_game PRIVATE src platform third_party/glfw/include)
target_compile_definitions(nocturne_game PRIVATE NC_NATIVE)
if(NOT NC_DEVICE)
    target_compile_definitions(nocturne_game PRIVATE NC_GLES3)
endif()
