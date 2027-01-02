# Microsoft's WebView2 SDK (headers and the static loader), for the YouTube player of the jam tracks. The runtime is part of Windows.
# NuGet's own cache is used when it has this version; else the package is downloaded once and checked.
set(WEBVIEW2_VERSION 1.0.4443.33)
file(TO_CMAKE_PATH "$ENV{USERPROFILE}/.nuget/packages/microsoft.web.webview2/${WEBVIEW2_VERSION}" webview2_SOURCE_DIR)
if(NOT EXISTS "${webview2_SOURCE_DIR}/build/native/include/WebView2.h")
  FetchContent_Declare(webview2 URL "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/${WEBVIEW2_VERSION}"
                       DOWNLOAD_NAME webview2.zip SOURCE_SUBDIR none
                       URL_HASH SHA512=88d0ce91b8921cd79f29564649972cea032ec8220077cef84cbfce223910574061e345590ded3c78117f0cd0350c05a7be742aa55c876e3d8b19d3f834aa7039)
  FetchContent_MakeAvailable(webview2)
endif()
add_library(pedalo_webview2 INTERFACE)
target_include_directories(pedalo_webview2 SYSTEM INTERFACE "${webview2_SOURCE_DIR}/build/native/include")
target_link_libraries(pedalo_webview2 INTERFACE "${webview2_SOURCE_DIR}/build/native/x64/WebView2LoaderStatic.lib")
