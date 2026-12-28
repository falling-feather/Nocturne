# Header-only JSON keeps the idle stdio transport independent of Qt DLLs.
set(NOCTURNE_MCP_JSON_DIR "${CMAKE_CURRENT_BINARY_DIR}/mcp-json")
file(MAKE_DIRECTORY "${NOCTURNE_MCP_JSON_DIR}/nlohmann")
function(nocturne_mcp_download path url sha256)
    if(EXISTS "${path}")
        file(SHA256 "${path}" actual)
        if(actual STREQUAL sha256)
            return()
        endif()
    endif()
    file(DOWNLOAD "${url}" "${path}" EXPECTED_HASH "SHA256=${sha256}" TLS_VERIFY ON STATUS result)
    list(GET result 0 code)
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "Cannot obtain pinned MCP JSON dependency: ${result}")
    endif()
endfunction()
nocturne_mcp_download("${NOCTURNE_MCP_JSON_DIR}/nlohmann/json.hpp"
    "https://raw.githubusercontent.com/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp"
    "9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6")
nocturne_mcp_download("${NOCTURNE_MCP_JSON_DIR}/LICENSE.MIT"
    "https://raw.githubusercontent.com/nlohmann/json/v3.11.3/LICENSE.MIT"
    "86b998c792894ccb911a1cb7994f7a9652894e7a094c0b5e45be2f553f45cf14")
add_library(NocturneMcpJson INTERFACE)
target_include_directories(NocturneMcpJson INTERFACE "${NOCTURNE_MCP_JSON_DIR}")
