cmake_minimum_required(VERSION 3.20)
project(TailRemoteLinux LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

# Reuse shared pure-C11 TailRTC with system OpenSSL 3
set(TAILRTC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TAILRTC_CRYPTO_BACKEND "openssl" CACHE STRING "" FORCE)
set(TAILRTC_DTLS_SERVER_ONLY ON CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../tailrtc" "${CMAKE_CURRENT_BINARY_DIR}/tailrtc")

find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
pkg_check_modules(PIPEWIRE QUIET IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11 xext xfixes xrandr xtst xscrnsaver)

set(TR_WL_GENERATED_HDRS "")
set(TR_WL_GENERATED_SRCS "")

function(tr_add_wayland_protocol XML_PATH NAME)
  set(_hdr "${CMAKE_CURRENT_BINARY_DIR}/${NAME}-client-protocol.h")
  set(_src "${CMAKE_CURRENT_BINARY_DIR}/${NAME}-protocol.c")
  add_custom_command(
    OUTPUT "${_hdr}"
    COMMAND ${WAYLAND_SCANNER} client-header "${XML_PATH}" "${_hdr}"
    DEPENDS "${XML_PATH}"
    COMMENT "Generating ${NAME}-client-protocol.h"
  )
  add_custom_command(
    OUTPUT "${_src}"
    COMMAND ${WAYLAND_SCANNER} private-code "${XML_PATH}" "${_src}"
    DEPENDS "${XML_PATH}"
    COMMENT "Generating ${NAME}-protocol.c"
  )
  list(APPEND TR_WL_GENERATED_HDRS "${_hdr}")
  list(APPEND TR_WL_GENERATED_SRCS "${_src}")
  set(TR_WL_GENERATED_HDRS "${TR_WL_GENERATED_HDRS}" PARENT_SCOPE)
  set(TR_WL_GENERATED_SRCS "${TR_WL_GENERATED_SRCS}" PARENT_SCOPE)
endfunction()

tr_add_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-screencopy-unstable-v1.xml" "wlr-screencopy-unstable-v1")
tr_add_wayland_protocol("${WAYLAND_PROTOCOLS_DIR}/unstable/linux-dmabuf/linux-dmabuf-unstable-v1.xml" "linux-dmabuf-unstable-v1")
tr_add_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-virtual-pointer-unstable-v1.xml" "wlr-virtual-pointer-unstable-v1")
tr_add_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml" "wlr-layer-shell-unstable-v1")
tr_add_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/virtual-keyboard-unstable-v1.xml" "virtual-keyboard-unstable-v1")
tr_add_wayland_protocol("${WAYLAND_PROTOCOLS_DIR}/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml" "idle-inhibit-unstable-v1")
tr_add_wayland_protocol("${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml" "xdg-shell")

set(TR_SHARED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../shared")

add_library(tailopus STATIC
  "${TR_SHARED_DIR}/TailOpus.c"
)
target_include_directories(tailopus PUBLIC
  "${TR_SHARED_DIR}"
)
target_compile_options(tailopus PRIVATE
  $<$<CONFIG:Release>:-Os>
  $<$<NOT:$<CONFIG:Release>>:-O2>
  -ffunction-sections -fdata-sections
  $<$<CONFIG:Release>:-fvisibility=hidden -fno-exceptions -fno-unwind-tables -fno-asynchronous-unwind-tables -fomit-frame-pointer -fno-ident -fmerge-all-constants>
  $<$<AND:$<CONFIG:Release>,$<C_COMPILER_ID:GNU>>:-flto=auto>
)

add_library(tailhttp STATIC
  src/tailhttp/tailhttp.c
  src/tailhttp/tailhttp_request.c
  src/tailhttp/tailhttp_response.c
)
target_include_directories(tailhttp
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src"
  PRIVATE "${TR_SHARED_DIR}"
)
target_compile_definitions(tailhttp PRIVATE _GNU_SOURCE)
target_compile_options(tailhttp PRIVATE
  -Wall -Wextra -Werror
  $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  $<$<CONFIG:Release>:-Os -ffunction-sections -fdata-sections -fvisibility=hidden -fno-exceptions -fno-unwind-tables -fno-asynchronous-unwind-tables -fomit-frame-pointer -fno-ident -fmerge-all-constants>
  $<$<AND:$<CONFIG:Release>,$<C_COMPILER_ID:GNU>>:-flto=auto>
)
target_link_options(tailhttp INTERFACE
  $<$<AND:$<CONFIG:Release>,$<C_COMPILER_ID:GNU>>:-flto=auto>
)
target_link_libraries(tailhttp PRIVATE pthread)

set(TR_WOL_SOURCES
  src/wol/tr_wol.c
  src/wol/tr_wol_cache.c
  src/wol/tr_wol_relay.c
)

set(TR_LINUX_SOURCES
  src/tr_json.c
  src/tr_proc.c
  src/tr_settings.c
  src/tr_tailscale.c
  src/transfer/tr_transfer.c
  src/transfer/tr_transfer_clipboard.c
  ${TR_WOL_SOURCES}
  src/host/tr_host.c
  src/host/tr_host_http.c
  src/host/tr_tailscale_proxy_peer.c
  src/host/tr_x11_clipboard_watch.c
  src/host/tr_host_status.c
  src/host/tr_host_media.c
  src/host/tr_host_offer.c
  src/host/tr_host_sessions.c
  src/host/tr_host_transfer.c
  src/capture/tr_capture_hypr.c
  src/capture/tr_capture_displays.c
  src/capture/tr_capture_wayland.c
  src/capture/tr_capture_x11.c
  src/capture/tr_capture_x11_virtual.c
  src/encoder/tr_encoder_nvenc.c
  src/encoder/tr_encoder_nvenc_probe.c
  src/encoder/tr_encoder_vaapi.c
  src/encoder/tr_vaapi_device.c
  src/encoder/tr_vaapi_upload.c
  src/encoder/tr_vaapi_bitstream.c
  src/encoder/tr_vaapi_buffers.c
  src/encoder/tr_encoder.c
  src/encoder/tr_encoder_software.c
  src/tr_input_wayland.c
  src/tr_input_x11.c
  src/tr_input_keyboard.c
  src/tr_clipboard_wayland.c
  src/tr_wayland_dnd.c
  src/tr_wayland_dnd_x11.c
  src/tr_wayland_dnd_protocol.c
  src/tr_drop_target_hypr.c
  src/tr_drop_target_x11.c
  src/tr_drop_target_geometry.c
  src/tr_audio_pipewire.c
  src/tr_omarchy.c
  src/panel/tr_panel_state.c
  src/panel/tr_panel_peers.c
  src/panel/tr_panel_runtime.c
  src/panel/tr_panel_layout.c
  src/panel/tr_panel_draw.c
  src/panel/tr_panel_render.c
  src/panel/tr_panel_actions.c
  src/panel/tr_panel_peer_actions.c
  src/panel/tr_panel_events.c
  src/panel/tr_panel_wayland.c
  "${TR_SHARED_DIR}/MiniQr.c"
  src/main.c
  ${TR_WL_GENERATED_SRCS}
  ${TR_WL_GENERATED_HDRS}
)

add_executable(tailremote ${TR_LINUX_SOURCES})
target_include_directories(tailremote PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${TR_SHARED_DIR}"
  "${CMAKE_CURRENT_BINARY_DIR}"
)
if(NOT DEFINED TAILREMOTE_VERSION)
  set(TAILREMOTE_VERSION "2.1.0-x11.5")
endif()
target_compile_definitions(tailremote PRIVATE
  TAILREMOTE_VERSION="${TAILREMOTE_VERSION}"
  TAILREMOTE_HAS_VAAPI=1
  _GNU_SOURCE
)
target_compile_options(tailremote PRIVATE
  -Wall -Wextra -Werror
  $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  $<$<CONFIG:Release>:-Os -ffunction-sections -fdata-sections -fvisibility=hidden -fno-exceptions -fno-unwind-tables -fno-asynchronous-unwind-tables -fomit-frame-pointer -fno-ident -fmerge-all-constants>
  $<$<AND:$<CONFIG:Release>,$<C_COMPILER_ID:GNU>>:-flto=auto>
)
set_source_files_properties(${TR_WL_GENERATED_SRCS} PROPERTIES COMPILE_OPTIONS "-Wno-unused-parameter")

target_link_options(tailremote PRIVATE
  $<$<CONFIG:Release>:-Wl,--gc-sections -Wl,--as-needed -Wl,--build-id=none>
  $<$<AND:$<CONFIG:Release>,$<C_COMPILER_ID:GNU>>:-flto=auto>
)
pkg_check_modules(X264 REQUIRED IMPORTED_TARGET x264)
target_link_libraries(tailremote PRIVATE PkgConfig::X264)
target_link_libraries(tailremote PRIVATE
  tailrtc
  tailopus
  tailhttp
  PkgConfig::WAYLAND_CLIENT
  PkgConfig::X11
  dl
  pthread
  m
)
if(PIPEWIRE_FOUND)
  target_compile_definitions(tailremote PRIVATE TAILREMOTE_HAS_PIPEWIRE=1)
  target_link_libraries(tailremote PRIVATE PkgConfig::PIPEWIRE)
endif()

include(CTest)
if(BUILD_TESTING)
  # Isolated X11 tests never inject input into the user's desktop.
  find_program(XVFB_RUN xvfb-run)
  find_program(XCLIP xclip)
  add_executable(test_input_x11
    tests/test_input_x11.c
    src/tr_input_x11.c
    src/capture/tr_capture_x11_virtual.c
    src/tr_clipboard_wayland.c
    src/tr_proc.c
  )
  target_include_directories(test_input_x11 PRIVATE include src)
  target_compile_definitions(test_input_x11 PRIVATE _GNU_SOURCE)
  target_compile_options(test_input_x11 PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_link_libraries(test_input_x11 PRIVATE PkgConfig::X11 pthread m)
  if(XVFB_RUN AND XCLIP)
    add_test(NAME test_input_x11 COMMAND ${XVFB_RUN} -a -s "-screen 0 640x480x24"
      ${CMAKE_COMMAND} -E env TAILREMOTE_TEST_X11=1 TAILREMOTE_BACKEND=x11
      $<TARGET_FILE:test_input_x11>)
    set_tests_properties(test_input_x11 PROPERTIES TIMEOUT 20)
  endif()

  add_executable(test_capture_x11
    tests/test_capture_x11.c
    src/capture/tr_capture_hypr.c
    src/capture/tr_capture_displays.c
    src/capture/tr_capture_wayland.c
    src/capture/tr_capture_x11.c
    src/capture/tr_capture_x11_virtual.c
    src/tr_json.c
    src/tr_proc.c
    ${TR_WL_GENERATED_SRCS}
    ${TR_WL_GENERATED_HDRS}
  )
  target_include_directories(test_capture_x11 PRIVATE include src "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_definitions(test_capture_x11 PRIVATE _GNU_SOURCE)
  target_compile_options(test_capture_x11 PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_link_libraries(test_capture_x11 PRIVATE PkgConfig::X11 PkgConfig::WAYLAND_CLIENT pthread dl m)
  if(XVFB_RUN)
    foreach(VISUAL 24 16)
      add_test(NAME test_capture_x11_${VISUAL} COMMAND ${XVFB_RUN} -a
        -s "-screen 0 640x480x${VISUAL}" $<TARGET_FILE:test_capture_x11> --fixture)
      set_tests_properties(test_capture_x11_${VISUAL} PROPERTIES TIMEOUT 20)
    endforeach()
    add_test(NAME test_capture_x11_fallback COMMAND ${XVFB_RUN} -a
      -s "-screen 0 640x480x24 -extension MIT-SHM" $<TARGET_FILE:test_capture_x11> --fixture)
    set_tests_properties(test_capture_x11_fallback PROPERTIES TIMEOUT 20)
  endif()

  add_executable(test_idle_inhibit_x11
    tests/test_idle_inhibit_x11.c
    src/tr_input_x11.c
    src/capture/tr_capture_x11_virtual.c
    src/tr_input_wayland.c
    src/tr_input_keyboard.c
    ${TR_WL_GENERATED_SRCS}
    ${TR_WL_GENERATED_HDRS}
  )
  target_include_directories(test_idle_inhibit_x11 PRIVATE include src "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_definitions(test_idle_inhibit_x11 PRIVATE _GNU_SOURCE)
  target_compile_options(test_idle_inhibit_x11 PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_link_libraries(test_idle_inhibit_x11 PRIVATE PkgConfig::X11 PkgConfig::WAYLAND_CLIENT pthread m)
  if(XVFB_RUN)
    add_test(NAME test_idle_inhibit_x11 COMMAND ${XVFB_RUN} -a
      -s "-screen 0 640x480x24" $<TARGET_FILE:test_idle_inhibit_x11> --fixture)
    add_test(NAME test_idle_inhibit_x11_no_extension COMMAND ${XVFB_RUN} -a
      -s "-screen 0 640x480x24 -extension MIT-SCREEN-SAVER"
      $<TARGET_FILE:test_idle_inhibit_x11> --fixture --no-screensaver)
    set_tests_properties(test_idle_inhibit_x11 test_idle_inhibit_x11_no_extension PROPERTIES TIMEOUT 30)
  endif()

  foreach(X11_DROP_TEST test_drop_target_x11 test_dnd_x11)
    add_executable(${X11_DROP_TEST}
      tests/${X11_DROP_TEST}.c
      src/tr_drop_target_x11.c src/tr_drop_target_hypr.c src/tr_drop_target_geometry.c
      src/tr_wayland_dnd.c src/tr_wayland_dnd_x11.c src/tr_wayland_dnd_protocol.c
      src/capture/tr_capture_displays.c src/capture/tr_capture_hypr.c
      src/capture/tr_capture_wayland.c src/capture/tr_capture_x11.c
      src/capture/tr_capture_x11_virtual.c
      src/tr_proc.c src/tr_json.c
      ${TR_WL_GENERATED_SRCS} ${TR_WL_GENERATED_HDRS})
    target_include_directories(${X11_DROP_TEST} PRIVATE include src "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(${X11_DROP_TEST} PRIVATE _GNU_SOURCE)
    target_compile_options(${X11_DROP_TEST} PRIVATE -Wall -Wextra -Werror -UNDEBUG
      $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
    target_link_libraries(${X11_DROP_TEST} PRIVATE PkgConfig::X11 PkgConfig::WAYLAND_CLIENT pthread dl m)
    if(XVFB_RUN)
      add_test(NAME ${X11_DROP_TEST} COMMAND ${XVFB_RUN} -a -s "-screen 0 640x480x24"
        ${CMAKE_COMMAND} -E env TAILREMOTE_TEST_X11=1 TAILREMOTE_BACKEND=x11
        $<TARGET_FILE:${X11_DROP_TEST}>)
      set_tests_properties(${X11_DROP_TEST} PROPERTIES TIMEOUT 30)
    endif()
  endforeach()

  add_executable(test_virtual_x11
    tests/test_virtual_x11.c src/tr_input_x11.c src/tr_clipboard_wayland.c
    src/capture/tr_capture_displays.c src/capture/tr_capture_hypr.c
    src/capture/tr_capture_wayland.c src/capture/tr_capture_x11.c
    src/capture/tr_capture_x11_virtual.c src/tr_proc.c src/tr_json.c
    ${TR_WL_GENERATED_SRCS} ${TR_WL_GENERATED_HDRS})
  target_include_directories(test_virtual_x11 PRIVATE include src "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_definitions(test_virtual_x11 PRIVATE _GNU_SOURCE)
  target_compile_options(test_virtual_x11 PRIVATE -Wall -Wextra -Werror -UNDEBUG
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
  target_link_libraries(test_virtual_x11 PRIVATE PkgConfig::X11 PkgConfig::WAYLAND_CLIENT pthread dl m)
  find_program(XFWM4_EXECUTABLE xfwm4)
  find_program(XTERM_EXECUTABLE xterm)
  find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
  if(XVFB_RUN AND XFWM4_EXECUTABLE AND XTERM_EXECUTABLE AND DBUS_RUN_SESSION_EXECUTABLE)
    add_test(NAME test_virtual_x11 COMMAND ${XVFB_RUN} -a -s "-screen 0 640x480x24"
      $<TARGET_FILE:test_virtual_x11> --fixture)
    set_tests_properties(test_virtual_x11 PROPERTIES TIMEOUT 45)
  endif()

  find_program(THUNAR_EXECUTABLE thunar)
  if(XVFB_RUN AND THUNAR_EXECUTABLE AND DBUS_RUN_SESSION_EXECUTABLE)
    add_test(NAME test_dnd_x11_thunar COMMAND ${XVFB_RUN} -a -s "-screen 0 800x600x24"
      ${CMAKE_COMMAND} -E env TAILREMOTE_TEST_X11=1 sh
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_dnd_x11_thunar.sh" $<TARGET_FILE:test_dnd_x11>)
    set_tests_properties(test_dnd_x11_thunar PROPERTIES TIMEOUT 30)
  endif()

  if(PIPEWIRE_FOUND)
    # Explicit live fixture only: needs a running PipeWire output and test tone.
    add_executable(test_audio_pipewire tests/test_audio_pipewire.c src/tr_audio_pipewire.c)
    target_include_directories(test_audio_pipewire PRIVATE include "${TR_SHARED_DIR}")
    target_compile_definitions(test_audio_pipewire PRIVATE _GNU_SOURCE TAILREMOTE_HAS_PIPEWIRE=1)
    target_compile_options(test_audio_pipewire PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(test_audio_pipewire PRIVATE tailopus PkgConfig::PIPEWIRE pthread dl m)
  endif()

  add_executable(test_sleep_inhibit tests/test_sleep_inhibit.c src/tr_omarchy.c src/tr_proc.c)
  target_include_directories(test_sleep_inhibit PRIVATE include src)
  target_compile_definitions(test_sleep_inhibit PRIVATE _GNU_SOURCE)
  target_compile_options(test_sleep_inhibit PRIVATE -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
  target_link_options(test_sleep_inhibit PRIVATE -Wl,--gc-sections)
  target_link_libraries(test_sleep_inhibit PRIVATE pthread m)
  add_test(NAME test_sleep_inhibit COMMAND test_sleep_inhibit)
  set_tests_properties(test_sleep_inhibit PROPERTIES TIMEOUT 15)

  add_executable(test_transfer_pacer tests/test_transfer_pacer.c)
  add_test(NAME test_transfer_pacer COMMAND test_transfer_pacer)

  add_executable(test_capture_fit tests/test_capture_fit.c)
  target_compile_definitions(test_capture_fit PRIVATE _GNU_SOURCE)
  target_compile_options(test_capture_fit PRIVATE -Wall -Wextra -Werror)
  add_test(NAME test_capture_fit COMMAND test_capture_fit)

  add_executable(test_input_keymap tests/test_input_keymap.c)
  target_include_directories(test_input_keymap PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  )
  target_compile_options(test_input_keymap PRIVATE -Wall -Wextra -Werror)
  add_test(NAME test_input_keymap COMMAND test_input_keymap)

  add_executable(test_proc
    tests/test_proc.c
    src/tr_proc.c
  )
  target_include_directories(test_proc PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  )
  target_compile_definitions(test_proc PRIVATE _GNU_SOURCE)
  target_compile_options(test_proc PRIVATE -Wall -Wextra -Werror)
  add_test(NAME test_proc COMMAND test_proc)

  add_executable(test_wol
    tests/test_wol.c
    ${TR_WOL_SOURCES}
    src/tr_settings.c
    src/tr_json.c
  )
  target_include_directories(test_wol PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_compile_definitions(test_wol PRIVATE _GNU_SOURCE)
  target_compile_options(test_wol PRIVATE
    -Wall -Wextra -Werror
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  )
  target_link_libraries(test_wol PRIVATE dl)
  add_test(NAME test_wol COMMAND test_wol)

  add_executable(tailhttp_test_host
    tests/tailhttp_test_host.c
    src/tr_json.c
  )
  target_include_directories(tailhttp_test_host PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_compile_definitions(tailhttp_test_host PRIVATE _GNU_SOURCE)
  target_compile_options(tailhttp_test_host PRIVATE
    -Wall -Wextra -Werror
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  )
  target_link_libraries(tailhttp_test_host PRIVATE
    tailhttp
    pthread
  )

  add_executable(test_tailhttp_guards
    tests/test_tailhttp_guards.c
    src/tr_json.c
  )
  target_include_directories(test_tailhttp_guards PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${TR_SHARED_DIR}"
  )
  target_compile_definitions(test_tailhttp_guards PRIVATE _GNU_SOURCE)
  target_compile_options(test_tailhttp_guards PRIVATE
    -Wall -Wextra -Werror
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  )
  target_link_libraries(test_tailhttp_guards PRIVATE
    tailhttp
    pthread
  )
  add_test(NAME test_tailhttp_guards COMMAND test_tailhttp_guards)

  add_executable(test_transfer_stage_download
    tests/test_transfer_stage_download.c
    src/transfer/tr_transfer.c
    src/transfer/tr_transfer_clipboard.c
    src/tailhttp/tailhttp_request.c
  )
  target_include_directories(test_transfer_stage_download PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_compile_definitions(test_transfer_stage_download PRIVATE _GNU_SOURCE)
  target_compile_options(test_transfer_stage_download PRIVATE
    -Wall -Wextra -Werror
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  )
  target_link_libraries(test_transfer_stage_download PRIVATE tailhttp pthread)
  add_test(NAME test_transfer_stage_download COMMAND test_transfer_stage_download)

  add_executable(test_x11_clipboard_watch
    tests/test_x11_clipboard_watch.c
    src/host/tr_x11_clipboard_watch.c
  )
  target_include_directories(test_x11_clipboard_watch PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_compile_definitions(test_x11_clipboard_watch PRIVATE _GNU_SOURCE)
  target_compile_options(test_x11_clipboard_watch PRIVATE -Wall -Wextra -Werror)
  target_link_libraries(test_x11_clipboard_watch PRIVATE PkgConfig::X11 pthread)
  if(XVFB_RUN)
    add_test(NAME test_x11_clipboard_watch COMMAND ${XVFB_RUN} -a
      -s "-screen 0 640x480x24" $<TARGET_FILE:test_x11_clipboard_watch>)
    set_tests_properties(test_x11_clipboard_watch PROPERTIES TIMEOUT 10)
  endif()

  add_executable(test_tailscale_proxy_peer
    tests/test_tailscale_proxy_peer.c
    src/host/tr_tailscale_proxy_peer.c
  )
  target_include_directories(test_tailscale_proxy_peer PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_compile_definitions(test_tailscale_proxy_peer PRIVATE _GNU_SOURCE)
  target_compile_options(test_tailscale_proxy_peer PRIVATE -Wall -Wextra -Werror)
  add_test(NAME test_tailscale_proxy_peer COMMAND test_tailscale_proxy_peer)

  add_executable(test_local_auth
    tests/test_local_auth.c
    src/tr_settings.c
    src/tr_json.c
    src/tailhttp/tailhttp_request.c
  )
  target_include_directories(test_local_auth PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_compile_definitions(test_local_auth PRIVATE _GNU_SOURCE)
  target_compile_options(test_local_auth PRIVATE
    -Wall -Wextra -Werror
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  )
  add_test(NAME test_local_auth COMMAND test_local_auth)

  add_executable(test_host_auth
    tests/test_host_auth.c
    src/host/tr_host_http.c
    src/tr_settings.c
    src/tr_json.c
  )
  target_include_directories(test_host_auth PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../tailrtc/include"
  )
  target_compile_definitions(test_host_auth PRIVATE _GNU_SOURCE)
  target_compile_options(test_host_auth PRIVATE
    -Wall -Wextra -Werror
    $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>
  )
  target_link_libraries(test_host_auth PRIVATE tailhttp pthread)
  add_test(NAME test_host_auth COMMAND test_host_auth)

  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(
      NAME test_tailhttp_contract
      COMMAND ${Python3_EXECUTABLE}
        "${CMAKE_CURRENT_SOURCE_DIR}/../tests/linux/test_tailhttp_contract.py"
        --host $<TARGET_FILE:tailhttp_test_host>
    )
  endif()
endif()
