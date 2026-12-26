if(NOT IS_DIRECTORY "${GRAFT_STL_SOURCE_DIR}")
    message(FATAL_ERROR "GRAFT_STL_SOURCE_DIR must name a local checkout of the pinned STL author code")
endif()

find_package(Threads REQUIRED)
find_path(GRAFT_STL_BOOST_INCLUDE boost/functional/hash.hpp REQUIRED)
file(READ "${PROJECT_SOURCE_DIR}/data/author_sources.json" provenance)
foreach(source src/road_network.cpp src/road_network.h src/util.cpp src/util.h)
    string(JSON expected GET "${provenance}" upstream_sources "${source}")
    file(SHA256 "${GRAFT_STL_SOURCE_DIR}/${source}" actual)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "External STL author source differs from the pinned revision: ${source}")
    endif()
endforeach()

add_library(graft_stl_upstream STATIC
    "${GRAFT_STL_SOURCE_DIR}/src/road_network.cpp"
    "${GRAFT_STL_SOURCE_DIR}/src/util.cpp")
target_include_directories(graft_stl_upstream PUBLIC
    "${GRAFT_STL_SOURCE_DIR}/src" "${GRAFT_STL_BOOST_INCLUDE}")
target_compile_features(graft_stl_upstream PUBLIC cxx_std_20)
target_link_libraries(graft_stl_upstream PUBLIC Threads::Threads)
set_target_properties(graft_stl_upstream PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

target_sources(graft_cpu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/author_index.cpp")
target_include_directories(graft_cpu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(graft_cpu PRIVATE GRAFT_WITH_STL_ADAPTER=1)
target_link_libraries(graft_cpu PRIVATE graft_stl_upstream)
