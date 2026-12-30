cmake_minimum_required(VERSION 3.21)

if(NOT DEFINED CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_CONFIGURATION_TYPES "Release;Debug;RelWithDebInfo;MinSizeRel" CACHE STRING "")
endif()

# the version is the newest git tag v<major>.<minor>.<patch> (cmake/version_from_git.cmake)
include(cmake/version_from_git.cmake)
project(DirectoryMaestro VERSION ${DIRMAESTRO_PROJECT_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "macOS target architecture")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")
endif()

if(MSVC)
    add_compile_options(/utf-8 /permissive-)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)   # Network: the local socket of Instance.cpp

# Everything except main() lives in an object library so tests can link it too.
add_library(maestro_core OBJECT
    src/Window.cpp
    src/FolderTab.cpp
    src/FilePane.cpp
    src/CommandRegistry.cpp
    src/ToolbarBuilder.cpp
    src/ToolbarEditor.cpp
    src/Icons.cpp
    src/Undo.cpp
    src/AdminMode.cpp
    src/ZipWriter.cpp
    src/ZipReader.cpp
    src/SettingsSets.cpp
    src/IcoReader.cpp
    src/SyntaxHighlighter.cpp
    src/PreviewPane.cpp
    src/FolderTreeWindow.cpp
    src/ButtonEditDialog.cpp
    src/CommandForm.cpp
    src/Utils.cpp
    src/UtilsJson.cpp
    src/CommandCompleter.cpp
    src/Job.cpp
    src/FileLog.cpp
    src/Platform.cpp
    src/JobQueue.cpp
    src/JobPanel.cpp
    src/ElidedLabel.cpp
    src/FileCommands.cpp
    src/FileView.cpp
    src/FileIconView.cpp
    src/FadingScrollBar.cpp
    src/Thumbnails.cpp
    src/MountWatcher.cpp
    src/DisplayConfig.cpp
    src/StatusBar.cpp
    src/PathBar.cpp
    src/BatchRename.cpp
    src/Scripting.cpp
    src/Layouts.cpp
    src/Sftp.cpp
    src/FindResults.cpp
    src/RemoteModel.cpp
    src/SftpUi.cpp
    src/BarMenu.cpp
    src/Backdrop.cpp
    src/MenuHover.cpp
    src/DragImage.cpp
    src/ArchiveMime.cpp
    src/InlineRename.cpp
    src/FileLogWindow.cpp
    src/Messages.cpp
    src/FileClipboard.cpp
    src/ConflictDialog.cpp
    src/Language.cpp
    src/FileModel.cpp
    src/TabArea.cpp
    src/PreferencesDialog.cpp
    src/ContextMenu.cpp
    src/ContextMenuEditor.cpp
    src/Tray.cpp
    src/Instance.cpp
    src/ProgramOutput.cpp
    src/FolderSize.cpp
    src/FolderWalk.cpp
    src/FolderCompare.cpp
    src/ComparePanel.cpp
    src/SvnStatus.cpp
    src/ShellProps.cpp
    src/AboutDialog.cpp
    src/PathEdit.cpp
    src/Secrets.cpp
    src/InternalCommands.cpp
    src/ToolDialogs.cpp
    src/FindPanel.cpp
    src/ButtonStyle.cpp
    resources/resources.qrc
)
target_link_libraries(maestro_core PUBLIC Qt6::Widgets Qt6::Network)
# BuildInfo.h: version and the git commit (short hash), checked at every build, rewritten only when it changes
add_custom_target(maestro_buildinfo
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/generated/BuildInfo.h
            -DVERSION=${PROJECT_VERSION} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/git_version.cmake
    BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/generated/BuildInfo.h
    COMMENT "Directory Maestro: version and git commit"
    VERBATIM)
add_dependencies(maestro_core maestro_buildinfo)
target_include_directories(maestro_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
# Visual Studio: with the newer per-config autogen layout (default for Qt 6.8+ since CMake 3.29) the
# executables look for qrc_resources.obj under a name the object library does not write -> LNK1181.
set_target_properties(maestro_core PROPERTIES AUTOGEN_BETTER_GRAPH_MULTI_CONFIG OFF)
# Translations: translations/maestro_<language>.ts -> :/i18n/maestro_<language>.qm (Language.cpp).
# With Qt's LinguistTools the .qm files are made from the .ts files at build time, and
#   cmake --build build --target maestro_update_translations
# collects new texts from the sources (lupdate). Without them the prebuilt .qm files are used.
file(GLOB DIRMAESTRO_TS_FILES "${CMAKE_CURRENT_SOURCE_DIR}/translations/maestro_*.ts")
find_package(Qt6 QUIET COMPONENTS LinguistTools)
if(Qt6LinguistTools_FOUND AND DIRMAESTRO_TS_FILES)
    qt_add_lrelease(maestro_core TS_FILES ${DIRMAESTRO_TS_FILES} QM_FILES_OUTPUT_VARIABLE DIRMAESTRO_QM_FILES)
    qt_add_resources(maestro_core "maestro_translations" PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}"
                     FILES ${DIRMAESTRO_QM_FILES})
    add_custom_target(maestro_update_translations
        COMMAND Qt6::lupdate -silent -locations none -no-obsolete src -ts ${DIRMAESTRO_TS_FILES}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Collecting texts into translations/*.ts")
    message(STATUS "Directory Maestro: translations built from translations/*.ts")
else()
    file(GLOB DIRMAESTRO_QM_PREBUILT "${CMAKE_CURRENT_SOURCE_DIR}/translations/maestro_*.qm")
    if(DIRMAESTRO_QM_PREBUILT)
        qt_add_resources(maestro_core "maestro_translations" PREFIX "/i18n"
                         BASE "${CMAKE_CURRENT_SOURCE_DIR}/translations" FILES ${DIRMAESTRO_QM_PREBUILT})
    endif()
    message(STATUS "Directory Maestro: Qt LinguistTools not found, using the prebuilt translations/*.qm")
endif()
if(MSVC)
    target_compile_options(maestro_core PRIVATE /W4)
else()
    target_compile_options(maestro_core PRIVATE -Wall -Wextra)
endif()
# Scripting (JavaScript) needs the Qt Qml module; without it Directory Maestro builds without scripting.
find_package(Qt6 QUIET COMPONENTS Qml)
if(Qt6Qml_FOUND)
    target_sources(maestro_core PRIVATE src/ScriptApi.cpp src/ScriptApi.h)
    target_compile_definitions(maestro_core PUBLIC DIRMAESTRO_SCRIPTING)
    target_link_libraries(maestro_core PUBLIC Qt6::Qml)
    message(STATUS "Directory Maestro: scripting enabled (Qt Qml)")
else()
    message(STATUS "Directory Maestro: Qt Qml not found, building without scripting")
endif()
# Remote folders (sftp://) need libssh; without it Directory Maestro builds without them.
#   Linux: libssh-dev / libssh-devel     Windows: vcpkg install libssh (and -DCMAKE_TOOLCHAIN_FILE=.../vcpkg.cmake)
find_package(libssh QUIET CONFIG)
if(libssh_FOUND)
    if(TARGET ssh::ssh)
        set(DIRMAESTRO_SSH_TARGET ssh::ssh)
    else()
        set(DIRMAESTRO_SSH_TARGET ssh)
    endif()
    target_compile_definitions(maestro_core PUBLIC DIRMAESTRO_SFTP)
    target_link_libraries(maestro_core PUBLIC ${DIRMAESTRO_SSH_TARGET})
    message(STATUS "Directory Maestro: remote folders (SFTP) enabled, libssh ${libssh_VERSION}")
else()
    message(STATUS "Directory Maestro: libssh not found, building without remote folders (SFTP)")
endif()
# Other programs' "Show in folder" (org.freedesktop.FileManager1, when Directory Maestro opens folders) needs
# Qt D-Bus; Linux and the other XDG desktops only.
if(UNIX AND NOT APPLE)
    find_package(Qt6 QUIET COMPONENTS DBus)
    if(Qt6DBus_FOUND)
        target_sources(maestro_core PRIVATE src/FileManagerService.cpp src/FileManagerService.h)
        target_compile_definitions(maestro_core PUBLIC DIRMAESTRO_DBUS)
        target_link_libraries(maestro_core PUBLIC Qt6::DBus)
        message(STATUS "Directory Maestro: \"Show in folder\" over D-Bus enabled")
    else()
        message(STATUS "Directory Maestro: Qt D-Bus not found, building without \"Show in folder\" over D-Bus")
    endif()
endif()
# Archives as folders (zip, 7z, rar, tar.gz, iso, ...) through 7-Zip and UnRAR, chosen per extension.
# Directory Maestro is compiled against the 7-Zip source headers and loads 7z.dll / 7z.so at run time (the installed
# 7-Zip, or one next to the program). UnRAR64.dll / libunrar.so is loaded at run time too and needs no SDK.
#   -DDIRMAESTRO_7ZIP_SOURCE=<unpacked 7-Zip source>    use these headers
#   otherwise the 7-Zip 26.06 source is downloaded (7-Zip GitHub release) (turn off with -DDIRMAESTRO_7ZIP_DOWNLOAD=OFF)
set(DIRMAESTRO_7ZIP_SOURCE "" CACHE PATH "Unpacked 7-Zip source (the folder that contains CPP/)")
option(DIRMAESTRO_7ZIP_DOWNLOAD "Download the 7-Zip source when DIRMAESTRO_7ZIP_SOURCE is not set" ON)
set(DIRMAESTRO_7ZIP_URL "https://github.com/ip7z/7zip/releases/download/26.06/7z2606-src.tar.xz" CACHE STRING "7-Zip source archive to download")
if(NOT DIRMAESTRO_7ZIP_SOURCE AND DIRMAESTRO_7ZIP_DOWNLOAD)
    # a failed download only turns archives off; it does not stop the build
    set(_7z_dir "${CMAKE_BINARY_DIR}/_deps/7zip-src")
    if(NOT EXISTS "${_7z_dir}/CPP/7zip/Archive/IArchive.h")
        get_filename_component(_7z_name "${DIRMAESTRO_7ZIP_URL}" NAME)
        set(_7z_file "${CMAKE_BINARY_DIR}/_deps/${_7z_name}")
        message(STATUS "Directory Maestro: downloading ${DIRMAESTRO_7ZIP_URL}")
        file(DOWNLOAD "${DIRMAESTRO_7ZIP_URL}" "${_7z_file}" STATUS _7z_status TLS_VERIFY ON)
        list(GET _7z_status 0 _7z_code)
        if(_7z_code EQUAL 0)
            file(MAKE_DIRECTORY "${_7z_dir}")
            file(ARCHIVE_EXTRACT INPUT "${_7z_file}" DESTINATION "${_7z_dir}")
        else()
            message(WARNING "Directory Maestro: could not download the 7-Zip source (${_7z_status}); "
                            "set DIRMAESTRO_7ZIP_SOURCE to an unpacked copy to get archives as folders")
        endif()
    endif()
    if(EXISTS "${_7z_dir}/CPP/7zip/Archive/IArchive.h")
        set(DIRMAESTRO_7ZIP_SOURCE "${_7z_dir}")
    endif()
endif()
# Archive.cpp is its own small library so the headless jobtest can use it too.
add_library(maestro_archive STATIC src/Archive.cpp src/Archive.h)
target_link_libraries(maestro_archive PUBLIC Qt6::Core)
if(WIN32)
    target_compile_definitions(maestro_archive PRIVATE NOMINMAX)
endif()
if(MSVC)
    target_compile_options(maestro_archive PRIVATE /W4)
else()
    target_compile_options(maestro_archive PRIVATE -Wall -Wextra)
endif()
if(DIRMAESTRO_7ZIP_SOURCE AND EXISTS "${DIRMAESTRO_7ZIP_SOURCE}/CPP/7zip/Archive/IArchive.h")
    target_compile_definitions(maestro_archive PRIVATE DIRMAESTRO_7ZIP)
    target_include_directories(maestro_archive SYSTEM PRIVATE "${DIRMAESTRO_7ZIP_SOURCE}")
    if(WIN32)
        target_link_libraries(maestro_archive PUBLIC oleaut32 ole32)
    else()
        # PropVariantClear, SysAllocString, ... for the non-Windows build
        set(DIRMAESTRO_7ZIP_GLUE "${DIRMAESTRO_7ZIP_SOURCE}/CPP/Common/MyWindows.cpp")
        target_sources(maestro_archive PRIVATE "${DIRMAESTRO_7ZIP_GLUE}")
        set_source_files_properties("${DIRMAESTRO_7ZIP_GLUE}" PROPERTIES COMPILE_OPTIONS "-w"
                                    INCLUDE_DIRECTORIES "${DIRMAESTRO_7ZIP_SOURCE}/CPP/Common")
    endif()
    message(STATUS "Directory Maestro: 7-Zip archives enabled (headers in ${DIRMAESTRO_7ZIP_SOURCE})")
else()
    message(STATUS "Directory Maestro: 7-Zip source not found, archives only through UnRAR (rar)")
endif()
target_link_libraries(maestro_archive PUBLIC ${CMAKE_DL_LIBS})
target_link_libraries(maestro_core PUBLIC maestro_archive)
if(WIN32)
    target_compile_definitions(maestro_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_sources(maestro_core PRIVATE src/ShellMenu_win.cpp)    # Explorer context menu
    target_sources(maestro_core PRIVATE src/ShellIcon_win.cpp)    # file icons, read on worker threads
    target_sources(maestro_core PRIVATE src/WinDragNative.cpp)   # file drags whose data stays valid (async drop targets)
    target_link_libraries(maestro_core PUBLIC shell32 ole32 comctl32 uuid user32 gdi32 advapi32 mpr propsys)
elseif(APPLE)
    target_sources(maestro_core PRIVATE src/ShellMenu_other.cpp)
    target_link_libraries(maestro_core PUBLIC "-framework Security")
else()
    target_sources(maestro_core PRIVATE src/ShellMenu_other.cpp)
endif()

add_executable(DirectoryMaestro src/main.cpp)
if(WIN32)
    set_target_properties(DirectoryMaestro PROPERTIES WIN32_EXECUTABLE ON)   # no console window
endif()
if(APPLE)
    set_target_properties(DirectoryMaestro PROPERTIES
        MACOSX_BUNDLE ON
        MACOSX_BUNDLE_BUNDLE_NAME "Directory Maestro"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.svenluebke.directorymaestro"
        MACOSX_BUNDLE_EXECUTABLE_NAME "DirectoryMaestro"
        MACOSX_BUNDLE_INFO_STRING "Directory Maestro ${PROJECT_VERSION}"
    )
endif()
target_link_libraries(DirectoryMaestro PRIVATE maestro_core)
if(APPLE AND TARGET Qt6::macdeployqt)
    add_custom_command(TARGET DirectoryMaestro POST_BUILD
        COMMAND Qt6::macdeployqt "$<TARGET_BUNDLE_DIR:DirectoryMaestro>" -always-overwrite
        COMMENT "Directory Maestro: deploying Qt frameworks into the macOS bundle"
        VERBATIM)
endif()

# Development folder to run the program from: every Release build copies DirectoryMaestro(.exe) there. The DLLs
# (Qt with its plugins via windeployqt, ssh.dll, libcrypto) are put there once by hand.
# -DDIRMAESTRO_DIST_DIR= (empty) turns the copy off.
if(WIN32)
    set(_dist_default "${CMAKE_CURRENT_SOURCE_DIR}/dist")
else()
    set(_dist_default "")   # Linux: run it from the build folder, or install the .deb (packaging/build-deb.sh)
endif()
set(DIRMAESTRO_DIST_DIR "${_dist_default}" CACHE PATH "Folder a Release build copies DirectoryMaestro into (empty: off)")
if(DIRMAESTRO_DIST_DIR)
    add_custom_command(TARGET DirectoryMaestro POST_BUILD
        # a copy running from there (exe locked) gives a warning, not a failed build
        COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> "-DSRC=$<TARGET_FILE:DirectoryMaestro>" "-DDST=${DIRMAESTRO_DIST_DIR}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_to_dist.cmake"
        COMMENT "DirectoryMaestro: copying to ${DIRMAESTRO_DIST_DIR} (Release builds only)"
        VERBATIM)
endif()

if(APPLE)
    install(TARGETS DirectoryMaestro BUNDLE DESTINATION ".")
    # the licences: Directory Maestro's (GPL-3.0) and those of the libraries in the bundle (THIRD-PARTY-NOTICES.md)
    install(FILES README.md LICENSE THIRD-PARTY-NOTICES.md DESTINATION ".")
    install(DIRECTORY licenses DESTINATION ".")

    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_PACKAGE_NAME "DirectoryMaestro")
    set(CPACK_PACKAGE_VENDOR "Sven Luebke")
    set(CPACK_PACKAGE_FILE_NAME "DirectoryMaestro-${PROJECT_VERSION}-macOS-arm64")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_DMG_VOLUME_NAME "Directory Maestro")
    include(CPack)
endif()

# Linux install and .deb package (packaging/build-deb.sh does all of it):
#   cmake --install build --prefix /usr         or         cd build && cpack -G DEB
# /usr/bin/DirectoryMaestro (and the lowercase link directorymaestro), the desktop entry and the icon.
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS DirectoryMaestro RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(CODE "file(CREATE_LINK DirectoryMaestro
                       \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/directorymaestro\" SYMBOLIC)")
    install(FILES packaging/directorymaestro.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/directorymaestro.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    install(FILES README.md LICENSE THIRD-PARTY-NOTICES.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
    # Debian looks for the licence in /usr/share/doc/<package>/copyright (the package is "directorymaestro")
    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/directorymaestro RENAME copyright)

    set(CPACK_GENERATOR "DEB")
    set(CPACK_PACKAGE_NAME "directorymaestro")
    set(CPACK_PACKAGE_VENDOR "Directory Maestro")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Dual-pane file manager (Qt 6)")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "directorymaestro")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    set(CPACK_STRIP_FILES ON)
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Directory Maestro developers <noreply@localhost>" CACHE STRING "Maintainer field of the .deb")
    set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
        "Dual-pane file manager with tabs, configurable toolbars and hotkeys,\n archives as folders (7-Zip, UnRAR), remote folders (SFTP) and JavaScript scripting.")
    set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)   # Depends: from the libraries the program links (Qt, libssh)
    # loaded at run time, not linked: SVG icons (Qt plugin), archives (7z.so of 7zip), rar (libunrar from non-free)
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-svg-plugins | libqt6svg6, 7zip")
    set(CPACK_DEBIAN_PACKAGE_SUGGESTS "7zip-rar, libunrar5t64")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    include(CPack)
endif()

# Tests (off for package builds: -DDIRMAESTRO_BUILD_TESTS=OFF needs no Qt Test / Xml / Network)
option(DIRMAESTRO_BUILD_TESTS "Build the tests" ON)
if(NOT DIRMAESTRO_BUILD_TESTS)
    return()
endif()

# Headless tests of the file-operation engine: ctest --test-dir build
# The source code manual (docs/Doxyfile): cmake --build . --target maestro_docs -> <build>/docs/html/index.html
find_package(Doxygen QUIET)
if(DOXYGEN_FOUND)
    add_custom_target(maestro_docs
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/docs
        COMMAND ${CMAKE_COMMAND} -E env MAESTRO_DOCS_OUT=${CMAKE_BINARY_DIR}/docs ${DOXYGEN_EXECUTABLE} docs/Doxyfile
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "Source code manual: ${CMAKE_BINARY_DIR}/docs/html/index.html"
        VERBATIM)
endif()

enable_testing()
find_package(Qt6 REQUIRED COMPONENTS Core)
add_executable(jobtest tests/jobtest.cpp src/Job.cpp src/Job.h src/FileLog.cpp src/Platform.cpp src/Sftp.cpp src/Messages.cpp src/Messages.h)
target_link_libraries(jobtest PRIVATE Qt6::Core maestro_archive)
if(libssh_FOUND)
    target_compile_definitions(jobtest PRIVATE DIRMAESTRO_SFTP)
    target_link_libraries(jobtest PRIVATE ${DIRMAESTRO_SSH_TARGET})
endif()
add_test(NAME jobs COMMAND jobtest)

add_executable(editortest tests/editortest.cpp)
target_link_libraries(editortest PRIVATE maestro_core Qt6::Test)
add_test(NAME toolbar-editor COMMAND editortest)
set_tests_properties(toolbar-editor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(queuetest tests/queuetest.cpp)
target_link_libraries(queuetest PRIVATE maestro_core)
add_test(NAME job-queue COMMAND queuetest)

add_executable(dndtest tests/dndtest.cpp)
target_link_libraries(dndtest PRIVATE maestro_core Qt6::Test)
add_test(NAME dnd-and-roles COMMAND dndtest)
set_tests_properties(dnd-and-roles PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Columns/sorting, double-click actions, "+" tab button, recursive view, preferences dialog
add_executable(displaytest tests/displaytest.cpp)
find_package(Qt6 REQUIRED COMPONENTS Test Network)
target_link_libraries(displaytest PRIVATE maestro_core Qt6::Test)
target_compile_definitions(displaytest PRIVATE DIRMAESTRO_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")   # the licence files
add_test(NAME display-and-tabs COMMAND displaytest)
set_tests_properties(display-and-tabs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Remote folders (sftp://) against a private sshd on 127.0.0.1; passes as "skipped" without sshd/libssh
add_executable(remotetest tests/remotetest.cpp)
target_link_libraries(remotetest PRIVATE maestro_core Qt6::Test Qt6::Network)
add_test(NAME remote-sftp COMMAND remotetest)
set_tests_properties(remote-sftp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)

# Archives as folders: 7-Zip and UnRAR (each part is skipped when its library is not installed)
add_executable(archivetest tests/archivetest.cpp)
target_link_libraries(archivetest PRIVATE maestro_core Qt6::Test)
target_compile_definitions(archivetest PRIVATE DIRMAESTRO_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
add_test(NAME archives COMMAND archivetest)
set_tests_properties(archives PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)

# Languages (every text of translations/*.ts translated, German at run time) and the drag picture
find_package(Qt6 REQUIRED COMPONENTS Xml)
add_executable(i18ntest tests/i18ntest.cpp)
target_link_libraries(i18ntest PRIVATE maestro_core Qt6::Test Qt6::Xml)
target_compile_definitions(i18ntest PRIVATE DIRMAESTRO_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME languages-and-drag COMMAND i18ntest)
set_tests_properties(languages-and-drag PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
