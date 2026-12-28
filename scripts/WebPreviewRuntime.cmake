include(FetchContent)
FetchContent_Declare(nocturne_webview2
    URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4258.31/microsoft.web.webview2.1.0.4258.31.nupkg
    URL_HASH SHA256=56f7f4b8bf9aee4b8efefbbdd4f67d5f74ebd1b100ed0806da71bf76af481aa9
    SOURCE_SUBDIR nocturne-unused-sdk)
FetchContent_MakeAvailable(nocturne_webview2)
qt_add_executable(NocturnePreview WIN32 src/WebPreviewMain.cpp)
target_include_directories(NocturnePreview PRIVATE "${nocturne_webview2_SOURCE_DIR}/build/native/include")
target_compile_definitions(NocturnePreview PRIVATE NOMINMAX UNICODE _UNICODE)
target_link_libraries(NocturnePreview PRIVATE Qt6::Widgets ole32 uuid)
configure_file("${nocturne_webview2_SOURCE_DIR}/runtimes/win-x64/native/WebView2Loader.dll" "${CMAKE_CURRENT_BINARY_DIR}/WebView2Loader.dll" COPYONLY)
configure_file("${nocturne_webview2_SOURCE_DIR}/LICENSE.txt" "${CMAKE_CURRENT_BINARY_DIR}/webview2-licenses/LICENSE.txt" COPYONLY)
configure_file("${nocturne_webview2_SOURCE_DIR}/NOTICE.txt" "${CMAKE_CURRENT_BINARY_DIR}/webview2-licenses/NOTICE.txt" COPYONLY)
file(SHA256 "${nocturne_webview2_SOURCE_DIR}/runtimes/win-x64/native/WebView2Loader.dll" webview_loader_sha)
set(webview_component [=[
{"components":[{"package":"Microsoft.Web.WebView2","sourcePackage":"Microsoft.Web.WebView2","version":"1.0.4258.31","homepage":"https://learn.microsoft.com/microsoft-edge/webview2/","packageLicenseDeclaration":["Microsoft WebView2 SDK license"],"binaries":["WebView2Loader.dll"],"binaryHashes":{"WebView2Loader.dll":"@webview_loader_sha@"},"licenseFiles":["licenses/webview2-sdk/LICENSE.txt","licenses/webview2-sdk/NOTICE.txt"],"distributionArchive":"https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4258.31/microsoft.web.webview2.1.0.4258.31.nupkg","distributionSha256":"56f7f4b8bf9aee4b8efefbbdd4f67d5f74ebd1b100ed0806da71bf76af481aa9"}]}
]=])
string(CONFIGURE "${webview_component}" webview_component @ONLY)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/webview2-component.json" "${webview_component}")
