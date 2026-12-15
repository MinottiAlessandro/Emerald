cmake_minimum_required(VERSION 3.21)
project(Emerald VERSION 2.3.1 LANGUAGES CXX)

# Native package metadata stays numeric, while development builds may append a
# SemVer prerelease suffix to the version shown by Emerald and its updater.
set(EMERALD_VERSION_SUFFIX "" CACHE STRING
  "SemVer prerelease suffix for development builds (for example -dev.1)")
if(NOT EMERALD_VERSION_SUFFIX MATCHES "^$|^-[0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*$")
  message(FATAL_ERROR
    "Invalid EMERALD_VERSION_SUFFIX: ${EMERALD_VERSION_SUFFIX}")
endif()
if(EMERALD_VERSION_SUFFIX MATCHES "(^|-|\\.)0[0-9]+($|\\.)")
  message(FATAL_ERROR
    "Numeric prerelease identifiers cannot have leading zeroes: "
    "${EMERALD_VERSION_SUFFIX}")
endif()
set(EMERALD_BUILD_VERSION "${PROJECT_VERSION}${EMERALD_VERSION_SUFFIX}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Opt-in runtime instrumentation for development and CI. Applying the flags
# per target keeps release/package builds unchanged.
option(EMERALD_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
function(emerald_enable_sanitizers target)
  if(NOT EMERALD_ENABLE_SANITIZERS)
    return()
  endif()
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    message(FATAL_ERROR "EMERALD_ENABLE_SANITIZERS requires GCC or Clang")
  endif()
  target_compile_options(${target} PRIVATE
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
    -fno-sanitize-recover=all)
  target_link_options(${target} PRIVATE -fsanitize=address,undefined)
endfunction()

# Core is pulled in by Widgets, but naming it explicitly gives us Qt's
# deployment API (qt_generate_deploy_app_script).
find_package(Qt6 REQUIRED COMPONENTS Core Widgets Network Svg)

# --- Spell checking -------------------------------------------------------
# Emerald vendors the small Hunspell library surface it uses. Builds therefore
# never fetch code or select a different system version: every platform compiles
# the same reviewed snapshot from third_party/hunspell. See its UPSTREAM.json
# and license files for exact provenance.
set(_hunspell_dir
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/hunspell/src/hunspell")
add_library(emerald_hunspell STATIC
  "${_hunspell_dir}/affentry.cxx"
  "${_hunspell_dir}/affixmgr.cxx"
  "${_hunspell_dir}/csutil.cxx"
  "${_hunspell_dir}/filemgr.cxx"
  "${_hunspell_dir}/hashmgr.cxx"
  "${_hunspell_dir}/hunspell.cxx"
  "${_hunspell_dir}/hunspelltrace.cxx"
  "${_hunspell_dir}/hunzip.cxx"
  "${_hunspell_dir}/phonet.cxx"
  "${_hunspell_dir}/replist.cxx"
  "${_hunspell_dir}/suggestmgr.cxx")
target_include_directories(emerald_hunspell PUBLIC "${_hunspell_dir}")
target_compile_definitions(emerald_hunspell PUBLIC HUNSPELL_STATIC)
set_target_properties(emerald_hunspell PROPERTIES
  POSITION_INDEPENDENT_CODE ON)
add_library(Emerald::Hunspell ALIAS emerald_hunspell)

# The reviewed US-English pair and the pack manifest are source-controlled Qt
# resources. Hunspell requires filesystem paths, so the application extracts
# English into its private data directory on first use.
set(EMERALD_DICTIONARY_RESOURCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/dictionaries")

function(emerald_add_spell_resources target)
  qt_add_resources(${target} "${target}_english_dictionary"
    PREFIX "/dictionaries"
    BASE "${EMERALD_DICTIONARY_RESOURCE_DIR}"
    FILES
      "${EMERALD_DICTIONARY_RESOURCE_DIR}/manifest.json"
      "${EMERALD_DICTIONARY_RESOURCE_DIR}/en_US/en_US.aff"
      "${EMERALD_DICTIONARY_RESOURCE_DIR}/en_US/en_US.dic"
      "${EMERALD_DICTIONARY_RESOURCE_DIR}/en_US/NOTICE.txt")
endfunction()

# The same per-version Markdown file used to publish the GitHub release is also
# shown by the in-app What's New panel. Requiring it at configure time keeps a
# version bump from silently shipping an empty or stale notification.
set(EMERALD_RELEASE_NOTES_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/.github/release-notes")
set(EMERALD_CURRENT_RELEASE_NOTES
    "${EMERALD_RELEASE_NOTES_DIR}/v${EMERALD_BUILD_VERSION}.md")
if(NOT EXISTS "${EMERALD_CURRENT_RELEASE_NOTES}")
  message(FATAL_ERROR
    "Missing release notes for Emerald ${EMERALD_BUILD_VERSION}: "
    "${EMERALD_CURRENT_RELEASE_NOTES}")
endif()

function(emerald_add_release_notes target)
  qt_add_resources(${target} "${target}_release_notes"
    PREFIX "/release-notes"
    BASE "${EMERALD_RELEASE_NOTES_DIR}"
    FILES "${EMERALD_CURRENT_RELEASE_NOTES}")
endfunction()

# --- Platform icons -------------------------------------------------------
# Pre-generated and committed (see packaging/macos/make_icns.py and the .ico
# built with ImageMagick) so ordinary builds need no image tooling.
set(EMERALD_ICON_ICO  "${CMAKE_CURRENT_SOURCE_DIR}/resources/emerald.ico")
set(EMERALD_ICON_ICNS "${CMAKE_CURRENT_SOURCE_DIR}/resources/emerald.icns")

set(EMERALD_PLATFORM_SOURCES)
if(WIN32)
  # project(... LANGUAGES CXX) doesn't enable RC, so turn it on to compile the
  # icon resource (rc.exe under MSVC, windres under MinGW).
  enable_language(RC)
  # configure_file bakes the absolute icon path (forward slashes) into the .rc
  # so the resource compiler finds it from any working directory.
  configure_file(resources/emerald.rc.in "${CMAKE_CURRENT_BINARY_DIR}/emerald.rc" @ONLY)
  list(APPEND EMERALD_PLATFORM_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/emerald.rc")
elseif(APPLE)
  # Ship the .icns inside the bundle's Resources/ folder.
  list(APPEND EMERALD_PLATFORM_SOURCES "${EMERALD_ICON_ICNS}")
  set_source_files_properties("${EMERALD_ICON_ICNS}" PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources)
endif()

# WIN32: GUI subsystem on Windows (no stray console window behind the app).
# MACOSX_BUNDLE: produce a proper .app bundle on macOS. Both flags are ignored
# on the platforms they don't apply to.
add_executable(emerald WIN32 MACOSX_BUNDLE
  src/main.cpp
  src/core/Note.h
  src/core/ContentSecurity.h
  src/core/ContentSecurity.cpp
  src/core/LinuxUpdate.h
  src/core/LinuxUpdate.cpp
  src/core/RuntimeEnvironment.h
  src/core/RuntimeEnvironment.cpp
  src/core/StandaloneFile.h
  src/core/StandaloneFile.cpp
  src/core/LegacyMascotMigration.h
  src/core/LegacyMascotMigration.cpp
  src/core/Vault.h
  src/core/Vault.cpp
  src/core/VaultSettings.h
  src/core/VaultSettings.cpp
  src/core/UpdateChannel.h
  src/core/UpdateChannel.cpp
  src/core/SearchIndex.h
  src/core/SearchIndex.cpp
  src/core/WikiLink.h
  src/core/WikiLink.cpp
  src/core/MarkdownWikiLinkScanner.h
  src/core/MarkdownWikiLinkScanner.cpp
  src/core/LinkGraphIndex.h
  src/core/LinkGraphIndex.cpp
  src/core/SpellChecker.h
  src/core/SpellChecker.cpp
  src/core/Perf.h
  src/core/MascotSeed.h
  src/core/MarkdownComment.h
  src/core/MarkdownImage.h
  src/core/MarkdownImage.cpp
  src/ui/MainWindow.h
  src/ui/MainWindow.cpp
  src/ui/DialogUtils.h
  src/ui/AppTheme.h
  src/ui/AppTheme.cpp
  src/ui/ThemeEditorDialog.h
  src/ui/ThemeEditorDialog.cpp
  src/ui/GraphView.h
  src/ui/GraphView.cpp
  src/ui/GraphPage.h
  src/ui/GraphPage.cpp
  src/ui/MarkdownEditor.h
  src/ui/ReadScrollPosition.h
  src/ui/MarkdownEditor.cpp
  src/ui/MarkdownCallout.h
  src/ui/MarkdownReadRenderer.h
  src/ui/MarkdownReadRenderer.cpp
  src/ui/MarkdownReadObjectRenderer.h
  src/ui/MarkdownReadObjectRenderer.cpp
  src/ui/Mascot.h
  src/ui/Mascot.cpp
  src/ui/MascotCatalog.h
  src/ui/MascotCatalog.cpp
  src/ui/MarkdownHighlighter.h
  src/ui/MarkdownHighlighter.cpp
  src/ui/MarkdownStyle.h
  src/ui/MathRender.h
  src/ui/MathRender.cpp
  src/ui/SearchPopup.h
  src/ui/SearchPopup.cpp
  src/ui/SpellLanguageDialog.h
  src/ui/SpellLanguageDialog.cpp
  src/ui/Updater.h
  src/ui/Updater.cpp
  src/ui/UpdateProgressDialog.h
  resources/resources.qrc
  ${EMERALD_PLATFORM_SOURCES}
)

target_include_directories(emerald PRIVATE src)
target_link_libraries(emerald PRIVATE Qt6::Widgets Qt6::Network Qt6::Svg
  Emerald::Hunspell)
emerald_add_spell_resources(emerald)
emerald_add_release_notes(emerald)
emerald_enable_sanitizers(emerald)
# Surface the build version to the app (shown in the sidebar footer).
target_compile_definitions(emerald PRIVATE
  EMERALD_VERSION="${EMERALD_BUILD_VERSION}")

if(APPLE)
  set_target_properties(emerald PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST       "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME      "Emerald"
    MACOSX_BUNDLE_GUI_IDENTIFIER   "app.emerald.Emerald"
    MACOSX_BUNDLE_BUNDLE_VERSION   "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE        "emerald.icns"
    MACOSX_BUNDLE_COPYRIGHT        "© 2026 Alessandro Minotti — MIT License"
    # Qt is referenced as @rpath/QtFoo.framework/...; the frameworks land in
    # Contents/Frameworks (@executable_path/../Frameworks). CMake's install step
    # strips the build rpath, and macdeployqt doesn't reliably re-add one to the
    # main executable — leaving every @rpath dangling ("Library not loaded:
    # @rpath/QtWidgets... no LC_RPATH's found"). Bake the rpath in ourselves so
    # the bundle is self-locating regardless of macdeployqt's behaviour. This one
    # rpath on the executable also resolves the frameworks'/plugins' own @rpath
    # cross-references, since the main image's rpaths are in scope process-wide.
    INSTALL_RPATH                  "@executable_path/../Frameworks"
  )
endif()

# --- Install rules --------------------------------------------------------
include(GNUInstallDirs)

install(TARGETS emerald
  BUNDLE  DESTINATION .
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
install(FILES THIRD_PARTY_NOTICES.md DESTINATION .)

# Linux desktop integration: menu entry + themed icons.
if(UNIX AND NOT APPLE)
  install(FILES packaging/linux/emerald.desktop
          DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  foreach(size 128 256 512)
    install(FILES "packaging/linux/icons/emerald-${size}.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps"
            RENAME emerald.png)
  endforeach()
endif()

# --- Bundle the Qt runtime ------------------------------------------------
# Windows/macOS: Qt's deployment API wraps windeployqt / macdeployqt to fold the
# Qt libraries and plugins into the install tree (or .app), producing a
# self-contained, relocatable result on `cmake --install`.
# Linux: Qt's deploy-into-prefix is experimental and brittle with third-party
# plugins, so we keep `cmake --install` a clean system-style install and ship a
# portable AppImage via packaging/linux/make_appimage.sh (linuxdeploy) instead.
if(WIN32 OR APPLE)
  qt_generate_deploy_app_script(
    TARGET emerald
    OUTPUT_SCRIPT EMERALD_DEPLOY_SCRIPT
    NO_UNSUPPORTED_PLATFORM_ERROR
  )
  install(SCRIPT "${EMERALD_DEPLOY_SCRIPT}")
endif()

# macOS: macdeployqt rewrites the Qt library load paths after the linker's
# automatic ad-hoc signature, which invalidates it. Apple Silicon then refuses
# to run the bundle and Gatekeeper reports it as "damaged". Re-apply a valid
# ad-hoc signature on the fully-assembled bundle (this install step runs after
# the deploy script above), which downgrades the failure to the normal unsigned
# "unidentified developer" prompt where right-click -> Open works.
# Proper notarization still needs an Apple Developer ID; this is the free best-effort.
if(APPLE)
  install(CODE [[
    file(GLOB _emerald_app "${CMAKE_INSTALL_PREFIX}/*.app")
    if(_emerald_app)
      message(STATUS "Ad-hoc signing ${_emerald_app}")
      execute_process(
        COMMAND codesign --force --deep --sign - "${_emerald_app}"
        RESULT_VARIABLE _codesign_rc)
      if(NOT _codesign_rc EQUAL 0)
        message(WARNING "ad-hoc codesign failed (code ${_codesign_rc}); bundle left unsigned")
      endif()
    else()
      message(WARNING "no .app found under ${CMAKE_INSTALL_PREFIX} to sign")
    endif()
  ]])
endif()

# --- Packaging (cpack) ----------------------------------------------------
# `cpack` after an install produces a distributable archive/installer.
# Generators: ZIP (Windows), drag-install .dmg (macOS), .tar.gz (Linux).
set(CPACK_PACKAGE_NAME "Emerald")
set(CPACK_PACKAGE_VENDOR "Emerald")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A minimal Obsidian-like Markdown note editor")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Emerald")
set(CPACK_PACKAGE_EXECUTABLES "emerald" "Emerald")
# Stable, version-less archive names. The README links to
# /releases/latest/download/<name>, which GitHub always redirects to the newest
# release's asset of that name — so the download links never need bumping. The
# version still lives in the release tag/title and the package metadata.
if(WIN32)
  set(CPACK_GENERATOR "ZIP")
  set(CPACK_PACKAGE_FILE_NAME "Emerald-win64")
  # The release workflow additionally invokes the NSIS generator. The portable
  # ZIP remains available, while the installer registers Emerald as an
  # available (never forcibly default) editor for Markdown files.
  set(CPACK_NSIS_DISPLAY_NAME "Emerald")
  set(CPACK_NSIS_PACKAGE_NAME "Emerald")
  # These values are emitted into a second CMake file (CPackConfig.cmake), so
  # backslashes and embedded quotes need one extra level of escaping here.
  set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\emerald.exe")
  set(CPACK_NSIS_MUI_ICON "${EMERALD_ICON_ICO}")
  set(CPACK_NSIS_MUI_UNIICON "${EMERALD_ICON_ICO}")
  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
  set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [[
    SetRegView 64
    WriteRegStr HKLM \"Software\\Classes\\Emerald.Markdown\" \"\" \"Markdown Document\"
    WriteRegStr HKLM \"Software\\Classes\\Emerald.Markdown\\DefaultIcon\" \"\" '\"$INSTDIR\\bin\\emerald.exe\",0'
    WriteRegStr HKLM \"Software\\Classes\\Emerald.Markdown\\shell\\open\\command\" \"\" '\"$INSTDIR\\bin\\emerald.exe\" \"%1\"'
    WriteRegStr HKLM \"Software\\Classes\\.md\\OpenWithProgids\" \"Emerald.Markdown\" \"\"
    WriteRegStr HKLM \"Software\\Classes\\.markdown\\OpenWithProgids\" \"Emerald.Markdown\" \"\"
    WriteRegStr HKLM \"Software\\Emerald\\Capabilities\" \"ApplicationName\" \"Emerald\"
    WriteRegStr HKLM \"Software\\Emerald\\Capabilities\" \"ApplicationDescription\" \"Fast, local Markdown note editor\"
    WriteRegStr HKLM \"Software\\Emerald\\Capabilities\" \"ApplicationIcon\" '\"$INSTDIR\\bin\\emerald.exe\",0'
    WriteRegStr HKLM \"Software\\Emerald\\Capabilities\\FileAssociations\" \".md\" \"Emerald.Markdown\"
    WriteRegStr HKLM \"Software\\Emerald\\Capabilities\\FileAssociations\" \".markdown\" \"Emerald.Markdown\"
    WriteRegStr HKLM \"Software\\RegisteredApplications\" \"Emerald\" \"Software\\Emerald\\Capabilities\"
    WriteRegStr HKLM \"Software\\Classes\\Applications\\emerald.exe\\shell\\open\\command\" \"\" '\"$INSTDIR\\bin\\emerald.exe\" \"%1\"'
    WriteRegStr HKLM \"Software\\Classes\\Applications\\emerald.exe\\SupportedTypes\" \".md\" \"\"
    WriteRegStr HKLM \"Software\\Classes\\Applications\\emerald.exe\\SupportedTypes\" \".markdown\" \"\"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
  ]])
  set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [[
    SetRegView 64
    DeleteRegValue HKLM \"Software\\Classes\\.md\\OpenWithProgids\" \"Emerald.Markdown\"
    DeleteRegValue HKLM \"Software\\Classes\\.markdown\\OpenWithProgids\" \"Emerald.Markdown\"
    DeleteRegKey HKLM \"Software\\Classes\\Emerald.Markdown\"
    DeleteRegKey HKLM \"Software\\Classes\\Applications\\emerald.exe\"
    DeleteRegValue HKLM \"Software\\RegisteredApplications\" \"Emerald\"
    DeleteRegKey HKLM \"Software\\Emerald\\Capabilities\"
    DeleteRegKey /ifempty HKLM \"Software\\Emerald\"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
  ]])
elseif(APPLE)
  set(CPACK_GENERATOR "DragNDrop")
  set(CPACK_PACKAGE_FILE_NAME "Emerald-macOS")
else()
  set(CPACK_GENERATOR "TGZ")
  set(CPACK_PACKAGE_FILE_NAME "Emerald-linux-${CMAKE_SYSTEM_PROCESSOR}")
endif()
include(CPack)

# --- Development performance benchmarks -----------------------------------
# Not built for release packages. Enable with:
#   cmake -S . -B build-perf -DEMERALD_BUILD_PERF_TESTS=ON
#   cmake --build build-perf -j
#   QT_QPA_PLATFORM=offscreen ./build-perf/emerald_perf_tests --json perf.json
option(EMERALD_BUILD_PERF_TESTS "Build development-only performance benchmarks" OFF)
if(EMERALD_BUILD_PERF_TESTS)
  add_executable(emerald_perf_tests
    tests/perf/PerfBench.cpp
    src/core/Note.h
    src/core/ContentSecurity.h
    src/core/ContentSecurity.cpp
    src/core/Vault.h
    src/core/Vault.cpp
    src/core/SearchIndex.h
    src/core/SearchIndex.cpp
    src/core/WikiLink.h
    src/core/WikiLink.cpp
    src/core/MarkdownWikiLinkScanner.h
    src/core/MarkdownWikiLinkScanner.cpp
    src/core/LinkGraphIndex.h
    src/core/LinkGraphIndex.cpp
    src/core/MascotSeed.h
    src/core/MarkdownComment.h
    src/core/MarkdownImage.h
    src/core/MarkdownImage.cpp
    src/core/Perf.h
    src/core/SpellChecker.h
    src/core/SpellChecker.cpp
    src/ui/MarkdownEditor.h
    src/ui/ReadScrollPosition.h
    src/ui/MarkdownEditor.cpp
    src/ui/AppTheme.h
    src/ui/AppTheme.cpp
    src/ui/GraphView.h
    src/ui/GraphView.cpp
    src/ui/MarkdownCallout.h
    src/ui/MarkdownReadRenderer.h
    src/ui/MarkdownReadRenderer.cpp
    src/ui/MarkdownReadObjectRenderer.h
    src/ui/MarkdownReadObjectRenderer.cpp
    src/ui/MarkdownHighlighter.h
    src/ui/MarkdownHighlighter.cpp
    src/ui/MarkdownStyle.h
    src/ui/MathRender.h
    src/ui/MathRender.cpp
    src/ui/Mascot.h
    src/ui/Mascot.cpp
    src/ui/MascotCatalog.h
    src/ui/MascotCatalog.cpp
    resources/resources.qrc
  )
  target_include_directories(emerald_perf_tests PRIVATE src)
  target_link_libraries(emerald_perf_tests PRIVATE Qt6::Widgets Qt6::Svg
    Emerald::Hunspell)
  emerald_add_spell_resources(emerald_perf_tests)
  target_compile_definitions(emerald_perf_tests PRIVATE
    EMERALD_VERSION="${EMERALD_BUILD_VERSION}")
  emerald_enable_sanitizers(emerald_perf_tests)
endif()

# --- Editor regression tests ---------------------------------------------
# Offscreen Qt widget tests for layout and editing behaviour. Enable with:
#   cmake -S . -B build-editor-tests -DEMERALD_BUILD_EDITOR_TESTS=ON
#   cmake --build build-editor-tests -j
#   ctest --test-dir build-editor-tests --output-on-failure
option(EMERALD_BUILD_EDITOR_TESTS "Build Markdown editor regression tests" OFF)
if(EMERALD_BUILD_EDITOR_TESTS)
  enable_testing()
  add_executable(emerald_editor_tests
    tests/ui/MarkdownEditorTests.cpp
    src/core/ContentSecurity.h
    src/core/ContentSecurity.cpp
    src/core/MascotSeed.h
    src/core/MarkdownComment.h
    src/core/MarkdownImage.h
    src/core/MarkdownImage.cpp
    src/core/Perf.h
    src/core/WikiLink.h
    src/core/WikiLink.cpp
    src/core/SpellChecker.h
    src/core/SpellChecker.cpp
    src/ui/MarkdownEditor.h
    src/ui/ReadScrollPosition.h
    src/ui/MarkdownEditor.cpp
    src/ui/AppTheme.h
    src/ui/AppTheme.cpp
    src/ui/MarkdownCallout.h
    src/ui/MarkdownReadRenderer.h
    src/ui/MarkdownReadRenderer.cpp
    src/ui/MarkdownReadObjectRenderer.h
    src/ui/MarkdownReadObjectRenderer.cpp
    src/ui/MarkdownHighlighter.h
    src/ui/MarkdownHighlighter.cpp
    src/ui/MarkdownStyle.h
    src/ui/MathRender.h
    src/ui/MathRender.cpp
  )
  target_include_directories(emerald_editor_tests PRIVATE src)
  target_link_libraries(emerald_editor_tests PRIVATE Qt6::Widgets Qt6::Svg
    Emerald::Hunspell)
  emerald_add_spell_resources(emerald_editor_tests)
  target_compile_definitions(emerald_editor_tests PRIVATE
    EMERALD_VERSION="${EMERALD_BUILD_VERSION}"
    EMERALD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  emerald_enable_sanitizers(emerald_editor_tests)
  add_test(NAME emerald_editor_tests COMMAND emerald_editor_tests)
  set_tests_properties(emerald_editor_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(emerald_search_popup_tests
    tests/ui/SearchPopupTests.cpp
    src/core/SearchIndex.h
    src/ui/SearchPopup.h
    src/ui/SearchPopup.cpp
  )
  target_include_directories(emerald_search_popup_tests PRIVATE src)
  target_link_libraries(emerald_search_popup_tests PRIVATE Qt6::Widgets)
  emerald_enable_sanitizers(emerald_search_popup_tests)
  add_test(NAME emerald_search_popup_tests COMMAND emerald_search_popup_tests)
  set_tests_properties(emerald_search_popup_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(emerald_main_window_graph_tests
    tests/ui/MainWindowGraphTests.cpp
    src/core/Note.h
    src/core/ContentSecurity.h
    src/core/ContentSecurity.cpp
    src/core/StandaloneFile.h
    src/core/StandaloneFile.cpp
    src/core/LegacyMascotMigration.h
    src/core/LegacyMascotMigration.cpp
    src/core/LinuxUpdate.h
    src/core/LinuxUpdate.cpp
    src/core/Vault.h
    src/core/Vault.cpp
    src/core/VaultSettings.h
    src/core/VaultSettings.cpp
    src/core/UpdateChannel.h
    src/core/UpdateChannel.cpp
    src/core/SearchIndex.h
    src/core/SearchIndex.cpp
    src/core/WikiLink.h
    src/core/WikiLink.cpp
    src/core/MarkdownWikiLinkScanner.h
    src/core/MarkdownWikiLinkScanner.cpp
    src/core/LinkGraphIndex.h
    src/core/LinkGraphIndex.cpp
    src/core/SpellChecker.h
    src/core/SpellChecker.cpp
    src/core/Perf.h
    src/core/MascotSeed.h
    src/core/MarkdownComment.h
    src/core/MarkdownImage.h
    src/core/MarkdownImage.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/DialogUtils.h
    src/ui/AppTheme.h
    src/ui/AppTheme.cpp
    src/ui/ThemeEditorDialog.h
    src/ui/ThemeEditorDialog.cpp
    src/ui/GraphView.h
    src/ui/GraphView.cpp
    src/ui/GraphPage.h
    src/ui/GraphPage.cpp
    src/ui/MarkdownEditor.h
    src/ui/ReadScrollPosition.h
    src/ui/MarkdownEditor.cpp
    src/ui/MarkdownCallout.h
    src/ui/MarkdownReadRenderer.h
    src/ui/MarkdownReadRenderer.cpp
    src/ui/MarkdownReadObjectRenderer.h
    src/ui/MarkdownReadObjectRenderer.cpp
    src/ui/Mascot.h
    src/ui/Mascot.cpp
    src/ui/MascotCatalog.h
    src/ui/MascotCatalog.cpp
    src/ui/MarkdownHighlighter.h
    src/ui/MarkdownHighlighter.cpp
    src/ui/MarkdownStyle.h
    src/ui/MathRender.h
    src/ui/MathRender.cpp
    src/ui/SearchPopup.h
    src/ui/SearchPopup.cpp
    src/ui/SpellLanguageDialog.h
    src/ui/SpellLanguageDialog.cpp
    src/ui/Updater.h
    src/ui/Updater.cpp
    src/ui/UpdateProgressDialog.h
    resources/resources.qrc
  )
  target_include_directories(emerald_main_window_graph_tests PRIVATE src)
  target_link_libraries(emerald_main_window_graph_tests PRIVATE
    Qt6::Widgets Qt6::Network Qt6::Svg Emerald::Hunspell)
  emerald_add_spell_resources(emerald_main_window_graph_tests)
  emerald_add_release_notes(emerald_main_window_graph_tests)
  target_compile_definitions(emerald_main_window_graph_tests PRIVATE
    EMERALD_VERSION="${EMERALD_BUILD_VERSION}")
  emerald_enable_sanitizers(emerald_main_window_graph_tests)
  add_test(NAME emerald_main_window_graph_tests
           COMMAND emerald_main_window_graph_tests)
  set_tests_properties(emerald_main_window_graph_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# --- Core regression tests -----------------------------------------------
# QtCore-only tests for application behavior that does not need a widget
# surface, including settings, release selection, packaged runtime defaults,
# image parsing, and link discovery.
option(EMERALD_BUILD_CORE_TESTS "Build core regression tests" OFF)
if(EMERALD_BUILD_CORE_TESTS)
  enable_testing()
  add_executable(emerald_core_tests
    tests/core/VaultSettingsTests.cpp
    src/core/VaultSettings.h
    src/core/VaultSettings.cpp
  )
  target_include_directories(emerald_core_tests PRIVATE src)
  target_link_libraries(emerald_core_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_core_tests)
  add_test(NAME emerald_core_tests COMMAND emerald_core_tests)

  add_executable(emerald_search_index_tests
    tests/core/SearchIndexTests.cpp
    src/core/SearchIndex.cpp
    src/core/Vault.cpp
    src/core/WikiLink.cpp
    src/core/MarkdownWikiLinkScanner.cpp
  )
  target_include_directories(emerald_search_index_tests PRIVATE src)
  target_link_libraries(emerald_search_index_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_search_index_tests)
  add_test(NAME emerald_search_index_tests COMMAND emerald_search_index_tests)

  add_executable(emerald_update_channel_tests
    tests/core/UpdateChannelTests.cpp
    src/core/UpdateChannel.h
    src/core/UpdateChannel.cpp
  )
  target_include_directories(emerald_update_channel_tests PRIVATE src)
  target_link_libraries(emerald_update_channel_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_update_channel_tests)
  add_test(NAME emerald_update_channel_tests COMMAND emerald_update_channel_tests)

  add_executable(emerald_runtime_environment_tests
    tests/core/RuntimeEnvironmentTests.cpp
    src/core/RuntimeEnvironment.h
    src/core/RuntimeEnvironment.cpp
  )
  target_include_directories(emerald_runtime_environment_tests PRIVATE src)
  target_link_libraries(emerald_runtime_environment_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_runtime_environment_tests)
  add_test(NAME emerald_runtime_environment_tests
           COMMAND emerald_runtime_environment_tests)

  if(UNIX AND NOT APPLE)
    add_executable(emerald_linux_update_tests
      tests/core/LinuxUpdateTests.cpp
      src/core/LinuxUpdate.h
      src/core/LinuxUpdate.cpp
    )
    target_include_directories(emerald_linux_update_tests PRIVATE src)
    target_link_libraries(emerald_linux_update_tests PRIVATE Qt6::Core)
    emerald_enable_sanitizers(emerald_linux_update_tests)
    add_test(NAME emerald_linux_update_tests COMMAND emerald_linux_update_tests)
  endif()

  add_executable(emerald_markdown_image_tests
    tests/core/MarkdownImageTests.cpp
    src/core/MarkdownComment.h
    src/core/MarkdownImage.h
    src/core/MarkdownImage.cpp
  )
  target_include_directories(emerald_markdown_image_tests PRIVATE src)
  target_link_libraries(emerald_markdown_image_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_markdown_image_tests)
  add_test(NAME emerald_markdown_image_tests COMMAND emerald_markdown_image_tests)

  set(emerald_vault_test_sources
    src/core/MascotSeed.h
    src/core/MarkdownComment.h
    src/core/Note.h
    src/core/Perf.h
    src/core/Vault.h
    src/core/Vault.cpp
    src/core/WikiLink.h
    src/core/WikiLink.cpp
    src/core/MarkdownWikiLinkScanner.h
    src/core/MarkdownWikiLinkScanner.cpp
  )
  add_executable(emerald_vault_save_tests
    tests/core/VaultSaveTests.cpp
    src/core/StandaloneFile.h
    src/core/StandaloneFile.cpp
    ${emerald_vault_test_sources})
  target_include_directories(emerald_vault_save_tests PRIVATE src)
  target_link_libraries(emerald_vault_save_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_vault_save_tests)
  add_test(NAME emerald_vault_save_tests COMMAND emerald_vault_save_tests)

  add_executable(emerald_broken_links_tests
    tests/core/BrokenLinksTests.cpp ${emerald_vault_test_sources})
  target_include_directories(emerald_broken_links_tests PRIVATE src)
  target_link_libraries(emerald_broken_links_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_broken_links_tests)
  add_test(NAME emerald_broken_links_tests COMMAND emerald_broken_links_tests)

  add_executable(emerald_link_graph_tests
    tests/core/LinkGraphTests.cpp
    src/core/MarkdownComment.h
    src/core/Note.h
    src/core/WikiLink.h
    src/core/WikiLink.cpp
    src/core/MarkdownWikiLinkScanner.h
    src/core/MarkdownWikiLinkScanner.cpp
    src/core/LinkGraphIndex.h
    src/core/LinkGraphIndex.cpp
  )
  target_include_directories(emerald_link_graph_tests PRIVATE src)
  target_link_libraries(emerald_link_graph_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_link_graph_tests)
  add_test(NAME emerald_link_graph_tests COMMAND emerald_link_graph_tests)
endif()

# --- Security regression tests -------------------------------------------
# Small QtCore-only tests for filesystem trust boundaries. Kept separate from
# the release executable and enabled explicitly in CI/development builds.
option(EMERALD_BUILD_SECURITY_TESTS "Build security regression tests" OFF)
if(EMERALD_BUILD_SECURITY_TESTS)
  enable_testing()
  add_executable(emerald_security_tests
    tests/security/SecurityTests.cpp
    src/core/ContentSecurity.h
    src/core/ContentSecurity.cpp
    src/core/LegacyMascotMigration.h
    src/core/LegacyMascotMigration.cpp
    src/core/MascotSeed.h
    src/core/MarkdownComment.h
    src/core/Note.h
    src/core/Vault.h
    src/core/Vault.cpp
    src/core/WikiLink.h
    src/core/WikiLink.cpp
    src/core/MarkdownWikiLinkScanner.h
    src/core/MarkdownWikiLinkScanner.cpp
    src/core/Perf.h
  )
  target_include_directories(emerald_security_tests PRIVATE src)
  target_link_libraries(emerald_security_tests PRIVATE Qt6::Core)
  emerald_enable_sanitizers(emerald_security_tests)
  add_test(NAME emerald_security_tests COMMAND emerald_security_tests)
endif()

# --- Parser fuzzing -------------------------------------------------------
# Clang's libFuzzer continuously mutates note-controlled strings through the
# shared URL, wiki-link, filename, and mascot parsers.
option(EMERALD_BUILD_FUZZ_TESTS "Build Clang/libFuzzer security harnesses" OFF)
if(EMERALD_BUILD_FUZZ_TESTS)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "EMERALD_BUILD_FUZZ_TESTS requires Clang/libFuzzer")
  endif()
  add_executable(emerald_fuzz_core
    tests/fuzz/FuzzCore.cpp
    src/core/ContentSecurity.h
    src/core/ContentSecurity.cpp
    src/core/MascotSeed.h
    src/core/MarkdownComment.h
    src/core/Note.h
    src/core/Perf.h
    src/core/Vault.h
    src/core/Vault.cpp
    src/core/WikiLink.h
    src/core/WikiLink.cpp
    src/core/MarkdownWikiLinkScanner.h
    src/core/MarkdownWikiLinkScanner.cpp
  )
  target_include_directories(emerald_fuzz_core PRIVATE src)
  target_link_libraries(emerald_fuzz_core PRIVATE Qt6::Core)
  target_compile_options(emerald_fuzz_core PRIVATE
    -fsanitize=fuzzer,address,undefined
    -fno-omit-frame-pointer
    -fno-sanitize-recover=all)
  target_link_options(emerald_fuzz_core PRIVATE
    -fsanitize=fuzzer,address,undefined)
endif()
