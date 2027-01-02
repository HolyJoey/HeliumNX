# Copyright (C) 2026 HolyJoey
# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.16)
project(HeliumNX VERSION 0.9.32 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(NVG ${CMAKE_SOURCE_DIR}/third_party/nanovg-deko3d)

# Shared code: everything outside platform/ and gfx/.
set(CORE_SOURCES
    source/main.cpp
    source/app.cpp
    source/app_pages.cpp
    source/app_input.cpp
    source/app_launch.cpp
    source/core/fs.cpp
    source/core/i18n.cpp
    source/core/game_launch.cpp
    source/core/log.cpp
    source/core/nro.cpp
    source/core/nacp.cpp
    source/core/catalog.cpp
    source/core/scanner.cpp
    source/core/config.cpp
    source/core/album_key.cpp
    source/core/art.cpp
    source/core/play_times.cpp
    source/core/space.cpp
    source/core/digest.cpp
    source/core/zip.cpp
    source/core/updates.cpp
    source/core/release.cpp
    source/core/app_store.cpp
    source/core/versions.cpp
    source/core/screenshots.cpp
    source/core/library.cpp
    source/core/clock.cpp
    source/core/looks.cpp
    source/core/music.cpp
    source/core/music_upload.cpp
    source/core/backup.cpp
    source/core/card_files.cpp
    source/core/file_share.cpp
    source/core/share_page.cpp
    source/core/zip_stream.cpp
    source/core/mtp.cpp
    source/core/pc_link.cpp
    source/core/steamgrid.cpp
    source/core/steamgrid_api.cpp
    source/core/steamgrid_key.cpp
    source/gfx/icon_cache.cpp
    source/gfx/pixels.cpp
    source/screens/apps_screen.cpp
    source/screens/details_screen.cpp
    source/screens/quick_panel.cpp
    source/screens/lock_screen.cpp
    source/screens/home_screen.cpp
    source/screens/arrange_screen.cpp
    source/screens/look_screen.cpp
    source/screens/screenshots_screen.cpp
    source/screens/settings_screen.cpp
    source/screens/console_pages.cpp
    source/core/sysmodules.cpp
    source/core/status_poller.cpp
    source/core/sounds.cpp
    source/core/watch.cpp
    source/core/net_test.cpp
    source/core/time_sync.cpp
    source/core/phone_link.cpp
    source/core/nsp.cpp
    source/core/ncz.cpp
    source/core/nsp_page.cpp
    source/core/installer.cpp
    source/core/play.cpp
    source/core/report.cpp
    source/screens/phone_screen.cpp
    source/screens/install_screen.cpp
    source/screens/transfer_screen.cpp
    source/screens/delete_screen.cpp
    source/screens/play_screen.cpp
    source/ui/phone_code.cpp
    source/core/wifi_scan.cpp
    source/screens/setup_screen.cpp
    source/screens/tour_screen.cpp
    source/ui/styles.cpp
    source/ui/widgets.cpp
    source/ui/icons.cpp
    source/ui/chrome.cpp
    source/ui/background.cpp
    source/ui/anim.cpp
    source/ui/banner.cpp
    third_party/yyjson/yyjson.c
    third_party/qrcodegen/qrcodegen.c
    third_party/monocypher/monocypher.c
    third_party/monocypher/monocypher-ed25519.c
    ${NVG}/source/nanovg.c
)

function(ltnx_common target)
    target_include_directories(${target} PRIVATE source ${NVG}/include ${NVG}/include/nanovg third_party/yyjson third_party/stb third_party/qrcodegen third_party/monocypher)
    target_include_directories(${target} SYSTEM PRIVATE third_party/minimp3)
    target_compile_definitions(${target} PRIVATE LTNX_VERSION="${PROJECT_VERSION}")
    target_compile_options(${target} PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -fno-exceptions -fno-rtti>)
    # NanoVG is third-party: build it quietly.
    set_source_files_properties(${NVG}/source/nanovg.c third_party/yyjson/yyjson.c third_party/qrcodegen/qrcodegen.c PROPERTIES COMPILE_OPTIONS "-w")
endfunction()

if(NINTENDO_SWITCH)
    # ---------------- Switch: HeliumNX.nro ----------------
    add_executable(HeliumNX
        ${CORE_SOURCES}
        source/platform/nx/platform_nx.cpp
        source/platform/nx/console_nx.cpp
        source/platform/nx/usb_nx.cpp
        source/platform/nx/held_button.cpp
        source/platform/nx/spare_memory.cpp
        source/platform/nx/sound_nx.cpp
        source/platform/nx/install_nx.cpp
        third_party/sphaira/program_nca.cpp
        source/core/http.cpp
        source/gfx/dk_gfx.cpp
        source/platform/nx/shared_screen.cpp
        ${NVG}/source/dk_renderer.cpp
        ${NVG}/source/framework/CMemPool.cpp
        ${NVG}/source/framework/CShader.cpp
        ${NVG}/source/framework/FileLoader.cpp
        ${NVG}/source/framework/CIntrusiveTree.cpp
        ${NVG}/source/framework/CExternalImage.cpp
    )
    ltnx_common(HeliumNX)
    find_path(GLM_INCLUDE_DIR glm/vec2.hpp REQUIRED)  # switch-glm, used by the NanoVG renderer
    target_include_directories(HeliumNX PRIVATE ${NVG}/include/nanovg/framework ${GLM_INCLUDE_DIR} third_party/sphaira)
    set_source_files_properties(third_party/sphaira/program_nca.cpp PROPERTIES COMPILE_OPTIONS "-Wno-unused-parameter")
    set_source_files_properties(
        ${NVG}/source/dk_renderer.cpp
        ${NVG}/source/framework/CMemPool.cpp
        ${NVG}/source/framework/CShader.cpp
        ${NVG}/source/framework/FileLoader.cpp
        ${NVG}/source/framework/CIntrusiveTree.cpp
        ${NVG}/source/framework/CExternalImage.cpp
        PROPERTIES COMPILE_OPTIONS "-w")
    # Small, but fast where it counts: pictures, drawing and unpacking.
    target_compile_options(HeliumNX PRIVATE -ffunction-sections -fdata-sections -Os)
    set_property(SOURCE source/gfx/pixels.cpp source/gfx/icon_cache.cpp source/core/installer.cpp source/core/nsp.cpp source/core/ncz.cpp third_party/sphaira/program_nca.cpp
        third_party/yyjson/yyjson.c ${NVG}/source/nanovg.c ${NVG}/source/dk_renderer.cpp APPEND PROPERTY COMPILE_OPTIONS -O2)
    target_link_options(HeliumNX PRIVATE -Wl,--gc-sections -Wl,--wrap=nvMapCreate -Wl,--wrap=malloc -Wl,--wrap=free -Wl,--wrap=realloc -Wl,--wrap=viCreateLayer -Wl,--wrap=__nx_win_init)
    # zlib: game names are deflate-compressed in the NACP since HOS 21.0.0.
    find_package(ZLIB REQUIRED)
    # libcurl: pictures and updates. Its TLS is the console's own, by way of libnx.
    target_link_libraries(HeliumNX PRIVATE curl deko3d zstd ZLIB::ZLIB)
    find_package(Threads REQUIRED)
    target_link_libraries(HeliumNX PRIVATE Threads::Threads)

    # romfs: fonts from the repo plus the compiled NanoVG shaders.
    set(ROMFS_DIR ${CMAKE_CURRENT_BINARY_DIR}/romfs)
    file(REMOVE_RECURSE ${ROMFS_DIR})  # files that are gone from the repo would stay in the app
    file(GLOB ROMFS_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/romfs/*/*)
    set(ROMFS_COPIES)
    foreach(f ${ROMFS_FILES})
        file(RELATIVE_PATH rel ${CMAKE_SOURCE_DIR}/romfs ${f})
        add_custom_command(OUTPUT ${ROMFS_DIR}/${rel}
            COMMAND ${CMAKE_COMMAND} -E copy ${f} ${ROMFS_DIR}/${rel}
            DEPENDS ${f})
        list(APPEND ROMFS_COPIES ${ROMFS_DIR}/${rel})
    endforeach()
    nx_add_shader_program(fill_vsh ${NVG}/shaders/fill_vsh.glsl vert OUTPUT ${ROMFS_DIR}/shaders/fill_vsh.dksh)
    nx_add_shader_program(fill_fsh ${NVG}/shaders/fill_fsh.glsl frag OUTPUT ${ROMFS_DIR}/shaders/fill_fsh.dksh)
    nx_add_shader_program(fill_aa_fsh ${NVG}/shaders/fill_aa_fsh.glsl frag OUTPUT ${ROMFS_DIR}/shaders/fill_aa_fsh.dksh)
    file(MAKE_DIRECTORY ${ROMFS_DIR}/shaders)
    add_custom_target(romfs_files DEPENDS ${ROMFS_COPIES})
    dkp_add_asset_target(romfs ${ROMFS_DIR})
    add_dependencies(romfs romfs_files fill_vsh fill_fsh fill_aa_fsh)
    # The .nro is only repackaged when the program is linked again, so a changed
    # bundled file or icon has to cause a link.
    add_dependencies(HeliumNX romfs_files)
    set_property(TARGET HeliumNX APPEND PROPERTY LINK_DEPENDS ${ROMFS_COPIES} ${CMAKE_SOURCE_DIR}/assets/icon.jpg)

    nx_generate_nacp(HeliumNX.nacp NAME "HeliumNX" AUTHOR "HolyJoey" VERSION "${PROJECT_VERSION}")
    nx_create_nro(HeliumNX
        NACP HeliumNX.nacp
        ICON ${CMAKE_SOURCE_DIR}/assets/icon.jpg
        ROMFS romfs)
else()
    # ---------------- PC: heliumnx-pc and tests ----------------
    find_package(OpenGL REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GLFW REQUIRED IMPORTED_TARGET glfw3)

    add_executable(heliumnx-pc
        ${CORE_SOURCES}
        source/platform/pc/platform_pc.cpp
        source/platform/pc/console_pc.cpp
        source/gfx/gl_gfx.cpp
    )
    ltnx_common(heliumnx-pc)
    # Without the libcurl headers the PC build is offline: no SteamGridDB pictures.
    find_package(CURL QUIET)
    if(CURL_FOUND)
        target_sources(heliumnx-pc PRIVATE source/core/http.cpp)
        target_link_libraries(heliumnx-pc PRIVATE CURL::libcurl)
    else()
        target_sources(heliumnx-pc PRIVATE tests/stubs/http_offline.cpp)
    endif()
    target_compile_definitions(heliumnx-pc PRIVATE
        LTNX_PC_ROMFS="${CMAKE_SOURCE_DIR}/romfs"
        LTNX_PC_SD="${CMAKE_BINARY_DIR}/sdcard")
    find_package(ZLIB REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(heliumnx-pc PRIVATE PkgConfig::GLFW OpenGL::GL ZLIB::ZLIB zstd Threads::Threads m)

    enable_testing()
    add_executable(test_fs_guard tests/test_fs_guard.cpp source/core/fs.cpp source/core/i18n.cpp source/core/game_launch.cpp source/core/log.cpp)
    target_include_directories(test_fs_guard PRIVATE source)
    target_compile_definitions(test_fs_guard PRIVATE HBL_NPDM="${CMAKE_SOURCE_DIR}/third_party/sphaira/hbl_exefs/main.npdm")
    add_test(NAME fs_guard COMMAND test_fs_guard)
    add_executable(test_full_card tests/test_full_card.cpp source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp)
    target_include_directories(test_full_card PRIVATE source)
    add_test(NAME full_card COMMAND bash ${CMAKE_SOURCE_DIR}/tests/full_card.sh $<TARGET_FILE:test_full_card>)
    set_tests_properties(full_card PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_home_loader tests/test_home_loader.cpp source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp)
    target_include_directories(test_home_loader PRIVATE source)
    add_test(NAME home_loader COMMAND test_home_loader)
    add_executable(test_nro tests/test_nro.cpp source/core/nro.cpp source/core/catalog.cpp source/core/nacp.cpp)
    target_include_directories(test_nro PRIVATE source)
    target_link_libraries(test_nro PRIVATE ZLIB::ZLIB)
    add_test(NAME nro COMMAND test_nro)

    add_executable(test_config tests/test_config.cpp source/core/config.cpp source/core/sounds.cpp source/core/catalog.cpp
        source/core/sysmodules.cpp
        source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp third_party/yyjson/yyjson.c)
    target_include_directories(test_config PRIVATE source third_party/yyjson)
    target_compile_definitions(test_config PRIVATE LTNX_ROMFS="${CMAKE_SOURCE_DIR}/romfs")
    add_test(NAME config COMMAND test_config)

    add_executable(test_extras tests/test_extras.cpp tests/stubs/http_offline.cpp source/core/phone_link.cpp source/core/nsp.cpp source/core/ncz.cpp source/core/nsp_page.cpp source/core/installer.cpp source/core/play.cpp source/core/report.cpp source/core/backup.cpp source/core/clock.cpp
        source/core/looks.cpp source/core/steamgrid.cpp source/core/steamgrid_api.cpp source/core/steamgrid_key.cpp source/core/config.cpp source/core/music.cpp source/core/music_upload.cpp source/core/sounds.cpp source/core/catalog.cpp source/core/art.cpp source/core/play_times.cpp source/core/space.cpp
        source/core/digest.cpp source/core/zip.cpp source/core/updates.cpp source/core/nro.cpp source/core/release.cpp source/core/app_store.cpp source/core/versions.cpp third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c source/core/screenshots.cpp
        source/gfx/pixels.cpp ${NVG}/source/nanovg.c source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp third_party/yyjson/yyjson.c source/core/file_share.cpp source/core/share_page.cpp source/core/zip_stream.cpp source/core/card_files.cpp)
    target_include_directories(test_extras SYSTEM PRIVATE third_party/minimp3)
    target_include_directories(test_extras PRIVATE source third_party/yyjson third_party/monocypher third_party/stb ${NVG}/include ${NVG}/include/nanovg)
    target_link_libraries(test_extras PRIVATE Threads::Threads ZLIB::ZLIB zstd)
    add_test(NAME extras COMMAND test_extras)

    add_executable(test_icon_cache tests/test_icon_cache.cpp source/gfx/icon_cache.cpp source/gfx/pixels.cpp ${NVG}/source/nanovg.c source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp)
    target_include_directories(test_icon_cache PRIVATE source third_party/stb ${NVG}/include ${NVG}/include/nanovg)
    target_link_libraries(test_icon_cache PRIVATE Threads::Threads)
    add_test(NAME icon_cache COMMAND test_icon_cache)

    add_executable(test_console tests/test_console.cpp source/core/album_key.cpp tests/stubs/http_offline.cpp source/screens/console_pages.cpp source/core/watch.cpp source/core/net_test.cpp source/core/time_sync.cpp source/core/wifi_scan.cpp
        source/core/config.cpp source/core/clock.cpp source/core/sounds.cpp source/core/catalog.cpp source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp third_party/yyjson/yyjson.c)
    target_include_directories(test_console PRIVATE source third_party/yyjson)
    target_link_libraries(test_console PRIVATE Threads::Threads)
    add_test(NAME console COMMAND test_console)

    add_executable(test_mtp tests/test_mtp.cpp source/core/mtp.cpp source/core/pc_link.cpp source/core/installer.cpp source/core/nsp.cpp source/core/ncz.cpp source/core/digest.cpp source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp source/core/card_files.cpp)
    target_include_directories(test_mtp PRIVATE source)
    target_link_libraries(test_mtp PRIVATE Threads::Threads zstd)
    add_test(NAME mtp COMMAND test_mtp)

    add_executable(test_install tests/test_install.cpp tests/stubs/http_offline.cpp source/core/installer.cpp source/core/nsp.cpp source/core/ncz.cpp source/core/nsp_page.cpp
        source/core/digest.cpp source/core/mtp.cpp source/core/pc_link.cpp source/core/phone_link.cpp source/core/steamgrid.cpp source/core/steamgrid_api.cpp source/core/steamgrid_key.cpp source/core/config.cpp source/core/music.cpp source/core/music_upload.cpp source/core/sounds.cpp source/core/catalog.cpp
        source/core/art.cpp source/core/looks.cpp source/gfx/pixels.cpp ${NVG}/source/nanovg.c source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp third_party/yyjson/yyjson.c source/core/file_share.cpp source/core/share_page.cpp source/core/zip_stream.cpp source/core/card_files.cpp)
    target_include_directories(test_install SYSTEM PRIVATE third_party/minimp3)
    target_include_directories(test_install PRIVATE source third_party/yyjson third_party/stb ${NVG}/include ${NVG}/include/nanovg)
    target_link_libraries(test_install PRIVATE Threads::Threads zstd)
    add_test(NAME install COMMAND test_install)

    add_executable(test_music tests/test_music.cpp source/core/music.cpp source/core/music_upload.cpp source/core/phone_link.cpp source/core/nsp_page.cpp source/core/installer.cpp source/core/nsp.cpp source/core/ncz.cpp source/core/digest.cpp
        source/core/steamgrid_key.cpp source/core/config.cpp source/core/sounds.cpp source/core/catalog.cpp source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp tests/stubs/http_offline.cpp source/gfx/pixels.cpp ${NVG}/source/nanovg.c third_party/yyjson/yyjson.c source/core/file_share.cpp source/core/share_page.cpp source/core/zip_stream.cpp source/core/card_files.cpp)
    target_include_directories(test_music SYSTEM PRIVATE third_party/minimp3)
    target_include_directories(test_music PRIVATE source third_party/yyjson third_party/stb ${NVG}/include ${NVG}/include/nanovg)
    target_compile_definitions(test_music PRIVATE LTNX_ROMFS="${CMAKE_SOURCE_DIR}/romfs")
    target_link_libraries(test_music PRIVATE Threads::Threads zstd)
    add_test(NAME music COMMAND test_music)

    add_executable(test_share tests/test_share.cpp source/core/file_share.cpp source/core/share_page.cpp source/core/zip_stream.cpp source/core/card_files.cpp source/core/phone_link.cpp source/core/music.cpp source/core/music_upload.cpp source/core/nsp_page.cpp source/core/installer.cpp source/core/nsp.cpp source/core/ncz.cpp source/core/digest.cpp
        source/core/steamgrid_key.cpp source/core/config.cpp source/core/sounds.cpp source/core/catalog.cpp source/core/fs.cpp source/core/i18n.cpp source/core/log.cpp tests/stubs/http_offline.cpp source/gfx/pixels.cpp ${NVG}/source/nanovg.c third_party/yyjson/yyjson.c)
    target_include_directories(test_share SYSTEM PRIVATE third_party/minimp3)
    target_include_directories(test_share PRIVATE source third_party/yyjson third_party/stb ${NVG}/include ${NVG}/include/nanovg)
    target_link_libraries(test_share PRIVATE Threads::Threads zstd)
    add_test(NAME share COMMAND test_share)

    add_executable(test_tree tests/test_tree.cpp third_party/nanovg-deko3d/source/framework/CIntrusiveTree.cpp)
    target_include_directories(test_tree PRIVATE tests/stubs third_party/nanovg-deko3d/include
        third_party/nanovg-deko3d/include/nanovg/framework)
    add_test(NAME tree COMMAND test_tree)

    add_executable(test_i18n tests/test_i18n.cpp source/core/i18n.cpp source/core/clock.cpp source/core/config.cpp source/core/sounds.cpp source/core/catalog.cpp source/core/fs.cpp source/core/log.cpp third_party/yyjson/yyjson.c)
    target_include_directories(test_i18n PRIVATE source third_party/yyjson)
    target_compile_definitions(test_i18n PRIVATE LTNX_ROMFS="${CMAKE_SOURCE_DIR}/romfs")
    target_link_libraries(test_i18n PRIVATE Threads::Threads)
    add_test(NAME i18n COMMAND test_i18n)

    # Dev tool: ltnx-scan <sd root> prints what the scanner finds on a real card.
    add_executable(ltnx-scan tools/ltnx_scan.cpp source/core/nro.cpp source/core/catalog.cpp
        source/core/scanner.cpp source/core/log.cpp source/core/fs.cpp source/core/i18n.cpp)
    target_include_directories(ltnx-scan PRIVATE source)
endif()
