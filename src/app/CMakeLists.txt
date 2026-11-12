# Fonts: Roboto (Apache 2.0) and Cousine (SIL Open Font License 1.1) ship with Dear ImGui
# (misc/fonts). They're compiled into the app as byte arrays, so it has no files to find at run
# time; their licenses are in licenses/ and go with packages (cmake/Package.cmake). (The output
# definitions come from the engine: outputs.describe.)
set(OI_FONT_DIR ${CMAKE_CURRENT_BINARY_DIR}/fonts)
oi_embed_file(${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf ${OI_FONT_DIR}/roboto_medium.h roboto_medium_ttf)
oi_embed_file(${imgui_SOURCE_DIR}/misc/fonts/Cousine-Regular.ttf ${OI_FONT_DIR}/cousine_regular.h cousine_regular_ttf)

# The app opens like any other app, without a terminal window: on macOS it's OpenIris2.app (with
# the OpenIris icon, and its own camera permission), on Windows a GUI program (no console).
# Messages and errors go to the log (spec 19.1). The command-line tools stay plain programs.
set(OI_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)
if(APPLE)
  set(OI_APP_ICON ${OI_RESOURCES}/OpenIris2.icns)
  set_source_files_properties(${OI_APP_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  add_executable(openiris2 MACOSX_BUNDLE main.cpp ui_kit.cpp ${OI_APP_ICON})
  set_target_properties(openiris2 PROPERTIES
    OUTPUT_NAME OpenIris2
    MACOSX_BUNDLE_INFO_PLIST ${OI_RESOURCES}/Info.plist.in
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
  target_link_libraries(openiris2 PRIVATE "-framework Cocoa" "-framework IOKit")
  # Sign the whole bundle (ad hoc): macOS ties the camera permission to a signed app.
  # Finder adds extended attributes to an app once it's opened, and codesign refuses to sign over
  # them: clear them from the bundle first (it's our own build output). Then date the bundle now:
  # a build replaces the program inside, which Finder doesn't show (the app looked days old).
  add_custom_command(TARGET openiris2 POST_BUILD
    COMMAND xattr -cr $<TARGET_BUNDLE_DIR:openiris2>
    COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:openiris2>
    COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_BUNDLE_DIR:openiris2>
    COMMENT "Signing OpenIris2.app (ad hoc)" VERBATIM)
elseif(WIN32)
  add_executable(openiris2 WIN32 main.cpp ui_kit.cpp ${OI_RESOURCES}/openiris2.rc)
  if(MSVC)
    target_link_options(openiris2 PRIVATE /ENTRY:mainCRTStartup)  # keep main() as the entry point
  endif()
else()
  add_executable(openiris2 main.cpp ui_kit.cpp)
endif()
target_include_directories(openiris2 PRIVATE ${OI_FONT_DIR})
target_link_libraries(openiris2 PRIVATE openiris::core openiris::remote openiris::client openiris_imgui)
if(TARGET nfd)
  # The system's dialogs to choose a file or a folder: Browse buttons by every path.
  target_link_libraries(openiris2 PRIVATE nfd)
  target_compile_definitions(openiris2 PRIVATE OPENIRIS_HAVE_FILE_DIALOG)
endif()
