cmake_minimum_required(VERSION 3.21)

project(Nocturne VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(NOCTURNE_ENABLE_REVIEW_TARGETS "Build the paused DEV-038 review UI draft" OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Sql Network)
include(scripts/MathRuntime.cmake)
include(scripts/WebPreviewRuntime.cmake)
include(scripts/McpRuntime.cmake)

# Per-client stdio transport: no Widgets, GUI, SQL, browser or math runtime.
add_executable(NocturneMcp WIN32 src/McpBridgeMain.cpp)
target_link_libraries(NocturneMcp PRIVATE NocturneMcpJson shell32)
set_target_properties(NocturneMcp PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)

qt_add_executable(NocturneAudio WIN32 src/AudioMain.cpp src/VoiceDecode.cpp src/VoiceWave.cpp)
target_link_libraries(NocturneAudio PRIVATE Qt6::Core)
if(WIN32)
    target_link_libraries(NocturneAudio PRIVATE mfplat mfreadwrite mfuuid ole32)
endif()

# One implementation for the app and integration tests. Storage stays
# independent of Widgets, preview hosts, audio and the math renderer.
add_library(NocturneStorage STATIC
    src/Database.h src/Database.cpp
    src/BackupManager.h src/BackupManager.cpp
    src/StorageSpace.h src/StorageSpace.cpp
    src/ItemMetadata.h src/MetadataStore.h src/MetadataStore.cpp
    src/WorkspaceStore.h src/WorkspaceStore.cpp src/SourceFile.h src/SourceFile.cpp
    src/MemoryLibrary.h src/MemoryLibrary.cpp
    src/StyleLibrary.h src/StyleLibrary.cpp
    src/ManagedStorage.h src/ManagedStorage.cpp
    src/DataLocation.h src/DataLocation.cpp src/DataMigration.h src/DataMigration.cpp
)
# Do not feed windres a non-ASCII source directory through transitive includes.
target_include_directories(NocturneStorage PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src>")
target_link_libraries(NocturneStorage PUBLIC Qt6::Sql)

add_library(NocturneWorkspace OBJECT
    src/Branding.h src/Branding.cpp
    src/GlobalHotkey.h src/GlobalHotkey.cpp
    src/MainWindow.h src/MainWindow.cpp
    src/DocumentImporter.h src/DocumentImporter.cpp
    src/NotebookTree.h src/NotebookTree.cpp
    src/FolderComboBox.h src/FolderComboBox.cpp
    src/DocumentOutline.h src/DocumentOutline.cpp
    src/NoteEditor.h src/NoteEditor.cpp
    src/MathSupport.h src/MathSupport.cpp
    src/NocturneDialogs.h src/NocturneDialogs.cpp
    src/NocturneStyle.h src/NocturneStyle.cpp
    src/Appearance.h src/Appearance.cpp src/AppearanceUi.cpp src/ThemeFile.cpp
    src/Sky.h src/Sky.cpp src/SkyPaint.h src/SkyPaint.cpp
    src/HomeView.h src/HomeView.cpp src/HomeUi.cpp src/DepthRuler.h src/DepthRuler.cpp
    src/CommandPalette.h src/CommandPalette.cpp
    src/QuickPanel.h src/QuickPanel.cpp
    src/StickyNoteWindow.h src/StickyNoteWindow.cpp
    src/WindowChrome.h src/WindowChrome.cpp
    src/CatalogUi.cpp src/StarMapView.h src/StarMapView.cpp
    src/WorkspaceUi.cpp src/HistoryUi.cpp src/FindBar.h src/FindBar.cpp src/TextDiff.h src/TextDiff.cpp
    src/MarkdownTables.h src/MarkdownTables.cpp src/DiffView.h src/DiffView.cpp
    src/DesktopControl.h src/DesktopControl.cpp
    src/PdfDocument.h src/PdfDocument.cpp src/PdfReader.h src/PdfReader.cpp
    src/AiExchange.h src/AiExchange.cpp src/McpServer.cpp src/AiUi.cpp
    src/MemoryMcp.cpp src/MemoryUi.cpp src/MemoryImport.cpp
    src/StyleMcp.cpp src/StyleUi.cpp src/StylePreview.h src/StylePreview.cpp
    src/StyleLibraryView.h src/StyleLibraryView.cpp src/StorageUi.cpp
    src/VoiceAudio.h src/VoiceAudio.cpp src/VoiceWave.cpp src/VoiceUi.cpp
    assets/nocturne.qrc
)
target_compile_definitions(NocturneWorkspace PUBLIC
    NOCTURNE_VERSION="${PROJECT_VERSION}"
    NOCTURNE_ENABLE_REVIEW_TARGETS=$<BOOL:${NOCTURNE_ENABLE_REVIEW_TARGETS}>
)
if(NOCTURNE_ENABLE_REVIEW_TARGETS)
    target_sources(NocturneWorkspace PRIVATE src/ReviewTarget.h src/ReviewTarget.cpp)
endif()
target_link_libraries(NocturneWorkspace PUBLIC NocturneStorage Qt6::Widgets Qt6::Network NocturneMathRuntime)
if(WIN32)
    target_link_libraries(NocturneWorkspace PUBLIC user32 winmm)
    target_compile_definitions(NocturneWorkspace PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()

qt_add_executable(Nocturne WIN32 src/main.cpp)
target_link_libraries(Nocturne PRIVATE NocturneWorkspace)

if(WIN32)
    # windres 无法可靠处理中文源码路径；把 RC 与 ICO 复制到纯英文构建目录再编译。
    set(NOCTURNE_RESOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/branding")
    file(MAKE_DIRECTORY "${NOCTURNE_RESOURCE_DIR}")
    configure_file(assets/nocturne.rc "${NOCTURNE_RESOURCE_DIR}/nocturne.rc" @ONLY)
    configure_file(assets/nocturne.ico "${NOCTURNE_RESOURCE_DIR}/nocturne.ico" COPYONLY)
    target_sources(Nocturne PRIVATE "${NOCTURNE_RESOURCE_DIR}/nocturne.rc")
endif()

set_target_properties(Nocturne PROPERTIES
    OUTPUT_NAME "Nocturne"
)
add_dependencies(Nocturne NocturneAudio NocturneMcp)
configure_file(scripts/install-voice.ps1 "${CMAKE_CURRENT_BINARY_DIR}/install-voice.ps1" COPYONLY)
file(COPY scripts/voice-licenses DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")

include(GNUInstallDirs)
install(TARGETS Nocturne NocturneAudio NocturneMcp
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES scripts/install-voice.ps1 DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY scripts/voice-licenses DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
    qt_add_executable(NocturneMetadataTest tests/MetadataSmoke.cpp)
    target_link_libraries(NocturneMetadataTest PRIVATE NocturneStorage)
    add_test(NAME metadata_smoke COMMAND NocturneMetadataTest)
    qt_add_executable(NocturneMcpBridgeTest tests/McpBridgeSmoke.cpp)
    target_link_libraries(NocturneMcpBridgeTest PRIVATE Qt6::Core)
    add_dependencies(NocturneMcpBridgeTest NocturneMcp)
    add_test(NAME mcp_bridge_smoke COMMAND NocturneMcpBridgeTest)
    set_tests_properties(mcp_bridge_smoke PROPERTIES ENVIRONMENT "NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 45)
    qt_add_executable(NocturneDesktopControlTest tests/DesktopControlSmoke.cpp)
    target_link_libraries(NocturneDesktopControlTest PRIVATE NocturneStorage Qt6::Network)
    add_dependencies(NocturneDesktopControlTest Nocturne)
    add_test(NAME desktop_control_smoke COMMAND NocturneDesktopControlTest "$<TARGET_FILE:Nocturne>")
    set_tests_properties(desktop_control_smoke PROPERTIES ENVIRONMENT "NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 90 RUN_SERIAL TRUE)
    qt_add_executable(NocturneDataLocationTest tests/DataLocationSmoke.cpp)
    target_link_libraries(NocturneDataLocationTest PRIVATE NocturneStorage)
    add_test(NAME data_location_smoke COMMAND NocturneDataLocationTest)
    add_test(NAME data_location_bridge_smoke COMMAND NocturneDataLocationTest --bridge)
    set_tests_properties(data_location_bridge_smoke PROPERTIES ENVIRONMENT "NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 120 RUN_SERIAL TRUE)
    set_tests_properties(data_location_smoke PROPERTIES ENVIRONMENT "NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 120)
    add_dependencies(NocturneDataLocationTest Nocturne)
    qt_add_executable(NocturneStylePreviewTest tests/StylePreviewSmoke.cpp src/StylePreview.h src/StylePreview.cpp)
    target_include_directories(NocturneStylePreviewTest PRIVATE src)
    target_link_libraries(NocturneStylePreviewTest PRIVATE Qt6::Widgets)
    target_compile_definitions(NocturneStylePreviewTest PRIVATE NOMINMAX)
    add_dependencies(NocturneStylePreviewTest NocturnePreview)
    add_test(NAME style_preview_smoke COMMAND NocturneStylePreviewTest "${CMAKE_CURRENT_SOURCE_DIR}/examples/style-library/moonbay" "${CMAKE_CURRENT_BINARY_DIR}/style-preview-evidence")
    set_tests_properties(style_preview_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 45)
    add_test(NAME pdf_preview_smoke COMMAND NocturneStylePreviewTest --pdf-only "${CMAKE_CURRENT_BINARY_DIR}/pdf-preview-evidence")
    set_tests_properties(pdf_preview_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 45)
    qt_add_executable(NocturnePersistenceTest
        tests/DatabaseSmoke.cpp
    )
    target_link_libraries(NocturnePersistenceTest PRIVATE NocturneStorage)
    add_test(NAME persistence_smoke COMMAND NocturnePersistenceTest)

    qt_add_executable(NocturnePerformanceTest
        tests/DatabasePerformance.cpp
    )
    target_link_libraries(NocturnePerformanceTest PRIVATE NocturneStorage)
    add_test(NAME performance_smoke COMMAND NocturnePerformanceTest)
    set_tests_properties(performance_smoke PROPERTIES TIMEOUT 120)

    qt_add_executable(NocturneDesktopUiTest
        tests/DesktopUiSmoke.cpp
        tests/AppearanceWorkflow.cpp
        tests/HomeWorkflow.cpp
        tests/DocumentWorkflow.cpp
        tests/WorkspaceUiWorkflow.cpp
        tests/StyleWorkspaceUi.cpp
        tests/ReadingSmoke.cpp
        tests/RuntimePerformance.cpp
        tests/CatalogUiWorkflow.cpp
        tests/StarMapWorkflow.cpp
    )
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    target_link_libraries(NocturneDesktopUiTest PRIVATE NocturneWorkspace Qt6::Test)
    add_test(NAME home_workflow COMMAND NocturneDesktopUiTest --home-only "${CMAKE_CURRENT_BINARY_DIR}/home-evidence")
    set_tests_properties(home_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 60 RUN_SERIAL TRUE)
    qt_add_executable(NocturneSkyTest tests/SkySmoke.cpp src/Sky.h src/Sky.cpp)
    target_include_directories(NocturneSkyTest PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src>")
    target_link_libraries(NocturneSkyTest PRIVATE Qt6::Core)
    add_test(NAME sky_smoke COMMAND NocturneSkyTest)
    add_test(NAME desktop_ui_smoke
             COMMAND NocturneDesktopUiTest --desktop-only "${CMAKE_CURRENT_BINARY_DIR}/ui-smoke")
    add_test(NAME workspace_ui_smoke
             COMMAND NocturneDesktopUiTest --workspace-only "${CMAKE_CURRENT_BINARY_DIR}/workspace-evidence")
    set_tests_properties(desktop_ui_smoke workspace_ui_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 60 RUN_SERIAL TRUE)
    if(WIN32)
        add_test(NAME native_hotkey_smoke COMMAND NocturneDesktopUiTest --hotkey-only "${CMAKE_CURRENT_BINARY_DIR}/hotkey-evidence")
        set_tests_properties(native_hotkey_smoke PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=windows;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 30 RUN_SERIAL TRUE)
    endif()
    add_test(NAME reading_smoke COMMAND NocturneDesktopUiTest --reading-only "${CMAKE_CURRENT_BINARY_DIR}/reading-evidence")
    add_test(NAME appearance_workflow COMMAND NocturneDesktopUiTest --appearance-only "${CMAKE_CURRENT_BINARY_DIR}/appearance-evidence")
    set_tests_properties(appearance_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 60 RUN_SERIAL TRUE)
    add_test(NAME runtime_performance_smoke COMMAND NocturneDesktopUiTest --performance-only "${CMAKE_CURRENT_BINARY_DIR}/performance-evidence")
    add_test(NAME lightweight_workflow COMMAND NocturneDesktopUiTest --lightweight-only "${CMAKE_CURRENT_BINARY_DIR}/lightweight-evidence")
    set_tests_properties(lightweight_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME catalog_ui_smoke COMMAND NocturneDesktopUiTest --catalog-only "${CMAKE_CURRENT_BINARY_DIR}/catalog-evidence")
    set_tests_properties(catalog_ui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 60 RUN_SERIAL TRUE)
    set_tests_properties(runtime_performance_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 90 RUN_SERIAL TRUE)
    if(NOCTURNE_ENABLE_REVIEW_TARGETS)
        target_sources(NocturneDesktopUiTest PRIVATE tests/ReviewWorkflow.cpp)
        add_test(NAME review_workflow_smoke COMMAND NocturneDesktopUiTest --review-workflow-only "${CMAKE_CURRENT_BINARY_DIR}/review-evidence")
        set_tests_properties(review_workflow_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 60 RUN_SERIAL TRUE)
    endif()
    set_tests_properties(reading_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 30)
    add_test(NAME style_workspace_smoke
        COMMAND NocturneDesktopUiTest --style-workspace-only "${CMAKE_CURRENT_BINARY_DIR}/style-workspace-evidence")
    set_tests_properties(style_workspace_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;NOCTURNE_ALLOW_TEST_PROFILE=1" TIMEOUT 90 RUN_SERIAL TRUE)

    qt_add_executable(NocturneBackupTest tests/BackupSmoke.cpp)
    target_link_libraries(NocturneBackupTest PRIVATE NocturneStorage)
    target_compile_definitions(NocturneBackupTest PRIVATE
        NOCTURNE_VERSION="${PROJECT_VERSION}"
    )
    add_test(NAME backup_smoke COMMAND NocturneBackupTest)
    set_tests_properties(backup_smoke PROPERTIES TIMEOUT 60)

    qt_add_executable(NocturneStorageSpaceTest tests/StorageSpaceSmoke.cpp)
    target_link_libraries(NocturneStorageSpaceTest PRIVATE NocturneStorage)
    add_test(NAME storage_space_smoke COMMAND NocturneStorageSpaceTest)
    set_tests_properties(storage_space_smoke PROPERTIES TIMEOUT 60 ENVIRONMENT "NOCTURNE_ALLOW_TEST_PROFILE=1")

    qt_add_executable(NocturneWorkspaceTest tests/WorkspaceSmoke.cpp)
    target_link_libraries(NocturneWorkspaceTest PRIVATE NocturneStorage)
    add_test(NAME workspace_smoke COMMAND NocturneWorkspaceTest)
    set_tests_properties(workspace_smoke PROPERTIES TIMEOUT 60)

    qt_add_executable(NocturneManagedStorageTest tests/ManagedStorageSmoke.cpp)
    target_link_libraries(NocturneManagedStorageTest PRIVATE NocturneStorage)
    add_test(NAME managed_storage_smoke COMMAND NocturneManagedStorageTest)
    qt_add_executable(NocturneStyleLibraryTest tests/StyleLibrarySmoke.cpp src/StyleMcp.cpp)
    target_link_libraries(NocturneStyleLibraryTest PRIVATE Qt6::Widgets NocturneStorage)
    add_test(NAME style_library_smoke COMMAND NocturneStyleLibraryTest)
    set_tests_properties(style_library_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
endif()

foreach(example_file index.html style.css app.js image-prompts.json assets/reference.png assets/moonbay.png)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/style-library/moonbay/${example_file}")
        configure_file("examples/style-library/moonbay/${example_file}" "${CMAKE_CURRENT_BINARY_DIR}/style-examples/moonbay/${example_file}" COPYONLY)
    endif()
endforeach()
