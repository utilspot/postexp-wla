cmake_minimum_required(VERSION 3.13)
project(postexp-wla VERSION 1.0.0 LANGUAGES C)

include(GNUInstallDirs)

find_program(NPM_EXECUTABLE npm REQUIRED)
mark_as_advanced(NPM_EXECUTABLE)

if (WIN32)
  set(NPM_PREFIX "cmd" "/c")
endif ()

find_package(LibNetQ REQUIRED)
find_package(LibPostal REQUIRED)

option(POSTEXP_INSTALL_SERVER "Install the postexp server" ON)
option(POSTEXP_INSTALL_MODULE "Install the postexp module" ON)
option(POSTEXP_INSTALL_ASSETS "Install postexp supporting assets" ON)

set(POSTEXP_BASE_URL "/" CACHE STRING "URL path prefix the postexp module is served under (a trailing slash is appended if missing)")
set(POSTEXP_ROOT_URL "${POSTEXP_BASE_URL}")
if (NOT POSTEXP_ROOT_URL MATCHES "/$")
  set(POSTEXP_ROOT_URL "${POSTEXP_ROOT_URL}/")
endif ()

set(POSTEXP_START_URL "" CACHE STRING "URL a fresh request draft starts with; empty uses the page's own origin")
set(POSTEXP_POSTAL_URL "${POSTEXP_ROOT_URL}api/postal")
set(POSTEXP_ASSETS_DIR "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}")
set(POSTEXP_DATA_SUBDIR "${CMAKE_INSTALL_DATADIR}/libpostal")

set(POSTEXP_DATAFILES
  config.h.in
  )

file(GLOB_RECURSE POSTEXP_TSXFILES
  "src/*.ts"
  "src/*.tsx"
  )

set(POSTEXP_DISTFILES
  dist/index.html
  dist/manifest.json
  )

add_custom_command(
  COMMAND ${NPM_PREFIX} "${NPM_EXECUTABLE}" install
  COMMAND ${NPM_PREFIX} "${NPM_EXECUTABLE}" run build --base-url=${POSTEXP_BASE_URL} --start-url=${POSTEXP_START_URL}
  DEPENDS package.json ${POSTEXP_TSXFILES}
  OUTPUT ${POSTEXP_DISTFILES}
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )

configure_file(config.h.in "${CMAKE_CURRENT_BINARY_DIR}/config.h" @ONLY)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES module.c ${POSTEXP_DATAFILES} ${POSTEXP_DISTFILES})
add_library(postexp_wla SHARED module.c ${POSTEXP_DATAFILES} ${POSTEXP_DISTFILES})
target_include_directories(postexp_wla PRIVATE "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>")
target_link_libraries(postexp_wla PUBLIC LibNetQ::LibNetQ LibPostal::LibPostal)
set_property(TARGET postexp_wla PROPERTY POSITION_INDEPENDENT_CODE ON)
set_target_properties(postexp_wla PROPERTIES PREFIX "" IMPORT_PREFIX "")

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES server.c)
add_executable(postexp_server server.c)
target_link_libraries(postexp_server PRIVATE LibNetQ::LibNetQ)

if (CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
  target_link_options(postexp_server PRIVATE "-Wl,-rpath,$ORIGIN/../lib" "-Wl,--disable-new-dtags")
endif ()

if (POSTEXP_INSTALL_SERVER)
  install(TARGETS postexp_server
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
endif ()

if (POSTEXP_INSTALL_MODULE)
  install(TARGETS postexp_wla
    LIBRARY DESTINATION ${CMAKE_INSTALL_BINDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
endif ()

if (POSTEXP_INSTALL_ASSETS)
  install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/dist/"
    DESTINATION "${POSTEXP_ASSETS_DIR}"
    )
endif ()
