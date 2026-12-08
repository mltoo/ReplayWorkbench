cmake_minimum_required(VERSION 3.16...3.21)
set(INSTALL_GTEST OFF)

set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "MinSizeRel" "RelWithDebInfo" "Coverage")

# Change obs-plugintemplate to your plugin's name in a machine-readable format (e.g.:
# obs-myawesomeplugin) and set
project(ReplayWorkbench VERSION 0.0.1)
add_library(${CMAKE_PROJECT_NAME} SHARED)
set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES LINKER_LANGUAGE CXX)

# Replace `Your Name Here` with the name (yours or your organization's) you want to see as the
# author of the plugin (in the plugin's metadata itself and in the installers)
set(PLUGIN_AUTHOR "Alexander Thomas")

# Replace 'https://www.example.com` with a link to the website of your plugin or repository
set(PLUGIN_WEBSITE "https://www.example.com")

# Replace `com.example.obs-plugin-template` with a unique Bundle ID for macOS releases (used both in
# the installer and when submitting the installer for notarization)
set(MACOS_BUNDLEID "com.example.${CMAKE_PROJECT_NAME}")

# Replace `me@contoso.com` with the maintainer email address you want to put in Linux packages
set(LINUX_MAINTAINER_EMAIL "hello@alex-thomas.uk")

set(CMAKE_INSTALL_PREFIX "/home/alex/.config/obs-studio/")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Add your custom source files here - header files are optional and only required for visibility
# e.g. in Xcode or Visual Studio
target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.cpp)
#target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/blockCirclebuf.cpp)
#target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/ReplayFilter.cpp)
#target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/RawEncoder.cpp)
target_include_directories(${CMAKE_PROJECT_NAME} PUBLIC include)

# Import libobs as main plugin dependency
find_package(libobs REQUIRED)
include(cmake/ObsPluginHelpers.cmake)
include(FetchContent)
FetchContent_Declare(
	googletest
	#URL https://github.com/google/googletest/archive/03597a01ee50ed33e9dfd640b249b4be3799d395.zip
	URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip 
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# Uncomment these lines if you want to use the OBS Frontend API in your plugin
#[[
find_package(obs-frontend-api REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
#]]

# Uncomment those lines if you want to use Qt in your plugin
#[[
find_qt(COMPONENTS Widgets Core)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt::Core Qt::Widgets)
set_target_properties(
  ${CMAKE_PROJECT_NAME}
  PROPERTIES AUTOMOC ON
             AUTOUIC ON
             AUTORCC ON)
#]]

configure_file(src/plugin-macros.h.in ${CMAKE_SOURCE_DIR}/src/plugin-macros.generated.h)

target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-macros.generated.h)

# /!\ TAKE NOTE: No need to edit things past this point /!\

# --- Platform-independent build settings ---

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/src)

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

# --- End of section ---

# --- Windows-specific build settings and tasks ---
if(OS_WINDOWS)
  configure_file(cmake/bundle/windows/installer-Windows.iss.in
                 ${CMAKE_BINARY_DIR}/installer-Windows.generated.iss)

  configure_file(cmake/bundle/windows/resource.rc.in ${CMAKE_BINARY_DIR}/${CMAKE_PROJECT_NAME}.rc)
  target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_BINARY_DIR}/${CMAKE_PROJECT_NAME}.rc)

  if(MSVC)
    target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE /W4)
  endif()
  # --- End of section ---

  # -- macOS specific build settings and tasks --
elseif(OS_MACOS)
  configure_file(cmake/bundle/macos/installer-macos.pkgproj.in
                 ${CMAKE_BINARY_DIR}/installer-macos.generated.pkgproj)

  set(MACOSX_PLUGIN_GUI_IDENTIFIER "${MACOS_BUNDLEID}")
  set(MACOSX_PLUGIN_BUNDLE_VERSION "${CMAKE_PROJECT_VERSION}")
  set(MACOSX_PLUGIN_SHORT_VERSION_STRING "1")

  target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE -Wall)
  # --- End of section ---

  # --- Linux-specific build settings and tasks ---
else()
	target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE
		$<$<CONFIG:Debug>:-Og -ggdb3>
		$<$<CONFIG:Coverage>: -O0 -ggdb3 --coverage -fprofile-arcs -ftest-coverage>
		-Wall -Wextra -Wpedantic)
	target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE
		$<$<CONFIG:Coverage>:gcov>)
	target_link_options(${CMAKE_PROJECT_NAME} PRIVATE
		$<$<CONFIG:Coverage>:--coverage>)
endif()
# --- End of section ---

setup_plugin_target(${CMAKE_PROJECT_NAME})

add_executable(tests test/blockCirclebufTests.cc)
target_include_directories(tests PUBLIC include)
target_compile_options(tests PRIVATE
	$<$<CONFIG:Debug>:-Og -ggdb3>
	$<$<CONFIG:Coverage>: -O0 -ggdb3 --coverage -fprofile-arcs -ftest-coverage>
	-Wall -Wextra -Wpedantic)
target_link_libraries(tests
	GTest::gtest_main ${CMAKE_PROJECT_NAME}
	$<$<CONFIG:Coverage>:gcov>)
target_link_options(tests PUBLIC $<$<CONFIG:Coverage>:--coverage>)

include(GoogleTest)
gtest_discover_tests(tests)
enable_testing()

string(TOLOWER "${CMAKE_BUILD_TYPE}" BUILD_TYPE_LOWER)
if (BUILD_TYPE_LOWER STREQUAL "coverage")
	find_program(GCOVR_PATH gcovr REQUIRED)
	add_custom_target(coverage ALL
		COMMAND ${CMAKE_COMMAND} -E echo "Cleaning old coverage data..."
		COMMAND find ${CMAKE_BINARY_DIR} -name "*.gcda" -delete
		COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -C $<CONFIG>
		COMMAND ${GCOVR_PATH}
			--verbose
			--root ${CMAKE_SOURCE_DIR}
			--gcov-filter ".*"
			--filter ${CMAKE_SOURCE_DIR}/src
			--filter ${CMAKE_SOURCE_DIR}/include
			--filter ${CMAKE_SOURCE_DIR}/test
			--exclude ${CMAKE_BINARY_DIR}
			--exclude-throw-branches
			--exclude-unreachable-branches
			--html-details ${CMAKE_BINARY_DIR}/coverage.html
			--html-title "ReplayWorkbench code coverage report."
			--html-tab-size 16
			--decisions
			--calls
			--print-summary
			${CMAKE_BINARY_DIR}
		WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
		COMMENT "Running tests and generating gcovr coverage report..."
	)
	add_dependencies(coverage tests)
endif()

